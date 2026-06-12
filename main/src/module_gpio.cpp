#include "module_gpio.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "driver/gpio.h"
#include "esp_log.h"
#include "nvs.h"
#include "defines.h"
#include "module_mqtt.h"

static const char *TAG = "GPIO";
static QueueHandle_t queue_gpio = nullptr;
static uint8_t gpio_pin_state = DEFAULT_GPIO_PIN_STATE;
static uint8_t gpio_pin_ctrl = DEFAULT_GPIO_PIN_CTRL;
static uint16_t ctrl_toggle_interval_ms = CTRL_SIG_TOGGLE_INTERVAL_MS;

static void IRAM_ATTR gpio_interrupt_handler(void *arg) {
    uint32_t io_num = (uint32_t)(uintptr_t)arg;
    xQueueSendFromISR(queue_gpio, &io_num, nullptr);
}

static void state_isr_task(void *params) {
    uint32_t io_num;
    while (true) {
        if (xQueueReceive(queue_gpio, &io_num, portMAX_DELAY)) {
            int state = get_state_level();
            ESP_LOGI(TAG, "State GPIO(%u) Interrupt - Level = %d", io_num, state);
            mqtt_publish_current_state(state);
        }
    }
}

static bool set_ctrl_pin_as_input() {
    if (gpio_set_direction((gpio_num_t)gpio_pin_ctrl, GPIO_MODE_INPUT) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set GPIO(%d) mode as input", gpio_pin_ctrl);
        return false;
    }

    return true;
}

static bool set_ctrl_pin_as_output() {
    if (gpio_set_direction((gpio_num_t)gpio_pin_ctrl, GPIO_MODE_OUTPUT) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set GPIO(%d) mode as output", gpio_pin_ctrl);
        return false;
    }

    return true;
}

bool initialize_gpio() {
    // NVS에서 핀 번호 읽기, 없으면 defines.h 기본값 사용
    nvs_handle_t nvs;
    if (nvs_open("gpio_config", NVS_READONLY, &nvs) == ESP_OK) {
        nvs_get_u8(nvs, "pin_state", &gpio_pin_state);
        nvs_get_u8(nvs, "pin_ctrl", &gpio_pin_ctrl);
        nvs_get_u16(nvs, "toggle_ms", &ctrl_toggle_interval_ms);
        nvs_close(nvs);
        ESP_LOGI(TAG, "Loaded GPIO config from NVS (state: %u, ctrl: %u, toggle: %ums)",
                 gpio_pin_state, gpio_pin_ctrl, ctrl_toggle_interval_ms);
    }

    queue_gpio = xQueueCreate(10, sizeof(uint32_t));
    xTaskCreate(state_isr_task, "STATE_ISR_TASK", 2048, nullptr, 1, nullptr);

    gpio_config_t config = {};

    // On/Off Control GPIO (IN/OUT)
    config.pin_bit_mask = 1ULL << gpio_pin_ctrl;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_DISABLE;
    if (gpio_config(&config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure ctrl GPIO(%u)", gpio_pin_ctrl);
        return false;
    }
    set_ctrl_pin_as_input();

    // State GPIO (IN)
    config.pin_bit_mask = 1ULL << gpio_pin_state;
    config.mode = GPIO_MODE_INPUT;
    config.pull_up_en = GPIO_PULLUP_DISABLE;
    config.pull_down_en = GPIO_PULLDOWN_DISABLE;
    config.intr_type = GPIO_INTR_ANYEDGE;
    if (gpio_config(&config) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure state GPIO(%u)", gpio_pin_state);
        return false;
    }

    if (gpio_install_isr_service(0) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to install interrupt service routine");
        return false;
    }

    if (gpio_isr_handler_add((gpio_num_t)gpio_pin_state, gpio_interrupt_handler,
                             (void *)(uintptr_t)gpio_pin_state) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to add isr handler");
        return false;
    }

    ESP_LOGI(TAG, "Configured GPIO (state: %u, ctrl: %u)", gpio_pin_state, gpio_pin_ctrl);
    return true;
}

bool set_ctrl_level(uint32_t level) {
    if (gpio_set_level((gpio_num_t)gpio_pin_ctrl, level) != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set GPIO(%d) level as %u", gpio_pin_ctrl, level);
        return false;
    }

    return true;
}

bool toggle_ctrl_signal() {
    set_ctrl_pin_as_output();

    if (!set_ctrl_level(0)) {
        return false;
    }

    vTaskDelay(ctrl_toggle_interval_ms / portTICK_PERIOD_MS);

    if (!set_ctrl_level(1)) {
        return false;
    }

    set_ctrl_pin_as_input();
    return true;
}

int get_state_level() {
    return gpio_get_level((gpio_num_t)gpio_pin_state);
}
