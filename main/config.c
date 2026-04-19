#include "config.h"

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "esp_log.h"
#include "cJSON.h"

static const char *TAG = "config";

static char s_json_buf[CONFIG_MAX_SIZE];
static SemaphoreHandle_t s_config_mutex;

// ── 내부 헬퍼 ──────────────────────────────────────────

static esp_err_t config_ensure_mutex(void)
{
    if (s_config_mutex) return ESP_OK;

    s_config_mutex = xSemaphoreCreateMutex();
    return s_config_mutex ? ESP_OK : ESP_ERR_NO_MEM;
}

static esp_err_t config_lock(void)
{
    esp_err_t err = config_ensure_mutex();
    if (err != ESP_OK) return err;

    return (xSemaphoreTake(s_config_mutex, portMAX_DELAY) == pdTRUE)
        ? ESP_OK
        : ESP_ERR_TIMEOUT;
}

static void config_unlock(void)
{
    if (s_config_mutex) {
        xSemaphoreGive(s_config_mutex);
    }
}

static void config_reset_locked(void)
{
    memcpy(s_json_buf, "{}", 3);
}

static void nvs_write_locked(void)
{
    nvs_handle_t h;
    if (nvs_open(CONFIG_NVS_NAMESPACE, NVS_READWRITE, &h) != ESP_OK) return;
    nvs_set_str(h, CONFIG_NVS_KEY, s_json_buf);
    nvs_commit(h);
    nvs_close(h);
}

static void nvs_read_locked(void)
{
    nvs_handle_t h;
    if (nvs_open(CONFIG_NVS_NAMESPACE, NVS_READONLY, &h) != ESP_OK) {
        config_reset_locked();
        return;
    }
    size_t len = sizeof(s_json_buf);
    if (nvs_get_str(h, CONFIG_NVS_KEY, s_json_buf, &len) != ESP_OK) {
        config_reset_locked();
    }
    nvs_close(h);
}

static cJSON *config_parse_locked(void)
{
    cJSON *root = cJSON_Parse(s_json_buf);
    if (root) return root;

    ESP_LOGW(TAG, "invalid config JSON in NVS, resetting to defaults");
    config_reset_locked();
    nvs_write_locked();
    return cJSON_CreateObject();
}

static esp_err_t config_store_locked(cJSON *root)
{
    char *printed = cJSON_PrintUnformatted(root);
    if (!printed) return ESP_ERR_NO_MEM;

    size_t len = strlen(printed);
    if (len >= sizeof(s_json_buf)) {
        free(printed);
        return ESP_ERR_INVALID_SIZE;
    }

    memcpy(s_json_buf, printed, len + 1);
    free(printed);
    return ESP_OK;
}

static void write_json_message(const char *result, const char *message,
                               char *resp, size_t resp_size)
{
    cJSON *root = cJSON_CreateObject();
    if (!root) {
        snprintf(resp, resp_size,
                 "{\"result\":\"fail\",\"ms\":\"response alloc failed\"}");
        return;
    }

    cJSON_AddStringToObject(root, "result", result);
    cJSON_AddStringToObject(root, "ms", message);

    char *printed = cJSON_PrintUnformatted(root);
    if (printed) {
        snprintf(resp, resp_size, "%s", printed);
        free(printed);
    } else {
        snprintf(resp, resp_size,
                 "{\"result\":\"fail\",\"ms\":\"response encode failed\"}");
    }

    cJSON_Delete(root);
}

// ── 공개 API ───────────────────────────────────────────

void config_init(void)
{
    ESP_ERROR_CHECK(config_ensure_mutex());

    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    ESP_ERROR_CHECK(config_load());
}

esp_err_t config_load(void)
{
    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    nvs_read_locked();

    cJSON *root = config_parse_locked();
    if (!root) {
        config_unlock();
        return ESP_ERR_NO_MEM;
    }

    char loaded[CONFIG_MAX_SIZE];
    memcpy(loaded, s_json_buf, sizeof(s_json_buf));

    cJSON_Delete(root);
    config_unlock();

    ESP_LOGI(TAG, "config loaded: %s", loaded);
    return ESP_OK;
}

esp_err_t config_save(void)
{
    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    cJSON *root = config_parse_locked();
    if (!root) {
        config_unlock();
        return ESP_ERR_NO_MEM;
    }

    cJSON_Delete(root);
    nvs_write_locked();
    config_unlock();
    return ESP_OK;
}

esp_err_t config_clear(void)
{
    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    config_reset_locked();
    nvs_write_locked();
    config_unlock();
    return ESP_OK;
}

esp_err_t config_dump_copy(char *out, size_t out_size)
{
    if (!out || out_size == 0) return ESP_ERR_INVALID_ARG;

    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    size_t len = strlen(s_json_buf);
    if (len >= out_size) {
        config_unlock();
        return ESP_ERR_INVALID_SIZE;
    }

    memcpy(out, s_json_buf, len + 1);
    config_unlock();
    return ESP_OK;
}

esp_err_t config_set(const char *key, const char *value)
{
    if (!key || !value) return ESP_ERR_INVALID_ARG;

    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    cJSON *root = config_parse_locked();
    if (!root) {
        config_unlock();
        return ESP_ERR_NO_MEM;
    }

    // 숫자 판별: 정수이면 Number로 저장
    char *end;
    long num = strtol(value, &end, 10);
    cJSON *added = NULL;

    if (*end == '\0' && end != value) {
        cJSON_DeleteItemFromObject(root, key);
        added = cJSON_AddNumberToObject(root, key, (double)num);
    } else {
        cJSON_DeleteItemFromObject(root, key);
        added = cJSON_AddStringToObject(root, key, value);
    }

    if (!added) {
        cJSON_Delete(root);
        config_unlock();
        return ESP_ERR_NO_MEM;
    }

    err = config_store_locked(root);
    if (err == ESP_OK) {
        nvs_write_locked();
    }

    cJSON_Delete(root);
    config_unlock();
    return err;
}

esp_err_t config_get_copy(const char *key, char *out, size_t out_size)
{
    if (!key || !out || out_size == 0) return ESP_ERR_INVALID_ARG;

    esp_err_t err = config_lock();
    if (err != ESP_OK) return err;

    cJSON *root = config_parse_locked();
    if (!root) {
        config_unlock();
        return ESP_ERR_NO_MEM;
    }

    cJSON *item = cJSON_GetObjectItem(root, key);
    if (!item) {
        cJSON_Delete(root);
        config_unlock();
        return ESP_ERR_NOT_FOUND;
    }

    if (cJSON_IsNumber(item)) {
        if (snprintf(out, out_size, "%d", item->valueint) >= (int)out_size) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            err = ESP_OK;
        }
    } else if (cJSON_IsString(item)) {
        if (snprintf(out, out_size, "%s", item->valuestring ? item->valuestring : "")
            >= (int)out_size) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            err = ESP_OK;
        }
    } else {
        char *p = cJSON_PrintUnformatted(item);
        if (!p) {
            err = ESP_ERR_NO_MEM;
        } else if (strlen(p) >= out_size) {
            err = ESP_ERR_INVALID_SIZE;
        } else {
            memcpy(out, p, strlen(p) + 1);
            err = ESP_OK;
        }
        if (p) free(p);
    }

    cJSON_Delete(root);
    config_unlock();
    return err;
}

// ── CLI 서브커맨드 ─────────────────────────────────────

void config_cmd(char **tokens, int count, char *resp, size_t resp_size)
{
    if (count < 2) {
        snprintf(resp, resp_size, "{\"result\":\"fail\",\"ms\":\"need sub command\"}");
        return;
    }

    const char *sub = tokens[1];

    if (strcmp(sub, "dump") == 0) {
        char json_buf[CONFIG_MAX_SIZE];
        esp_err_t err = config_dump_copy(json_buf, sizeof(json_buf));
        if (err != ESP_OK) {
            write_json_message("fail", "config unavailable", resp, resp_size);
            return;
        }

        int written = snprintf(resp, resp_size,
                               "{\"result\":\"ok\",\"ms\":%s}",
                               json_buf);
        if (written < 0) {
            write_json_message("fail", "config encode failed", resp, resp_size);
        } else if ((size_t)written >= resp_size) {
            write_json_message("fail", "config response too large", resp, resp_size);
        }

    } else if (strcmp(sub, "set") == 0) {
        if (count < 4) {
            write_json_message("fail", "need key and value", resp, resp_size);
            return;
        }
        esp_err_t err = config_set(tokens[2], tokens[3]);
        if (err == ESP_OK) {
            write_json_message("ok", "config set", resp, resp_size);
        } else if (err == ESP_ERR_INVALID_SIZE) {
            write_json_message("fail", "config too large", resp, resp_size);
        } else {
            write_json_message("fail", "config set failed", resp, resp_size);
        }

    } else if (strcmp(sub, "get") == 0) {
        if (count < 3) {
            write_json_message("fail", "need key", resp, resp_size);
            return;
        }
        char value_buf[256];
        esp_err_t err = config_get_copy(tokens[2], value_buf, sizeof(value_buf));
        if (err == ESP_OK) {
            cJSON *root = cJSON_CreateObject();
            if (!root) {
                write_json_message("fail", "response alloc failed", resp, resp_size);
                return;
            }
            cJSON_AddStringToObject(root, "result", "ok");
            cJSON_AddStringToObject(root, "value", value_buf);

            char *printed = cJSON_PrintUnformatted(root);
            if (printed) {
                snprintf(resp, resp_size, "%s", printed);
                free(printed);
            } else {
                write_json_message("fail", "response encode failed", resp, resp_size);
            }
            cJSON_Delete(root);
        } else if (err == ESP_ERR_NOT_FOUND) {
            write_json_message("fail", "key not exist", resp, resp_size);
        } else if (err == ESP_ERR_INVALID_SIZE) {
            write_json_message("fail", "value too large", resp, resp_size);
        } else {
            write_json_message("fail", "config get failed", resp, resp_size);
        }

    } else if (strcmp(sub, "clear") == 0) {
        if (config_clear() == ESP_OK) {
            write_json_message("ok", "config cleared", resp, resp_size);
        } else {
            write_json_message("fail", "config clear failed", resp, resp_size);
        }

    } else if (strcmp(sub, "load") == 0) {
        if (config_load() == ESP_OK) {
            write_json_message("ok", "config loaded", resp, resp_size);
        } else {
            write_json_message("fail", "config load failed", resp, resp_size);
        }

    } else if (strcmp(sub, "save") == 0) {
        if (config_save() == ESP_OK) {
            write_json_message("ok", "config saved", resp, resp_size);
        } else {
            write_json_message("fail", "config save failed", resp, resp_size);
        }

    } else {
        write_json_message("fail", "unknown sub command", resp, resp_size);
    }
}
