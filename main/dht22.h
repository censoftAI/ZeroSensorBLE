#ifndef DHT22_H
#define DHT22_H

#include "esp_err.h"

// 현재 실배선 기준 DHT22 데이터 핀.
// 보드 리비전/배선에 따라 필요하면 컴파일 플래그로 override 가능.
#ifndef DHT22_GPIO
#define DHT22_GPIO  3
#endif

typedef struct {
    float temperature;  // °C
    float humidity;     // %RH
} dht22_data_t;

// 초기화 및 주기 측정 태스크 시작.
// 측정 주기는 config 의 `interval` 키에서 로드 (기본 2500ms, 2000 미만은 2000으로 clamp).
void dht22_init(void);

// 최신 측정값 조회. 아직 데이터 없으면 ESP_ERR_NOT_FOUND 반환
esp_err_t dht22_get_last(dht22_data_t *out);

// 현재 DHT22 입력으로 사용 중인 GPIO 조회
int dht22_get_gpio(void);

#endif // DHT22_H
