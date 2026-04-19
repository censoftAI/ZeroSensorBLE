# ZeroSensorBLE

ESP32-C3 Tenstar 보드 기반 BLE 센서 노드 펌웨어 (ESP-IDF v5.4)

## 기능

- USB Serial/JTAG 기반 CLI
- NimBLE BLE 광고/연결 상태 추적 + GATT 명령 채널
- WS2812 상태 LED 제어
- DHT22 주기 측정과 `sen dht` 조회
- `sen a1`, `act D1/D2/D3 on/off` 지원
- `config dump`, `config set`의 BLE 경로 안정화 완료

## 목차

1. [기능](#기능)
2. [요구사항](#요구사항)
3. [빌드 & 플래시](#빌드--플래시)
4. [자동 테스트](#자동-테스트)
5. [VS Code + ESP-IDF 확장](#vs-code--esp-idf-확장)
6. [버전 관리](#버전-관리)
7. [시리얼 CLI](#시리얼-cli)
8. [BLE GATT 명령 채널](#ble-gatt-명령-채널)
9. [프로젝트 구조](#프로젝트-구조)
10. [핀맵](#핀맵)
11. [DHT22 메모](#dht22-메모)
12. [최근 BLE 안정화 메모](#최근-ble-안정화-메모)

## 요구사항

- ESP-IDF v5.4 (`%USERPROFILE%\esp\v5.4\esp-idf` 에 설치)
- PowerShell 5.1 이상
- USB 드라이버 (CH340 또는 보드에 맞는 드라이버)

## 빌드 & 플래시

> **주의**: ESP-IDF CLI(`idf.py`)는 **PowerShell** 또는 **ESP-IDF CMD** 에서만 동작한다.
> Git Bash/MSYS2 환경에서는 MSys 감지 오류가 발생하므로 사용하지 않는다.

### 빌드 스크립트 사용 (권장)

PowerShell에서 실행:

```powershell
# 빌드
.\build.ps1

# 플래시 (포트 자동 감지)
.\build.ps1 flash

# 특정 포트 지정
.\build.ps1 flash -Port COM235

# 플래시 + 시리얼 모니터 한번에
.\build.ps1 fm -Port COM235

# 시리얼 모니터만
.\build.ps1 monitor -Port COM235

# 설정 메뉴
.\build.ps1 menuconfig

# 클린 빌드
.\build.ps1 clean
.\build.ps1 build
```

### 수동 빌드

```powershell
# 1. ESP-IDF 환경 활성화
$env:IDF_PATH = "$env:USERPROFILE\esp\v5.4\esp-idf"
. "$env:IDF_PATH\export.ps1"

# 2. 타겟 설정 (최초 1회)
idf.py set-target esp32c3

# 3. 빌드
idf.py build

# 4. 플래시 & 모니터
idf.py -p COM235 flash monitor
```

## 자동 테스트

CLI 자동 테스트:

```powershell
python test_cli.py
```

특정 포트를 직접 지정하려면:

```powershell
python test_cli.py --port COM235
```

BLE 광고와 GATT 명령 검증:

```powershell
python test_ble.py
```

`test_ble.py`는 현재 아래 항목을 검증한다.

- advertising 발견
- RSSI 기준
- `about`
- `sen dht`
- `config dump`
- `config set interval <current>` 후 재조회

## VS Code + ESP-IDF 확장

멀티 프로젝트 workspace를 쓰는 경우에도 ESP-IDF 확장은 **현재 선택된 workspace folder**를
프로젝트 루트로 사용한다. 따라서 `D:\work\zerofactory.code-workspace`에서 작업하더라도,
빌드 전에 현재 ESP-IDF 대상 폴더를 반드시 `ZeroSensorBLE`로 지정해야 한다.

`D:\work\zerofactory` 상위 폴더를 단독으로 열고 바로 빌드하면,
상위 폴더에는 `CMakeLists.txt`가 없기 때문에 CMake 오류가 날 수 있다.

권장 순서:

```text
1. VS Code에서 File > Open Workspace from File...
2. D:\work\zerofactory.code-workspace 선택
3. Command Palette → "ESP-IDF: Pick a Workspace Folder"
4. ZeroSensorBLE 선택
5. Command Palette → "ESP-IDF: Select Current ESP-IDF Version"
6. C:\Users\gbox3d\esp\v5.4\esp-idf 선택
7. Build / Flash / Monitor 실행
```

프로젝트 폴더 안의 `.vscode/settings.json`에도 ESP-IDF 경로와 기본 빌드 폴더를 맞춰 두었으므로,
`ZeroSensorBLE` 폴더만 직접 열어도 동작한다.

전체 파이프라인도 포트를 생략하면 자동 감지로 동작한다.

```powershell
.\run_all.ps1
```

## 버전 관리

버전 형식은 SemVer 코어(`MAJOR.MINOR.PATCH`)를 사용한다.
단일 기준 파일은 루트의 `VERSION`이며, 펌웨어 `about` 응답의 `version`도 이 값을 따른다.

```powershell
# 현재 버전 조회
.\version.ps1

# patch/minor/major 증가
.\version.ps1 bump patch
.\version.ps1 bump minor
.\version.ps1 bump major

# 직접 지정
.\version.ps1 set 2.0.0
```

버전을 올린 뒤에는 다시 빌드/플래시를 실행한다.

## 시리얼 CLI

ESP32-C3의 **USB Serial/JTAG** 포트를 통해 통신한다 (UART0 아님).
115200bps로 시리얼 연결 후 아래 명령어를 사용한다.

| 명령어 | 설명 |
|--------|------|
| `about` | 앱 이름, 버전, chip ID 출력 |
| `reboot` | ESP 재시작 |
| `config dump` | 저장된 설정 JSON 출력 |
| `config set <key> <value>` | 설정값 저장 |
| `config get <key>` | 설정값 조회 |
| `config clear` | 설정 초기화 |
| `config load` | NVS에서 설정 다시 불러오기 |
| `config save` | 현재 설정을 NVS에 저장 |
| `sen dht` | 최신 DHT22 온도/습도 측정값 조회 |
| `sen a1` | A1(GPIO1) ADC raw 값 조회 |
| `act <D1|D2|D3> <on|off>` | 디지털 출력 제어 |

## BLE GATT 명령 채널

BLE 연결 후에도 USB CLI와 같은 명령 문자열을 사용할 수 있다.

- Service UUID: `0xFFF0`
- Write Characteristic: `0xFFF1` (명령 입력)
- Notify Characteristic: `0xFFF2` (응답 수신)

## 프로젝트 구조

```
ZeroSensorBLE/
├── CMakeLists.txt
├── VERSION                # SemVer 단일 기준
├── .vscode/settings.json  # VS Code ESP-IDF 로컬 설정
├── sdkconfig.defaults
├── build.ps1              # PowerShell 빌드 스크립트
├── version.ps1            # 버전 조회/증가 스크립트
├── run_all.ps1            # 빌드 + 플래시 + 테스트 파이프라인
├── main/
│   ├── CMakeLists.txt
│   ├── idf_component.yml  # led_strip 의존성
│   ├── main.c             # app_main — 시스템 초기화
│   ├── cli.h / cli.c      # USB Serial/JTAG CLI
│   ├── config.h / config.c # NVS 설정 관리
│   ├── ble.h / ble.c      # NimBLE 광고 및 연결 상태
│   ├── led.h / led.c      # WS2812 상태 LED
│   └── dht22.h / dht22.c  # DHT22 주기 측정
├── test_cli.py            # CLI 자동 테스트 스크립트
├── test_ble.py            # BLE 광고 검증 스크립트
└── docs/
    └── SCH_Schematic1_2026-04-11.pdf
```

## 핀맵

| GPIO | 신호 | 용도 |
|------|------|------|
| 0 | BATCHK | 배터리 전압 체크 (ADC) |
| 1 | A1 | 아날로그 입력 |
| 3 | SENSOR1 | DHT22 온습도 센서 데이터 입력 |
| 4 | SENSOR2 | CDS 조도 센서 (ADC) |
| 5 | SENSOR3 | DS18B20 온도 센서 (1-Wire) |
| 6 | D1 | 디지털 출력 |
| 7 | D2 | 디지털 출력 |
| 8 | RGB LED | 온보드 WS2812 상태 LED |
| 10 | D3 | 디지털 출력 |
| 20 | SENSOR2 | 회로도에 동일 net 라벨로 한 번 더 표기된 보조 핀 |

참고: 회로도 기준 `SENSOR1`은 GPIO3이며, 현재 펌웨어의 DHT22 기본 입력도 [dht22.h](/d:/work/zerofactory/ZeroSensorBLE/main/dht22.h:9)의 `GPIO3`이다. 초기 연속 timeout 시 런타임에서 GPIO4, GPIO2를 순차 탐색한다.

## DHT22 메모

- 실기 정상 로그:
  - `I (2433) dht22: temp=23.3°C  humi=33.7%`
  - `I (4933) dht22: temp=23.3°C  humi=33.7%`
- 과거 timeout의 핵심 원인:
  - `main/dht22.c`에서 start pulse 2ms를 `vTaskDelay(pdMS_TO_TICKS(2))`로 처리했고,
  - 현재 설정 `CONFIG_FREERTOS_HZ=100`에서는 이 값이 0 tick이 되어 센서 시작 신호가 사실상 생략됐다.
- 현재는 `esp_rom_delay_us()` 기반으로 start pulse를 직접 유지하도록 수정되어 GPIO3에서 정상 동작한다.

## 최근 BLE 안정화 메모

- 2026-04-19 기준 `config dump`, `config set`의 BLE 회귀를 수정했다.
- 핵심 수정 내용:
  - BLE write callback에서 무거운 작업을 직접 처리하지 않음
  - 명령은 큐로 넘기고, 응답은 별도 큐와 NimBLE default event queue를 통해 notify
  - `config dump` 응답 생성 단순화
  - 응답 버퍼 확대
- 최신 `test_ble.py` 기준으로 `config dump`와 `config set interval`까지 포함해 `6/6 PASS`를 확인했다.

