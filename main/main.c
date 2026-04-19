#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "esp_log.h"

#include "config.h"
#include "cli.h"
#include "led.h"
#include "ble.h"
#include "dht22.h"

static const char *TAG = "main";

void app_main(void)
{
    ESP_LOGI(TAG, "ZeroSensorBLE starting...");

    // NVS 기반 설정 초기화
    config_init();

    // RGB LED 초기화 (대기 상태: 빨간색 깜박임)
    led_init();

    // BLE 초기화 및 광고 시작
    ble_init();

    // DHT22 온습도 센서 초기화 (기본 GPIO3, 2.5초 주기 측정)
    dht22_init();

    // CLI 태스크 생성 (USB Serial/JTAG)
    xTaskCreate(cli_task, "cli_task", 4096, NULL, 5, NULL);

    ESP_LOGI(TAG, "System ready");
}

