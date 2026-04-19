#include "dht22.h"

#include <string.h>
#include <stdint.h>
#include <stddef.h>
#include <stdlib.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_log.h"

#include "led.h"
#include "config.h"

static const char *TAG = "dht22";

#define DHT22_START_LOW_MS         2
#define DHT_COMPAT_START_LOW_MS   20
#define DHT22_START_RELEASE_US    55
#define DHT22_LEVEL_TIMEOUT_US   1000
#define DHT22_SAMPLE_INTERVAL_MS 2500
#define DHT22_SWITCH_AFTER_FAILS   3
#define DHT22_INITIAL_RETRY_MS   500

// FreeRTOS 크리티컬 섹션 뮤텍스
static portMUX_TYPE s_mux = portMUX_INITIALIZER_UNLOCKED;

// 마지막 측정값
static dht22_data_t s_last      = {0};
static bool         s_has_data  = false;
static int          s_active_gpio = DHT22_GPIO;
static size_t       s_probe_idx = 0;
static uint32_t     s_sample_interval_ms = DHT22_SAMPLE_INTERVAL_MS;

// 현재 배선 오해를 줄이기 위해 초기 실패 시 순차적으로 fallback 탐색
static const int s_probe_pins[] = { DHT22_GPIO, 4, 2 };
static const size_t s_probe_pin_count = sizeof(s_probe_pins) / sizeof(s_probe_pins[0]);

static void dht22_configure_gpio(int gpio)
{
    gpio_config_t io = {
        .pin_bit_mask   = (1ULL << gpio),
        .mode           = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en     = GPIO_PULLUP_ENABLE,
        .pull_down_en   = GPIO_PULLDOWN_DISABLE,
        .intr_type      = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    gpio_set_level(gpio, 1);  // idle HIGH
}

static bool dht22_switch_next_gpio(void)
{
    for (size_t step = 1; step <= s_probe_pin_count; ++step) {
        size_t next = (s_probe_idx + step) % s_probe_pin_count;
        int gpio = s_probe_pins[next];
        if (gpio == s_active_gpio) continue;

        s_probe_idx = next;
        s_active_gpio = gpio;
        dht22_configure_gpio(s_active_gpio);
        ESP_LOGW(TAG, "switching DHT22 probe pin to GPIO%d", s_active_gpio);
        return true;
    }
    return false;
}

// ── GPIO 헬퍼 ──────────────────────────────────────────────

// level이 될 때까지 대기. 반환값: 소요 µs, 타임아웃 시 -1
static int wait_for_level(int level, int timeout_us)
{
    int elapsed = 0;
    while (gpio_get_level(s_active_gpio) != level) {
        if (elapsed >= timeout_us) return -1;
        esp_rom_delay_us(1);
        elapsed++;
    }
    return elapsed;
}

static void dht22_release_bus(void)
{
    gpio_set_direction(s_active_gpio, GPIO_MODE_INPUT_OUTPUT_OD);
    gpio_set_level(s_active_gpio, 1);
    gpio_pullup_en(s_active_gpio);
}

// ── DHT22 한 번 읽기 ───────────────────────────────────────

static esp_err_t dht22_read_frame(dht22_data_t *out, int start_low_ms)
{
    uint8_t data[5] = {0};
    const char *timeout_phase = "unknown";
    int idle_before = gpio_get_level(s_active_gpio);

    // 1. 시작 신호: 출력 모드로 LOW 유지.
    // FreeRTOS tick(현재 100Hz)로는 2ms가 0 tick이 되므로 busy-wait로 직접 유지한다.
    gpio_set_direction(s_active_gpio, GPIO_MODE_OUTPUT_OD);
    gpio_set_level(s_active_gpio, 0);
    esp_rom_delay_us((uint32_t)start_low_ms * 1000U);

    // 크리티컬 섹션 시작 (이후 타이밍 정밀도가 필요)
    taskENTER_CRITICAL(&s_mux);

    gpio_set_level(s_active_gpio, 1);     // 라인 해제 (풀업으로 HIGH)
    esp_rom_delay_us(DHT22_START_RELEASE_US);
    gpio_set_direction(s_active_gpio, GPIO_MODE_INPUT);
    gpio_pullup_en(s_active_gpio);

    // 2. DHT 응답 확인: 80µs LOW → 80µs HIGH → 데이터 시작
    timeout_phase = "resp_low";
    if (wait_for_level(0, DHT22_LEVEL_TIMEOUT_US) < 0) goto timeout;   // LOW 진입
    timeout_phase = "resp_high";
    if (wait_for_level(1, DHT22_LEVEL_TIMEOUT_US) < 0) goto timeout;   // HIGH 진입
    timeout_phase = "data_start_low";
    if (wait_for_level(0, DHT22_LEVEL_TIMEOUT_US) < 0) goto timeout;   // 데이터 LOW 시작

    // 3. 40비트 수신
    //    각 비트: 50µs LOW → HIGH 기간(26-28µs=0, 70µs=1)
    //    절대 임계값보다 LOW/HIGH 상대 길이를 비교하는 쪽이 CPU/드라이버 오버헤드 변화에 더 강하다.
    for (int i = 0; i < 40; i++) {
        timeout_phase = "bit_wait_high";
        int low_us = wait_for_level(1, DHT22_LEVEL_TIMEOUT_US);             // LOW 기간 측정
        if (low_us < 0) goto timeout;
        timeout_phase = "bit_wait_low";
        int high_us = wait_for_level(0, DHT22_LEVEL_TIMEOUT_US);            // HIGH 기간 측정
        if (high_us < 0) goto timeout;

        data[i / 8] <<= 1;
        if (high_us > low_us) data[i / 8] |= 1;
    }

    taskEXIT_CRITICAL(&s_mux);
    dht22_release_bus();

    // 4. 체크섬 검증
    if (data[4] != ((data[0] + data[1] + data[2] + data[3]) & 0xFF)) {
        ESP_LOGW(TAG, "checksum error  raw=%02x %02x %02x %02x %02x",
                 data[0], data[1], data[2], data[3], data[4]);
        return ESP_ERR_INVALID_CRC;
    }

    // DHT22: humidity = 16bit / 10, temperature = signed 16bit / 10
    uint16_t raw_humi = ((uint16_t)data[0] << 8) | data[1];
    uint16_t raw_temp = ((uint16_t)(data[2] & 0x7F) << 8) | data[3];

    out->humidity = (float)raw_humi * 0.1f;
    out->temperature = (float)raw_temp * 0.1f;
    if (data[2] & 0x80) {
        out->temperature = -out->temperature;
    }
    return ESP_OK;

timeout:
    taskEXIT_CRITICAL(&s_mux);
    int level_now = gpio_get_level(s_active_gpio);
    dht22_release_bus();
    ESP_LOGW(TAG, "timeout phase=%s pin=%d start=%dms idle=%d now=%d",
             timeout_phase, s_active_gpio, start_low_ms, idle_before, level_now);
    return ESP_ERR_TIMEOUT;
}

static esp_err_t dht22_read_once(dht22_data_t *out)
{
    esp_err_t err = dht22_read_frame(out, DHT22_START_LOW_MS);
    if (err != ESP_ERR_TIMEOUT) return err;

    // 라벨/모듈 혼선(DHT11 계열 start pulse) 대비 호환 재시도
    err = dht22_read_frame(out, DHT_COMPAT_START_LOW_MS);
    if (err == ESP_OK) {
        ESP_LOGW(TAG, "sensor responded only with long start pulse (%dms)", DHT_COMPAT_START_LOW_MS);
    }
    return err;
}

// ── 주기 측정 태스크 ───────────────────────────────────────

static void dht22_task(void *arg)
{
    // 첫 측정 전 안정화 대기 (DHT22 파워업).
    vTaskDelay(pdMS_TO_TICKS(2000));
    int consecutive_timeouts = 0;

    while (1) {
        dht22_data_t reading;
        esp_err_t err = dht22_read_once(&reading);

        if (err == ESP_OK) {
            s_last     = reading;
            s_has_data = true;
            consecutive_timeouts = 0;
            led_signal_sample();

            // ESP_LOGI(TAG, "temp=%.1f°C  humi=%.1f%%",
            //          reading.temperature, reading.humidity);
        } else {
            ESP_LOGW(TAG, "read failed on GPIO%d: %s", s_active_gpio, esp_err_to_name(err));
            if (!s_has_data && err == ESP_ERR_TIMEOUT) {
                consecutive_timeouts++;
                if (consecutive_timeouts >= DHT22_SWITCH_AFTER_FAILS) {
                    dht22_switch_next_gpio();
                    consecutive_timeouts = 0;
                }
            }
        }

        // 첫 데이터를 받기 전까지는 짧게 backoff 해서 부팅 직후 데이터 공백을 줄인다.
        // (실측: 첫 read 는 거의 매번 timeout 이고 두 번째 read 부터 성공.)
        // 한 번이라도 성공하면 config 의 interval 값을 그대로 사용.
        uint32_t delay_ms = s_has_data ? s_sample_interval_ms : DHT22_INITIAL_RETRY_MS;
        vTaskDelay(pdMS_TO_TICKS(delay_ms));
    }
}

// ── 공개 API ───────────────────────────────────────────────

void dht22_init(void)
{
    // 1. GPIO 를 먼저 configure 해서 라인을 idle HIGH 로 풀업.
    s_active_gpio = DHT22_GPIO;
    s_probe_idx = 0;
    for (size_t i = 0; i < s_probe_pin_count; ++i) {
        if (s_probe_pins[i] == s_active_gpio) {
            s_probe_idx = i;
            break;
        }
    }
    dht22_configure_gpio(s_active_gpio);

    // 2. config 에서 측정 주기 로드 (없으면 기본값, 2000 미만은 clamp).
    uint32_t interval_ms = DHT22_SAMPLE_INTERVAL_MS;
    char interval_buf[16];
    if (config_get_copy("interval", interval_buf, sizeof(interval_buf)) == ESP_OK) {
        int v = atoi(interval_buf);
        if (v > 0) interval_ms = (uint32_t)v;
    }
    if (interval_ms < 2000) {
        ESP_LOGW(TAG, "interval %lums below DHT22 minimum, clamping to 2000ms",
                 (unsigned long)interval_ms);
        interval_ms = 2000;
    }
    s_sample_interval_ms = interval_ms;

    // 3. 측정 태스크 생성.
    xTaskCreate(dht22_task, "dht22_task", 2048, NULL, 4, NULL);
    ESP_LOGI(TAG, "DHT22 init done (GPIO%d, fallback: GPIO4/GPIO2, interval=%lums)",
             s_active_gpio, (unsigned long)s_sample_interval_ms);
}

esp_err_t dht22_get_last(dht22_data_t *out)
{
    if (!s_has_data) return ESP_ERR_NOT_FOUND;
    *out = s_last;
    return ESP_OK;
}

int dht22_get_gpio(void)
{
    return s_active_gpio;
}
