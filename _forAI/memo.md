# Memo

## 제품 기준선

- MCU: ESP32-C3
- Framework: ESP-IDF v5.4
- 앱 이름 / BLE 이름: `ZeroSensorBLE`
- 버전 기준: 루트 `VERSION`

## 핀맵

- GPIO0: `BATCHK`
- GPIO1: `A1`
- GPIO3: `SENSOR1` / DHT22
- GPIO4: `SENSOR2`
- GPIO5: `SENSOR3`
- GPIO6: `D1`
- GPIO7: `D2`
- GPIO8: WS2812 RGB LED
- GPIO10: `D3`

## CLI / 공용 명령

- `about`
- `reboot`
- `config dump|get|set|clear|load|save`
- `sen dht`
- `sen a1`
- `act <D1|D2|D3> <on|off>`

USB CLI와 BLE GATT는 최종적으로 같은 `cli_dispatch()` 경로를 탄다.

## BLE 채널

- Service: `0xFFF0`
- Write characteristic: `0xFFF1`
- Notify characteristic: `0xFFF2`

## 2026-04-19 BLE transport 수정 요약

- 기존 문제:
  - `config dump`, `config set`를 BLE로 보낼 때 연결이 끊김
  - 시리얼 CLI에서는 정상
- 수정 방향:
  - BLE write callback에서 무거운 일을 바로 하지 않음
  - 명령은 `s_cmd_queue`로 전달
  - 응답은 `s_resp_queue`에 넣고 NimBLE default event queue에서 notify
- 추가 보강:
  - `ble_gatts_notify_custom()` 사용
  - `CLI_MAX_RESP` 확대
  - `config dump` 응답 생성 단순화

## 현재 알고 있는 사실

- `config.c` 자체는 정상
- 회귀 원인은 BLE transport 쪽이었음
- 최신 펌웨어에서 아래가 모두 성공:
  - `config dump`
  - `config set name`
  - `config set interval` — 런타임 적용은 재부팅 시점 (부팅 시 dht22 샘플 주기에 반영)
  - 재연결 후 설정 유지

## 빌드 함정

- 루트 `VERSION` 파일은 `CMAKE_CONFIGURE_DEPENDS` 에 등록되어 있다. 이게 빠지면 VERSION 만 수정한 뒤 `idf.py build` 를 해도 ninja 가 cmake 를 재호출하지 않아 `APP_VERSION` 매크로가 stale 한 채로 박혀 `about` 응답이 옛 버전을 그대로 보여준다.

## 남은 제약

- 긴 응답에 대한 일반화된 분할/재조합 규칙은 아직 없음
- 현재는 `config dump` 정도까지는 안정화됐지만, 더 큰 payload는 별도 설계가 필요
- 통합 테스트는 실기 의존적이다
