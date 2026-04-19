#include "cli.h"
#include "config.h"
#include "dht22.h"

#include <string.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "driver/usb_serial_jtag.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_log.h"
#include "esp_system.h"
#include "esp_mac.h"

#ifndef APP_VERSION
#define APP_VERSION "0.0.0-dev"
#endif

static const char *TAG = "cli";

// ── act 핀 테이블 (D1~D3) ─────────────────────────────────

typedef struct { const char *name; int gpio; } act_pin_t;

static const act_pin_t ACT_PINS[] = {
    {"D1", 6},
    {"D2", 7},
    {"D3", 10},
};
#define ACT_PIN_COUNT (sizeof(ACT_PINS) / sizeof(ACT_PINS[0]))

static bool s_act_inited = false;

static void act_init_once(void)
{
    if (s_act_inited) return;
    for (int i = 0; i < ACT_PIN_COUNT; i++) {
        gpio_config_t io = {
            .pin_bit_mask  = (1ULL << ACT_PINS[i].gpio),
            .mode          = GPIO_MODE_OUTPUT,
            .pull_up_en    = GPIO_PULLUP_DISABLE,
            .pull_down_en  = GPIO_PULLDOWN_DISABLE,
            .intr_type     = GPIO_INTR_DISABLE,
        };
        gpio_config(&io);
        gpio_set_level(ACT_PINS[i].gpio, 0);
    }
    s_act_inited = true;
}

// ── ADC (A1 = GPIO1 = ADC1_CH1) ───────────────────────────

static adc_oneshot_unit_handle_t s_adc1 = NULL;

static void adc_init_once(void)
{
    if (s_adc1) return;
    adc_oneshot_unit_init_cfg_t init_cfg = {.unit_id = ADC_UNIT_1};
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&init_cfg, &s_adc1));
    adc_oneshot_chan_cfg_t ch_cfg = {
        .bitwidth = ADC_BITWIDTH_DEFAULT,
        .atten    = ADC_ATTEN_DB_12,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc1, ADC_CHANNEL_1, &ch_cfg));
}

// ── 토크나이저 ─────────────────────────────────────────────

int cli_tokenize(char *line, cli_tokens_t *out)
{
    out->count = 0;

    char *p = line;
    while (*p && out->count < CLI_MAX_TOKENS) {
        while (*p == ' ' || *p == '\t') p++;
        if (*p == '\0') break;

        out->tokens[out->count++] = p;

        while (*p && *p != ' ' && *p != '\t') p++;
        if (*p) {
            *p = '\0';
            p++;
        }
    }
    return out->count;
}

// ── 디스패처 ───────────────────────────────────────────────

void cli_dispatch(cli_tokens_t *tokens, char *resp, size_t resp_size)
{
    if (tokens->count == 0) {
        snprintf(resp, resp_size, "{\"result\":\"fail\",\"ms\":\"need command\"}");
        return;
    }

    const char *cmd = tokens->tokens[0];

    if (strcmp(cmd, "about") == 0) {
        uint8_t mac[6];
        esp_read_mac(mac, ESP_MAC_BT);
        snprintf(resp, resp_size,
                 "{\"result\":\"ok\",\"app\":\"ZeroSensorBLE\","
                 "\"version\":\"" APP_VERSION "\","
                 "\"chipid\":\"%02x:%02x:%02x:%02x:%02x:%02x\"}",
                 mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);

    } else if (strcmp(cmd, "reboot") == 0) {
        snprintf(resp, resp_size, "{\"result\":\"ok\",\"ms\":\"rebooting\"}");

    } else if (strcmp(cmd, "config") == 0) {
        config_cmd(tokens->tokens, tokens->count, resp, resp_size);

    } else if (strcmp(cmd, "sen") == 0) {
        const char *sub = (tokens->count >= 2) ? tokens->tokens[1] : "";

        if (strcmp(sub, "dht") == 0) {
            dht22_data_t d;
            esp_err_t err = dht22_get_last(&d);
            int pin = dht22_get_gpio();
            if (err == ESP_OK) {
                snprintf(resp, resp_size,
                         "{\"result\":\"ok\",\"pin\":%d,\"temp\":%.1f,\"humi\":%.1f}",
                         pin, d.temperature, d.humidity);
            } else {
                snprintf(resp, resp_size,
                         "{\"result\":\"fail\",\"pin\":%d,\"ms\":\"no data yet\"}",
                         pin);
            }

        } else if (strcmp(sub, "a1") == 0) {
            adc_init_once();
            int raw;
            esp_err_t err = adc_oneshot_read(s_adc1, ADC_CHANNEL_1, &raw);
            if (err == ESP_OK) {
                snprintf(resp, resp_size,
                         "{\"result\":\"ok\",\"pin\":1,\"raw\":%d}", raw);
            } else {
                snprintf(resp, resp_size,
                         "{\"result\":\"fail\",\"ms\":\"adc read error\"}");
            }

        } else {
            snprintf(resp, resp_size,
                     "{\"result\":\"fail\",\"ms\":\"usage: sen dht|a1\"}");
        }

    } else if (strcmp(cmd, "act") == 0) {
        if (tokens->count < 3) {
            snprintf(resp, resp_size,
                     "{\"result\":\"fail\",\"ms\":\"usage: act <pin> <on|off>\"}");
            return;
        }
        const char *pin_name = tokens->tokens[1];
        const char *state    = tokens->tokens[2];

        int gpio = -1;
        for (int i = 0; i < (int)ACT_PIN_COUNT; i++) {
            if (strcmp(ACT_PINS[i].name, pin_name) == 0) {
                gpio = ACT_PINS[i].gpio;
                break;
            }
        }
        if (gpio < 0) {
            snprintf(resp, resp_size,
                     "{\"result\":\"fail\",\"ms\":\"unknown pin\"}");
            return;
        }

        int level;
        if (strcmp(state, "on") == 0)       level = 1;
        else if (strcmp(state, "off") == 0) level = 0;
        else {
            snprintf(resp, resp_size,
                     "{\"result\":\"fail\",\"ms\":\"state must be on or off\"}");
            return;
        }

        act_init_once();
        gpio_set_level(gpio, level);
        snprintf(resp, resp_size,
                 "{\"result\":\"ok\",\"pin\":\"%s\",\"gpio\":%d,\"state\":\"%s\"}",
                 pin_name, gpio, state);

    } else {
        snprintf(resp, resp_size, "{\"result\":\"fail\",\"ms\":\"unknown command\"}");
    }
}

// ── USB Serial/JTAG 헬퍼 ──────────────────────────────────

static void usb_serial_write(const char *data, size_t len)
{
    size_t sent = 0;
    while (sent < len) {
        int n = usb_serial_jtag_write_bytes(data + sent, len - sent, pdMS_TO_TICKS(1000));
        if (n > 0) sent += n;
        else break;
    }
}

// ── CLI 태스크 ─────────────────────────────────────────────

void cli_task(void *arg)
{
    usb_serial_jtag_driver_config_t usb_cfg = {
        .tx_buffer_size = 1024,
        .rx_buffer_size = 1024,
    };
    usb_serial_jtag_driver_install(&usb_cfg);

    char line[CLI_MAX_LINE];
    int  pos = 0;

    ESP_LOGI(TAG, "CLI ready (USB Serial/JTAG)");

    while (1) {
        uint8_t ch;
        int len = usb_serial_jtag_read_bytes(&ch, 1, pdMS_TO_TICKS(100));
        if (len <= 0) continue;

        if (ch == '\n' || ch == '\r') {
            if (pos == 0) continue;
            line[pos] = '\0';
            pos = 0;

            cli_tokens_t tokens;
            cli_tokenize(line, &tokens);

            char resp[CLI_MAX_RESP];
            cli_dispatch(&tokens, resp, sizeof(resp));

            usb_serial_write(resp, strlen(resp));
            usb_serial_write("\r\n", 2);

            if (tokens.count > 0 && strcmp(tokens.tokens[0], "reboot") == 0) {
                vTaskDelay(pdMS_TO_TICKS(200));
                esp_restart();
            }
        } else {
            if (pos < CLI_MAX_LINE - 1) {
                line[pos++] = (char)ch;
            }
        }
    }
}

