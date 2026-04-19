#ifndef BLE_H
#define BLE_H

#include <stdbool.h>

// BLE 초기화 및 광고 시작
void ble_init(void);

// 현재 BLE 연결 여부 조회
bool ble_is_connected(void);

#endif // BLE_H
