#ifndef LED_H
#define LED_H

typedef enum {
    LED_STATE_IDLE,       // 빨간색 0.5초 간격 0.1초 깜박임 (대기)
    LED_STATE_CONNECTED,  // 파란색 점등 (BLE 연결됨)
} led_state_t;

void led_init(void);
void led_set_state(led_state_t state);

// 센서 측정 성공 등 짧은 이벤트 알림. led_task 가 다음 사이클에
// 약 100ms 동안 녹색을 깜박이고 원래 상태 패턴으로 복귀한다.
// 호출 측은 blocking 되지 않는다.
void led_signal_sample(void);

#endif // LED_H
