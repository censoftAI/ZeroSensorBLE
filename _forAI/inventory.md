# Inventory

## Repository

- Name: `ZeroSensorBLE`
- Path: `D:\work\zerofactory\ZeroSensorBLE`
- Summary: ESP32-C3 기반 BLE 센서 노드 펌웨어. USB CLI와 BLE GATT가 동일한 명령 처리 경로를 공유한다.

## Top-level structure

```text
ZeroSensorBLE/
├── CMakeLists.txt
├── VERSION
├── dependencies.lock
├── build.ps1
├── version.ps1
├── run_all.ps1
├── readme.md
├── test_cli.py
├── test_ble.py
├── docs/
│   └── SCH_Schematic1_2026-04-11.pdf
├── main/
│   ├── CMakeLists.txt
│   ├── idf_component.yml
│   ├── main.c
│   ├── cli.h / cli.c
│   ├── config.h / config.c
│   ├── ble.h / ble.c
│   ├── led.h / led.c
│   └── dht22.h / dht22.c
└── _forAI/
    ├── README.md
    ├── inventory.md
    ├── memo.md
    ├── dev_log.md
    └── plan.md
```

## Entrypoints and key modules

- `main/main.c:app_main()`
  - `config_init()`
  - `led_init()`
  - `ble_init()`
  - `dht22_init()`
  - `cli_task` 생성
- `main/cli.c`
  - 공용 명령 디스패처
  - `about`, `reboot`, `config`, `sen dht`, `sen a1`, `act`
- `main/config.c`
  - NVS namespace `zf_config`
  - JSON 문자열 전체 저장
  - `config dump/get/set/clear/load/save`
- `main/ble.c`
  - NimBLE peripheral 초기화
  - GATT service `FFF0`, write `FFF1`, notify `FFF2`
  - BLE write는 명령 큐로 넘김
  - 응답은 별도 응답 큐와 NimBLE default event queue를 통해 notify 전송
- `main/led.c`
  - 미연결: 빨간색 점멸
  - 연결: 파란색 점등
  - `led_signal_sample()` — 외부 task 가 호출하면 다음 사이클에 녹색 100ms 깜박임 후 원래 패턴 복귀 (atomic flag, non-blocking)
- `main/dht22.c`
  - GPIO3 기본
  - 주기 측정 후 최신값 캐시
  - `dht22_init()` — 부팅 시 config 의 `interval` 키에서 측정 주기 로드 (기본 2500ms, 2000 미만은 clamp)

## Current test coverage

- `test_cli.py`
  - `about`
  - `config clear/set/get/dump`
  - `sen dht`
  - `sen a1`
  - `act D1 on/off`
- `test_ble.py`
  - advertising 발견
  - RSSI 기준
  - `about`
  - `sen dht`
  - `config dump`
  - `config set interval <current>` 후 재조회

## Build and validation commands

- 빌드: `powershell -ExecutionPolicy Bypass -File .\\build.ps1 build`
- 플래시: `powershell -ExecutionPolicy Bypass -File .\\build.ps1 flash`
- 포트 지정 플래시: `powershell -ExecutionPolicy Bypass -File .\\build.ps1 flash -Port COMx`
- CLI 테스트: `python .\\test_cli.py`
- BLE 테스트: `python .\\test_ble.py`

## Notes

- 2026-04-19 기준 BLE transport 회귀 수정 완료
- `config dump` 응답은 더 이상 cJSON 재조립 대신 직접 JSON 래핑으로 생성
- 응답 버퍼는 `CLI_MAX_RESP=1152`
- 여전히 일반화된 BLE fragmentation 규칙은 없다
