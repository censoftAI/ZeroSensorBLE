#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include "esp_err.h"

#define CONFIG_NVS_NAMESPACE  "zf_config"
#define CONFIG_NVS_KEY        "json"
#define CONFIG_MAX_SIZE       1024

// NVS 기반 설정 관리
void config_init(void);
esp_err_t config_load(void);
esp_err_t config_save(void);
esp_err_t config_clear(void);

// 현재 설정 JSON 문자열을 caller 버퍼에 복사
esp_err_t config_dump_copy(char *out, size_t out_size);

// 개별 키 set/get
esp_err_t config_set(const char *key, const char *value);
esp_err_t config_get_copy(const char *key, char *out, size_t out_size);

// CLI 서브커맨드 디스패처 — tokens[0]=="config"
void config_cmd(char **tokens, int count, char *resp, size_t resp_size);

#endif // CONFIG_H
