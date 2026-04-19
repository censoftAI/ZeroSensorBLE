#ifndef LED_H
#define LED_H

typedef enum {
    LED_STATE_IDLE,       // 빨간색 0.5초 간격 0.1초 깜박임 (대기)
    LED_STATE_CONNECTED,  // 파란색 점등 (BLE 연결됨)
} led_state_t;

void led_init(void);
void led_set_state(led_state_t state);

#endif // LED_H
