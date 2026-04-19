# Dev Log

## 2026-04-19

### `_forAI` 스캐폴드 재동기화

- `forai-scaffold` 스크립트로 `ZeroSensorUtil`, `ZeroSensorBLE` 양쪽 `_forAI` 세트를 다시 확인했다.
- `ZeroSensorBLE`는 기존 5개 문서가 모두 존재해 scaffold 단계에서는 skip 처리됐다.

### BLE 회귀 원인 분리

- 사용자 증상:
  - BLE 연결은 됨
  - `about`, `sen dht`는 성공
  - `config dump`, `config set` 시 응답 없음 또는 연결 종료
  - 장치 LED가 즉시 빨간색으로 돌아감
- 비교 결과:
  - 시리얼 CLI에서는 `config dump`가 정상
  - 따라서 `config.c`보다는 BLE transport 경로 문제로 범위가 좁혀짐

### 1차 수정

- BLE write callback이 직접 무거운 작업을 하지 않도록 명령을 큐로 넘기는 구조를 도입했다.
- `ble_cmd_task`에서 `cli_dispatch()`를 호출하도록 변경했다.
- 이 단계에서 build는 통과했지만, `config dump`는 아직 BLE에서 불안정했다.

### 최종 수정

- 응답 전송도 worker task에서 바로 처리하지 않고 `s_resp_queue`로 분리했다.
- NimBLE default event queue에서 `ble_resp_event_cb()`가 실제 notify를 보내도록 변경했다.
- `reboot`는 응답 전송 뒤 별도 태스크에서 수행하게 정리했다.
- `config dump` 응답 생성은 cJSON 재조립 대신 직접 `snprintf()` 래핑으로 단순화했다.
- 응답 버퍼를 `CLI_MAX_RESP=1152`로 확대했다.

### 테스트 보강

- `test_ble.py`를 확장해 다음을 모두 확인하도록 변경했다.
  - advertising
  - RSSI
  - `about`
  - `sen dht`
  - `config dump`
  - `config set interval <current>` 후 `config get interval`

### 최종 확인

- `python test_ble.py` 결과: `6/6 passed`
- 실기 GUI 결과:
  - `config set name gbox` 성공
  - `config set interval 2500` 성공
  - 재연결 후 값 유지 확인

### 문서 갱신

- `_forAI/README.md`: 현재 안정화 상태 반영
- `_forAI/inventory.md`: `test_ble.py` 최신 커버리지와 queue 기반 BLE 구조 반영
- `_forAI/memo.md`: transport 수정 요약과 현재 제약 정리
- `_forAI/plan.md`: BLE 회귀 복구 이후 남은 과제 중심으로 재작성
