# _forAI Guide

## 한 줄 요약

이 디렉터리는 `ZeroSensorBLE` 펌웨어의 현재 구현 상태와 최근 BLE 회귀/복구 작업을 빠르게 이어받기 위한 작업 문맥이다.

## 읽는 순서

1. `README.md`
2. `inventory.md`
3. `memo.md`
4. `dev_log.md`
5. `plan.md`

## 문서 역할

- `inventory.md`: 실제 파일 구조, 빌드/플래시/테스트 명령, 모듈 역할 기록
- `memo.md`: 핀맵, BLE 채널, transport 규칙, 장기 참고 메모 기록
- `dev_log.md`: 디버깅 과정과 수정 이력 기록
- `plan.md`: 남은 기능과 리스크만 유지

## 현재 스냅샷

- 저장소 경로: `D:\work\zerofactory\ZeroSensorBLE`
- 플랫폼: ESP32-C3 / ESP-IDF v5.4
- 현재 구현:
  - USB Serial/JTAG CLI
  - NVS JSON 설정 저장
  - BLE 커스텀 GATT 명령 채널 (`FFF0/FFF1/FFF2`)
  - WS2812 상태 LED
  - DHT22 주기 측정
  - `test_cli.py`, `test_ble.py` 자동 검증
- 최근 상태:
  - 2026-04-19 기준 `config dump`, `config set`의 BLE 회귀 수정 완료
  - `test_ble.py` 6/6 PASS 확인

## 유지 규칙

- 구조/명령/스크립트 변경은 `inventory.md`에 먼저 반영한다.
- 핀맵, BLE transport 규칙, 테스트 관찰값은 `memo.md`에 유지한다.
- 회귀 원인과 수정 배경은 `dev_log.md`에만 적는다.
