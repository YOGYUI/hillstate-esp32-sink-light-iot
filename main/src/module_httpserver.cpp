#include "module_httpserver.h"
#include "esp_http_server.h"
#include "esp_spiffs.h"
#include "esp_log.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "nvs.h"
#include "cJSON.h"
#include "module_gpio.h"
#include "module_mqtt.h"
#include "module_wifi_provisioning.h"
#include "defines.h"
#include <stdio.h>
#include <string.h>

static const char *TAG = "HTTPSERVER";
static httpd_handle_t server = nullptr;

#define NVS_NS          "mqtt_config"
#define NVS_KEY_URI     "broker_uri"
#define NVS_KEY_PORT    "broker_port"
#define NVS_KEY_USER    "username"
#define NVS_KEY_PASS    "password"
#define NVS_KEY_CID     "client_id"
#define NVS_KEY_PUB     "pub_topic"
#define NVS_KEY_SUB     "sub_topic"

/* ── SPIFFS 파일 스트리밍 ──────────────────────────────── */

static esp_err_t serve_file(httpd_req_t *req, const char *path, const char *content_type) {
    FILE *f = fopen(path, "r");
    if (!f) {
        ESP_LOGE(TAG, "File not found: %s", path);
        httpd_resp_send_err(req, HTTPD_404_NOT_FOUND, "Not found");
        return ESP_FAIL;
    }

    httpd_resp_set_type(req, content_type);

    char buf[512];
    size_t n;
    do {
        n = fread(buf, 1, sizeof(buf), f);
        if (n > 0 && httpd_resp_send_chunk(req, buf, n) != ESP_OK) {
            fclose(f);
            return ESP_FAIL;
        }
    } while (n == sizeof(buf));

    fclose(f);
    httpd_resp_send_chunk(req, nullptr, 0);
    return ESP_OK;
}

/* ── 정적 파일 핸들러 ──────────────────────────────────── */

static esp_err_t handler_index(httpd_req_t *req) {
    return serve_file(req, "/spiffs/index.html", "text/html");
}

static esp_err_t handler_css(httpd_req_t *req) {
    return serve_file(req, "/spiffs/style.css", "text/css");
}

static esp_err_t handler_js(httpd_req_t *req) {
    return serve_file(req, "/spiffs/script.js", "application/javascript");
}

static esp_err_t handler_favicon(httpd_req_t *req) {
    return serve_file(req, "/spiffs/favicon.svg", "image/svg+xml");
}

/* ── REST API: GET /api/state ──────────────────────────── */

static esp_err_t handler_state_get(httpd_req_t *req) {
    int state = get_state_level();

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddNumberToObject(obj, "state", state);
    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: POST /api/control ───────────────────────── */

static esp_err_t recv_body(httpd_req_t *req, char *buf, size_t buf_size) {
    int remaining = req->content_len;
    int received = 0;
    while (remaining > 0 && received < (int)(buf_size - 1)) {
        int ret = httpd_req_recv(req, buf + received,
                                 remaining < (int)(buf_size - 1 - received)
                                     ? remaining
                                     : (int)(buf_size - 1 - received));
        if (ret == HTTPD_SOCK_ERR_TIMEOUT) continue;
        if (ret <= 0) return ESP_FAIL;
        received += ret;
        remaining -= ret;
    }
    buf[received] = '\0';
    return ESP_OK;
}

static esp_err_t handler_control_post(httpd_req_t *req) {
    char buf[128];
    if (recv_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Read error");
        return ESP_FAIL;
    }

    cJSON *obj = cJSON_Parse(buf);
    if (!obj) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON *state_item = cJSON_GetObjectItemCaseSensitive(obj, "state");
    if (!cJSON_IsNumber(state_item)) {
        cJSON_Delete(obj);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing state");
        return ESP_FAIL;
    }

    int target = state_item->valueint;
    cJSON_Delete(obj);

    send_control_command(target);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    return ESP_OK;
}

/* ── REST API: GET /api/info ───────────────────────────── */

static esp_err_t handler_info_get(httpd_req_t *req) {
    char ip_str[16] = "unknown";
    char mac_str[18] = "unknown";

    const char *ifkey = wifi_is_ap_mode() ? "WIFI_AP_DEF" : "WIFI_STA_DEF";
    esp_netif_t *netif = esp_netif_get_handle_from_ifkey(ifkey);
    if (netif) {
        esp_netif_ip_info_t ip_info = {};
        if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK) {
            snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));
        }
    }

    uint8_t mac[6];
    if (esp_wifi_get_mac(WIFI_IF_STA, mac) == ESP_OK) {
        snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    }

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "ip", ip_str);
    cJSON_AddStringToObject(obj, "mac", mac_str);
    cJSON_AddStringToObject(obj, "firmware", FIRMWARE_VERSION);
    cJSON_AddStringToObject(obj, "device", "ESP32 Sink Light");
    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: GET /api/config ─────────────────────────── */

static esp_err_t handler_config_get(httpd_req_t *req) {
    char broker_uri[128] = "";
    uint16_t port = DEFAULT_MQTT_BROKER_PORT;
    char username[64] = "";
    char client_id[64] = "";
    char pub_topic[128] = DEFAULT_MQTT_PUBLISH_TOPIC_DEVICE;
    char sub_topic[128] = DEFAULT_MQTT_SUBSCRIBE_TOPIC_DEVICE;

    nvs_handle_t nvs;
    if (nvs_open(NVS_NS, NVS_READONLY, &nvs) == ESP_OK) {
        size_t len;
        len = sizeof(broker_uri); nvs_get_str(nvs, NVS_KEY_URI,  broker_uri, &len);
        nvs_get_u16(nvs, NVS_KEY_PORT, &port);
        len = sizeof(username);   nvs_get_str(nvs, NVS_KEY_USER, username,   &len);
        len = sizeof(client_id);  nvs_get_str(nvs, NVS_KEY_CID,  client_id,  &len);
        len = sizeof(pub_topic);  nvs_get_str(nvs, NVS_KEY_PUB,  pub_topic,  &len);
        len = sizeof(sub_topic);  nvs_get_str(nvs, NVS_KEY_SUB,  sub_topic,  &len);
        nvs_close(nvs);
    }

    uint8_t  pin_state          = DEFAULT_GPIO_PIN_STATE;
    uint8_t  pin_ctrl           = DEFAULT_GPIO_PIN_CTRL;
    uint16_t toggle_interval_ms = CTRL_SIG_TOGGLE_INTERVAL_MS;
    nvs_handle_t nvs_gpio;
    if (nvs_open("gpio_config", NVS_READONLY, &nvs_gpio) == ESP_OK) {
        nvs_get_u8(nvs_gpio,  "pin_state", &pin_state);
        nvs_get_u8(nvs_gpio,  "pin_ctrl",  &pin_ctrl);
        nvs_get_u16(nvs_gpio, "toggle_ms", &toggle_interval_ms);
        nvs_close(nvs_gpio);
    }

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddStringToObject(obj, "broker_uri", broker_uri);
    cJSON_AddNumberToObject(obj, "port", port);
    cJSON_AddStringToObject(obj, "username", username);
    cJSON_AddStringToObject(obj, "client_id", client_id);
    cJSON_AddStringToObject(obj, "pub_topic", pub_topic);
    cJSON_AddStringToObject(obj, "sub_topic", sub_topic);
    cJSON_AddNumberToObject(obj, "pin_state", pin_state);
    cJSON_AddNumberToObject(obj, "pin_ctrl",  pin_ctrl);
    cJSON_AddNumberToObject(obj, "toggle_interval_ms", toggle_interval_ms);
    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: POST /api/config ────────────────────────── */

static void restart_task(void *) {
    vTaskDelay(800 / portTICK_PERIOD_MS);
    esp_restart();
}

static esp_err_t handler_config_post(httpd_req_t *req) {
    char buf[512];
    if (recv_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Read error");
        return ESP_FAIL;
    }

    cJSON *obj = cJSON_Parse(buf);
    if (!obj) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    nvs_handle_t nvs;
    if (nvs_open(NVS_NS, NVS_READWRITE, &nvs) != ESP_OK) {
        cJSON_Delete(obj);
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "NVS error");
        return ESP_FAIL;
    }

    const cJSON *item;
    item = cJSON_GetObjectItemCaseSensitive(obj, "broker_uri");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_URI, item->valuestring);

    item = cJSON_GetObjectItemCaseSensitive(obj, "port");
    if (cJSON_IsNumber(item)) nvs_set_u16(nvs, NVS_KEY_PORT, (uint16_t)item->valuedouble);

    item = cJSON_GetObjectItemCaseSensitive(obj, "username");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_USER, item->valuestring);

    item = cJSON_GetObjectItemCaseSensitive(obj, "password");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_PASS, item->valuestring);

    item = cJSON_GetObjectItemCaseSensitive(obj, "client_id");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_CID, item->valuestring);

    item = cJSON_GetObjectItemCaseSensitive(obj, "pub_topic");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_PUB, item->valuestring);

    item = cJSON_GetObjectItemCaseSensitive(obj, "sub_topic");
    if (cJSON_IsString(item)) nvs_set_str(nvs, NVS_KEY_SUB, item->valuestring);

    nvs_commit(nvs);
    nvs_close(nvs);

    nvs_handle_t nvs_gpio;
    if (nvs_open("gpio_config", NVS_READWRITE, &nvs_gpio) == ESP_OK) {
        item = cJSON_GetObjectItemCaseSensitive(obj, "pin_state");
        if (cJSON_IsNumber(item)) nvs_set_u8(nvs_gpio, "pin_state", (uint8_t)item->valuedouble);

        item = cJSON_GetObjectItemCaseSensitive(obj, "pin_ctrl");
        if (cJSON_IsNumber(item)) nvs_set_u8(nvs_gpio, "pin_ctrl", (uint8_t)item->valuedouble);

        item = cJSON_GetObjectItemCaseSensitive(obj, "toggle_interval_ms");
        if (cJSON_IsNumber(item)) nvs_set_u16(nvs_gpio, "toggle_ms", (uint16_t)item->valuedouble);

        nvs_commit(nvs_gpio);
        nvs_close(nvs_gpio);
    }

    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"restart\":true}");

    xTaskCreate(restart_task, "restart", 1024, nullptr, 5, nullptr);
    return ESP_OK;
}

/* ── REST API: GET /api/mqtt/status ────────────────────────── */

static esp_err_t handler_mqtt_status(httpd_req_t *req) {
    char broker_uri[128] = DEFAULT_MQTT_BROKER_URI;
    char pub_topic_buf[128] = DEFAULT_MQTT_PUBLISH_TOPIC_DEVICE;
    char sub_topic_buf[128] = DEFAULT_MQTT_SUBSCRIBE_TOPIC_DEVICE;

    nvs_handle_t nvs;
    if (nvs_open(NVS_NS, NVS_READONLY, &nvs) == ESP_OK) {
        size_t len;
        len = sizeof(broker_uri);    nvs_get_str(nvs, NVS_KEY_URI, broker_uri,    &len);
        len = sizeof(pub_topic_buf); nvs_get_str(nvs, NVS_KEY_PUB, pub_topic_buf, &len);
        len = sizeof(sub_topic_buf); nvs_get_str(nvs, NVS_KEY_SUB, sub_topic_buf, &len);
        nvs_close(nvs);
    }

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddBoolToObject(obj, "connected", mqtt_is_connected());
    cJSON_AddStringToObject(obj, "broker_uri", broker_uri);
    cJSON_AddStringToObject(obj, "pub_topic", pub_topic_buf);
    cJSON_AddStringToObject(obj, "sub_topic", sub_topic_buf);
    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: POST /api/reboot ────────────────────────────── */

static esp_err_t handler_reboot(httpd_req_t *req) {
    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true}");
    xTaskCreate(restart_task, "reboot", 1024, nullptr, 5, nullptr);
    return ESP_OK;
}

/* ── REST API: GET /api/wifi/status ────────────────────────── */

static esp_err_t handler_wifi_status(httpd_req_t *req) {
    cJSON *obj = cJSON_CreateObject();

    if (wifi_is_ap_mode()) {
        char ap_ssid[32] = {};
        wifi_get_soft_ap_ssid(ap_ssid, sizeof(ap_ssid));

        char ap_ip[16] = "192.168.4.1";
        esp_netif_t *ap_netif = esp_netif_get_handle_from_ifkey("WIFI_AP_DEF");
        if (ap_netif) {
            esp_netif_ip_info_t ip_info = {};
            if (esp_netif_get_ip_info(ap_netif, &ip_info) == ESP_OK)
                snprintf(ap_ip, sizeof(ap_ip), IPSTR, IP2STR(&ip_info.ip));
        }

        cJSON_AddStringToObject(obj, "mode", "ap");
        cJSON_AddBoolToObject(obj, "connected", false);
        cJSON_AddStringToObject(obj, "ap_ssid", ap_ssid);
        cJSON_AddStringToObject(obj, "ip", ap_ip);
    } else {
        wifi_ap_record_t ap = {};
        bool connected = (esp_wifi_sta_get_ap_info(&ap) == ESP_OK);

        char ip_str[16] = "";
        if (connected) {
            esp_netif_t *netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
            if (netif) {
                esp_netif_ip_info_t ip_info = {};
                if (esp_netif_get_ip_info(netif, &ip_info) == ESP_OK)
                    snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));
            }
        }

        cJSON_AddStringToObject(obj, "mode", "sta");
        cJSON_AddBoolToObject(obj, "connected", connected);
        cJSON_AddStringToObject(obj, "ssid", connected ? (char *)ap.ssid : "");
        cJSON_AddNumberToObject(obj, "rssi", connected ? ap.rssi : 0);
        cJSON_AddStringToObject(obj, "ip", ip_str);
    }

    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: GET /api/wifi/scan ──────────────────────────── */

static esp_err_t handler_wifi_scan(httpd_req_t *req) {
    wifi_scan_config_t scan_cfg = {};
    scan_cfg.show_hidden = false;

    esp_err_t err = esp_wifi_scan_start(&scan_cfg, true);  // blocking (~2s)
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "WiFi scan failed: %s", esp_err_to_name(err));
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "Scan failed");
        return ESP_FAIL;
    }

    uint16_t total = 0;
    esp_wifi_scan_get_ap_num(&total);
    if (total == 0) {
        httpd_resp_set_type(req, "application/json");
        httpd_resp_sendstr(req, "{\"aps\":[]}");
        return ESP_OK;
    }
    if (total > 24) total = 24;

    wifi_ap_record_t *records = (wifi_ap_record_t *)malloc(total * sizeof(wifi_ap_record_t));
    if (!records) {
        httpd_resp_send_err(req, HTTPD_500_INTERNAL_SERVER_ERROR, "OOM");
        return ESP_FAIL;
    }
    esp_wifi_scan_get_ap_records(&total, records);

    // SSID 중복 제거 (가장 강한 신호 기준, 스캔 결과는 이미 RSSI 내림차순 정렬)
    cJSON *arr = cJSON_CreateArray();
    for (int i = 0; i < total; i++) {
        if (strlen((char *)records[i].ssid) == 0) continue;

        bool dup = false;
        for (int j = 0; j < cJSON_GetArraySize(arr); j++) {
            cJSON *s = cJSON_GetObjectItem(cJSON_GetArrayItem(arr, j), "ssid");
            if (s && strcmp(s->valuestring, (char *)records[i].ssid) == 0) {
                dup = true;
                break;
            }
        }
        if (dup) continue;

        cJSON *ap = cJSON_CreateObject();
        cJSON_AddStringToObject(ap, "ssid",     (char *)records[i].ssid);
        cJSON_AddNumberToObject(ap, "rssi",     records[i].rssi);
        cJSON_AddNumberToObject(ap, "authmode", records[i].authmode);
        cJSON_AddItemToArray(arr, ap);
    }
    free(records);

    cJSON *obj = cJSON_CreateObject();
    cJSON_AddItemToObject(obj, "aps", arr);
    char *body = cJSON_PrintUnformatted(obj);
    cJSON_Delete(obj);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, body);
    free(body);
    return ESP_OK;
}

/* ── REST API: POST /api/wifi/connect ──────────────────────── */

static esp_err_t handler_wifi_connect(httpd_req_t *req) {
    char buf[256];
    if (recv_body(req, buf, sizeof(buf)) != ESP_OK) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Read error");
        return ESP_FAIL;
    }

    cJSON *obj = cJSON_Parse(buf);
    if (!obj) {
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Invalid JSON");
        return ESP_FAIL;
    }

    const cJSON *ssid_item = cJSON_GetObjectItemCaseSensitive(obj, "ssid");
    const cJSON *pass_item = cJSON_GetObjectItemCaseSensitive(obj, "password");

    if (!cJSON_IsString(ssid_item) || strlen(ssid_item->valuestring) == 0) {
        cJSON_Delete(obj);
        httpd_resp_send_err(req, HTTPD_400_BAD_REQUEST, "Missing ssid");
        return ESP_FAIL;
    }

    wifi_config_t wifi_cfg = {};
    strncpy((char *)wifi_cfg.sta.ssid, ssid_item->valuestring,
            sizeof(wifi_cfg.sta.ssid) - 1);
    if (cJSON_IsString(pass_item) && strlen(pass_item->valuestring) > 0)
        strncpy((char *)wifi_cfg.sta.password, pass_item->valuestring,
                sizeof(wifi_cfg.sta.password) - 1);
    cJSON_Delete(obj);

    // Flash에 저장 (재시작 후 자동으로 새 자격증명으로 연결)
    esp_wifi_set_config(WIFI_IF_STA, &wifi_cfg);

    httpd_resp_set_type(req, "application/json");
    httpd_resp_sendstr(req, "{\"ok\":true,\"restart\":true}");

    xTaskCreate(restart_task, "wifi_restart", 1024, nullptr, 5, nullptr);
    return ESP_OK;
}

/* ── SPIFFS 초기화 ─────────────────────────────────────── */

static bool init_spiffs() {
    esp_vfs_spiffs_conf_t conf = {};
    conf.base_path = "/spiffs";
    conf.partition_label = nullptr;
    conf.max_files = 5;
    conf.format_if_mount_failed = false;

    esp_err_t ret = esp_vfs_spiffs_register(&conf);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "SPIFFS mount failed: %s", esp_err_to_name(ret));
        return false;
    }

    size_t total = 0, used = 0;
    esp_spiffs_info(nullptr, &total, &used);
    ESP_LOGI(TAG, "SPIFFS mounted: total=%u used=%u", total, used);
    return true;
}

/* ── HTTP 서버 시작 ────────────────────────────────────── */

bool initialize_httpserver() {
    if (!init_spiffs())
        return false;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.max_uri_handlers = 16;

    if (httpd_start(&server, &cfg) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start HTTP server");
        return false;
    }

    httpd_uri_t uris[] = {
        { "/",                 HTTP_GET,  handler_index,        nullptr },
        { "/style.css",        HTTP_GET,  handler_css,          nullptr },
        { "/script.js",        HTTP_GET,  handler_js,           nullptr },
        { "/favicon.svg",      HTTP_GET,  handler_favicon,      nullptr },
        { "/api/state",        HTTP_GET,  handler_state_get,    nullptr },
        { "/api/control",      HTTP_POST, handler_control_post, nullptr },
        { "/api/info",         HTTP_GET,  handler_info_get,     nullptr },
        { "/api/config",       HTTP_GET,  handler_config_get,   nullptr },
        { "/api/config",       HTTP_POST, handler_config_post,  nullptr },
        { "/api/mqtt/status",  HTTP_GET,  handler_mqtt_status,  nullptr },
        { "/api/wifi/status",  HTTP_GET,  handler_wifi_status,  nullptr },
        { "/api/wifi/scan",    HTTP_GET,  handler_wifi_scan,    nullptr },
        { "/api/wifi/connect", HTTP_POST, handler_wifi_connect, nullptr },
        { "/api/reboot",       HTTP_POST, handler_reboot,       nullptr },
    };

    for (auto &u : uris)
        httpd_register_uri_handler(server, &u);

    ESP_LOGI(TAG, "HTTP server started on port %d", cfg.server_port);
    return true;
}
