#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "led_strip.h"
#include "esp_log.h"
#include <stdatomic.h>

#include "led.h"

static const char *TAG = "led";

// Tenstar ESP32-C3 보드: WS2812B RGB LED = GPIO8
#define LED_GPIO   8
#define LED_NUM    1

static led_strip_handle_t s_strip;
static atomic_int s_state = ATOMIC_VAR_INIT(LED_STATE_IDLE);
static atomic_bool s_sample_pending = ATOMIC_VAR_INIT(false);

#define LED_SAMPLE_BLINK_MS 100

void led_set_state(led_state_t state)
{
    atomic_store(&s_state, (int)state);
}

void led_signal_sample(void)
{
    atomic_store(&s_sample_pending, true);
}

static void led_task(void *arg)
{
    while (1) {
        // 센서 측정 이벤트가 도착했으면 짧게 녹색 깜박임. flag 는 한 번에 비움.
        if (atomic_exchange(&s_sample_pending, false)) {
            led_strip_set_pixel(s_strip, 0, 0, 32, 0);  // R=0 G=32 B=0
            led_strip_refresh(s_strip);
            vTaskDelay(pdMS_TO_TICKS(LED_SAMPLE_BLINK_MS));
            // continue 후 다음 loop 에서 IDLE/CONNECTED 패턴으로 자연 복귀
            continue;
        }

        led_state_t st = (led_state_t)atomic_load(&s_state);

        if (st == LED_STATE_CONNECTED) {
            // 파란색 점등
            led_strip_set_pixel(s_strip, 0, 0, 0, 32);  // R=0 G=0 B=32 (밝기 조절)
            led_strip_refresh(s_strip);
            vTaskDelay(pdMS_TO_TICKS(200));
        } else {
            // 대기: 빨간색 0.1초 ON → 0.4초 OFF (0.5초 주기)
            led_strip_set_pixel(s_strip, 0, 32, 0, 0);  // R=32 G=0 B=0
            led_strip_refresh(s_strip);
            vTaskDelay(pdMS_TO_TICKS(100));

            led_strip_clear(s_strip);
            vTaskDelay(pdMS_TO_TICKS(400));
        }
    }
}

void led_init(void)
{
    led_strip_config_t strip_cfg = {
        .strip_gpio_num = LED_GPIO,
        .max_leds = LED_NUM,
        .led_model = LED_MODEL_WS2812,
    };
    led_strip_rmt_config_t rmt_cfg = {
        .resolution_hz = 10 * 1000 * 1000, // 10 MHz
    };

    ESP_ERROR_CHECK(led_strip_new_rmt_device(&strip_cfg, &rmt_cfg, &s_strip));
    led_strip_clear(s_strip);

    xTaskCreate(led_task, "led_task", 2048, NULL, 3, NULL);
    ESP_LOGI(TAG, "LED init done (GPIO%d)", LED_GPIO);
}
