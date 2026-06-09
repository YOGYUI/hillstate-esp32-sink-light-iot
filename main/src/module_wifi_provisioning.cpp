#include "module_wifi_provisioning.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_netif.h"
#include "module_mqtt.h"
#include "defines.h"
#include <cstring>

static const char *TAG = "WIFI";

#define WIFI_CONNECTED_BIT  BIT0
#define WIFI_FAIL_BIT       BIT1
#define STA_MAX_RETRIES     3

static EventGroupHandle_t wifi_event_group;
static int sta_retry_cnt = 0;
static bool sta_connect_en = false;   // STA_START → esp_wifi_connect() 허용 여부
static bool ap_mode = false;
static char soft_ap_ssid[32] = {};

bool wifi_is_ap_mode() { return ap_mode; }

void wifi_get_soft_ap_ssid(char *buf, size_t len) {
    strncpy(buf, soft_ap_ssid, len - 1);
    buf[len - 1] = '\0';
}

static void on_sta_connected() {
    static bool mqtt_started = false;
    if (!mqtt_started) {
        mqtt_started = true;
        initialize_mqtt();
    }
}

static void wifi_event_handler(void *arg, esp_event_base_t base, int32_t id, void *data) {
    if (base == WIFI_EVENT) {
        if (id == WIFI_EVENT_STA_START) {
            if (sta_connect_en) esp_wifi_connect();
        } else if (id == WIFI_EVENT_STA_DISCONNECTED) {
            if (!sta_connect_en) return;
            if (sta_retry_cnt < STA_MAX_RETRIES) {
                sta_retry_cnt++;
                ESP_LOGW(TAG, "STA 연결 재시도 %d/%d", sta_retry_cnt, STA_MAX_RETRIES);
                esp_wifi_connect();
            } else {
                ESP_LOGE(TAG, "STA 연결 실패 (%d회 시도)", STA_MAX_RETRIES);
                xEventGroupSetBits(wifi_event_group, WIFI_FAIL_BIT);
            }
        } else if (id == WIFI_EVENT_AP_STACONNECTED) {
            auto *e = (wifi_event_ap_staconnected_t *)data;
            ESP_LOGI(TAG, "AP: 클라이언트 연결됨 (MAC: %02x:%02x:%02x:%02x:%02x:%02x)",
                     e->mac[0], e->mac[1], e->mac[2], e->mac[3], e->mac[4], e->mac[5]);
        } else if (id == WIFI_EVENT_AP_STADISCONNECTED) {
            ESP_LOGI(TAG, "AP: 클라이언트 연결 해제됨");
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        auto *e = (ip_event_got_ip_t *)data;
        ESP_LOGI(TAG, "STA IP 획득: " IPSTR, IP2STR(&e->ip_info.ip));
        sta_retry_cnt = 0;
        on_sta_connected();
        xEventGroupSetBits(wifi_event_group, WIFI_CONNECTED_BIT);
    }
}

static bool start_soft_ap() {
    uint8_t mac[6];
    esp_wifi_get_mac(WIFI_IF_STA, mac);
    snprintf(soft_ap_ssid, sizeof(soft_ap_ssid), "%s%02X%02X",
             DEFAULT_SOFT_AP_SSID_PREFIX, mac[4], mac[5]);

    wifi_config_t ap_cfg = {};
    memcpy(ap_cfg.ap.ssid, soft_ap_ssid, strlen(soft_ap_ssid));
    ap_cfg.ap.ssid_len = (uint8_t)strlen(soft_ap_ssid);
    ap_cfg.ap.channel = 6;
    ap_cfg.ap.max_connection = 4;

    const char *pw = DEFAULT_SOFT_AP_PASSWORD;
    if (strlen(pw) >= 8) {
        memcpy(ap_cfg.ap.password, pw, strlen(pw));
        ap_cfg.ap.authmode = WIFI_AUTH_WPA2_PSK;
    } else {
        ap_cfg.ap.authmode = WIFI_AUTH_OPEN;
    }

    // APSTA 모드: AP를 열면서 STA로 스캔도 가능
    if (esp_wifi_set_mode(WIFI_MODE_APSTA) != ESP_OK) {
        ESP_LOGE(TAG, "APSTA 모드 설정 실패");
        return false;
    }
    if (esp_wifi_set_config(WIFI_IF_AP, &ap_cfg) != ESP_OK) {
        ESP_LOGE(TAG, "AP 설정 실패");
        return false;
    }
    if (esp_wifi_start() != ESP_OK) {
        ESP_LOGE(TAG, "Soft AP 시작 실패");
        return false;
    }

    ap_mode = true;
    ESP_LOGI(TAG, "Soft AP 시작: SSID=%s, 인증=%s, IP=192.168.4.1",
             soft_ap_ssid, strlen(pw) >= 8 ? "WPA2" : "OPEN");
    return true;
}

bool initialize_wifi_provisioning() {
    if (esp_netif_init() != ESP_OK) {
        ESP_LOGE(TAG, "netif 초기화 실패");
        return false;
    }
    if (esp_event_loop_create_default() != ESP_OK) {
        ESP_LOGE(TAG, "이벤트 루프 생성 실패");
        return false;
    }

    wifi_event_group = xEventGroupCreate();

    // STA + AP 인터페이스 모두 생성 (AP 폴백을 위해 항상 생성)
    esp_netif_create_default_wifi_sta();
    esp_netif_create_default_wifi_ap();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    if (esp_wifi_init(&cfg) != ESP_OK) {
        ESP_LOGE(TAG, "WiFi 초기화 실패");
        return false;
    }

    esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, nullptr);
    esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, nullptr);

    // 저장된 자격증명 확인
    esp_wifi_set_mode(WIFI_MODE_STA);
    wifi_config_t sta_cfg = {};
    esp_wifi_get_config(WIFI_IF_STA, &sta_cfg);
    bool has_creds = strlen((char *)sta_cfg.sta.ssid) > 0;

    if (has_creds) {
        ESP_LOGI(TAG, "저장된 자격증명 확인 (SSID: %s), STA 연결 시도...", sta_cfg.sta.ssid);
        sta_connect_en = true;
        if (esp_wifi_start() != ESP_OK) {
            ESP_LOGE(TAG, "STA 시작 실패");
            goto fallback;
        }

        // CONNECTED 또는 FAIL 비트 대기 (STA_MAX_RETRIES 소진 시 FAIL 설정됨)
        EventBits_t bits = xEventGroupWaitBits(wifi_event_group,
            WIFI_CONNECTED_BIT | WIFI_FAIL_BIT,
            pdFALSE, pdFALSE, portMAX_DELAY);

        if (bits & WIFI_CONNECTED_BIT) {
            return true;
        }

        ESP_LOGW(TAG, "STA 연결 실패 → Soft AP 모드로 전환");
        sta_connect_en = false;
        esp_wifi_stop();
    } else {
        ESP_LOGI(TAG, "저장된 자격증명 없음 → Soft AP 모드로 시작");
    }

fallback:
    return start_soft_ap();
}
