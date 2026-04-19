# Plan

## Current goal

- 복구된 BLE transport를 유지하면서 추가 센서/데이터 규격 작업을 진행한다.
- USB CLI와 BLE가 같은 명령 결과를 안정적으로 반환하는 상태를 유지한다.

## Near-term work

1. 센서 확장
   - CDS / DS18B20 / 배터리 입력 구현
2. 응답 규격 정리
   - 센서 payload JSON 스키마 정의
   - 필요 시 긴 응답 분할 규칙 설계
3. 테스트 확장
   - `test_ble.py`에 `config set name`, `sen a1`, `act` 추가 검토
   - `test_cli.py`와 BLE 테스트 간 커버리지 균형 맞추기

## Structure decisions

- 명령 파서는 `cli_dispatch()` 하나로 유지
- BLE transport는 callback 직접 처리 대신 queue + event queue 경유 유지
- 설정 저장은 계속 NVS JSON 단일 blob 방식 유지

## Risks

- 더 큰 JSON payload가 추가되면 현재 방식만으로는 다시 MTU/응답 크기 문제가 생길 수 있다.
- 실기 의존 BLE 테스트는 환경에 따라 재현성이 흔들릴 수 있다.
- 센서 추가 시 GPIO 충돌과 샘플링 타이밍 문제가 다시 생길 수 있다.
