# Dev Log

## 2026-04-20

### 첫 read timeout — 가설 반증 후 first-failure retry 도입

- 증상: 부팅 후 첫 read 가 매번 `phase=resp_low` / `bit_wait_low` timeout 으로 실패.
- 처음 가설(틀림): `config_get_copy()` 호출이 `dht22_configure_gpio()` 보다 앞에 있어서 GPIO 풀업 시점이 늦춰진 것이라 추정 → `GPIO → config → task` 순서로 변경했지만 6회 재부팅 모두 동일 timeout 재현.
- 검증: `git stash` 로 모든 변경(led signal, config interval, GPIO 순서 변경, CMake VERSION fix 등 10개 파일) 을 되돌리고 원본(App version 1.0.1) 펌웨어로 빌드/플래시. 동일한 시점에 동일한 timeout 발생. 코드 변경과 무관한 **선재 hw 타이밍 증상**.
- 1차 우회 시도 (효과 없음): 첫 안정화 `vTaskDelay(2000)` → `3000`. 여전히 첫 read 실패. 안정화 시간 문제가 아니라 **첫 시도는 무조건 1회 fail 하는 패턴**임을 확인.
- 최종 우회: `dht22_task` 안에서 `s_has_data == false` 동안 backoff 를 `s_sample_interval_ms` 대신 `DHT22_INITIAL_RETRY_MS = 500ms` 로 사용. 첫 read fail 후 0.5s 만에 재시도 → 보통 성공. 첫 데이터 확보 후엔 정상 interval 로 자연 복귀. 코드 변화는 dht22.c task 내 한 줄.
  ```
  uint32_t delay_ms = s_has_data ? s_sample_interval_ms : DHT22_INITIAL_RETRY_MS;
  ```
- 검증: interval=2500ms 환경에서 monitor 20s 동안 timeout 로그 1회 (부팅 직후) 만 발생, 이후 silence (= 후속 read 모두 성공). interval=5000ms 였을 때 5초마다 fail 이 반복되던 패턴이 사라짐.
- 호출 순서 (`GPIO → config → task`) 자체는 의미가 있어서 그대로 유지: side-effect 가 적은 hw setup 을 먼저 하는 편이 일반 원칙.

### 회귀 수정 완료: serial CLI `config set interval 5000` 시 `cli_task` stack overflow

- 원인 확정: `config.c` 로직 자체가 아니라 **serial transport task 의 스택 부족**.
- 구조 비교:
  - USB Serial/JTAG 는 `cli_task` 가 직접 `line[256]`, `resp[1152]`, `cli_tokens_t` 같은 자동 변수를 들고 `cli_dispatch()` / `config_set()` / cJSON / NVS write 경로까지 호출했다.
  - 이 태스크 스택은 `xTaskCreate(cli_task, "cli_task", 4096, …)` 로 4096 bytes 였다.
  - 반면 BLE 는 같은 `cli_dispatch()` 를 `ble_cmd_task` 에서 실행하지만 해당 worker stack 이 `6144` 여서 동일 명령이 통과했다.
- 따라서 이번 현상은 "BLE 는 정상인데 serial CLI 에서만 `config set interval 5000` 후 reboot" 라는 사용자 관찰과 정확히 일치했다. 공통 파서/설정 코드 문제가 아니라 **호출 task 별 stack headroom 차이**였다.
- `config set interval 5000` 이 특히 잘 드러난 이유는 `config_set()` 의 cJSON parse/update/store + 응답 생성 경로가 문자열 set 보다 stack 사용량을 더 밀어 올려 4096 경계를 넘겼기 때문으로 판단.
- 수정: `main.c` 에서 `cli_task` stack 을 `4096 -> 8192` 로 상향. BLE 경로보다도 여유를 확보해 serial path 의 USB 호출 프레임까지 포함해 안전 margin 을 줌.
- 검증:
  - 새 펌웨어 빌드/플래시 후 `python test_cli.py --port COM57` → `14/14 PASS`
  - 문제 재현 항목이던 Test 6/7 (`config set/get interval 5000`) 모두 PASS
  - 실행 중 stack overflow / reboot 재발 없음
  - 회귀 확인용 `python test_ble.py` 도 `6/6 PASS`
- 결론: 별도 `cli.c` / `config.c` 리팩터링 없이 task stack sizing 문제로 정리 가능. 추후 메모리 압박이 커지면 자동 버퍼 heap 이동도 검토할 수 있지만, 현재 실기 검증 범위에서는 8192 로 충분히 안정화됨.

### config interval 로딩을 main.c → dht22 모듈 내부로 이동

- `dht22_init()` 시그니처를 인자 없는 형태로 복귀.
- dht22.c 안에서 `config_get_copy("interval", …)` → `atoi` → 2000 미만이면 clamp.
- main.c 는 `dht22_init();` 한 줄로 단순화.
- 이유: 앞으로 다른 센서가 추가될 때마다 main.c 에 보일러플레이트가 반복되는 걸 피하고, "dht22 측정 주기 = config 의 `interval` 키" 라는 정책을 모듈 내부에 캡슐화.
- `config.h` 의 `CONFIG_INTERVAL_DEFAULT_MS` 매크로는 사용처가 없어져 제거. dht22 의 `DHT22_SAMPLE_INTERVAL_MS` 가 default.
- 향후 센서가 늘면 `interval` 키 이름이 일반적이라 충돌 가능성 있음 — 그 시점에 `dht_interval` 같이 prefix 정리.

## 2026-04-19

### dht22 측정 성공 시 녹색 짧은 깜박임

- `led.h` 에 `led_signal_sample()` 추가, `led.c` 의 `s_sample_pending` atomic flag 로 처리.
- `led_task` 는 매 loop 시작에서 flag 확인 → 녹색 100ms 후 continue, 다음 사이클에 IDLE/CONNECTED 패턴으로 자연 복귀.
- `dht22_task` 는 측정 성공 분기에서 `led_signal_sample()` 한 줄만 호출, blocking 없음.
- 설계 의도: `s_strip` 는 여전히 `led_task` 단일 소유, dht22 는 atomic flag 만 set 해서 race / mutex 불필요.

### `interval` 값을 dht22 샘플 주기에 반영

- 그 동안 `config set interval` 은 NVS 에는 저장됐지만 실제 dht22 샘플 주기에는 반영되지 않았다.
- 변경 사항:
  - `config.h` 에 `CONFIG_INTERVAL_DEFAULT_MS=2500` 추가
  - `dht22_init(uint32_t interval_ms)` 로 시그니처 변경, 0/2000 미만 입력은 보정
  - `dht22_task` 가 `s_sample_interval_ms` 로 `vTaskDelay`
  - `app_main()` 에서 기존 `config_get_copy("interval", …)` 로 값을 읽어 `dht22_init` 에 전달
- 적용 시점: 부팅 시점 (런타임 변경은 reboot 필요)
- config 모듈에는 새 API 를 추가하지 않고 기존 `config_get_copy()` 만 사용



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
