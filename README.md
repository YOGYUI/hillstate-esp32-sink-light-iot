# Hillstate-ESP32-Sink-Light-IoT
힐스테이트 광교산 - 주방 싱크대 LED 조명 IoT 연동 (esp32) <br>
Reference URL: [힐스테이트 광교산::주방 싱크대 LED 조명 IoT 연동](https://yogyui.tistory.com/entry/%ED%9E%90%EC%8A%A4%ED%85%8C%EC%9D%B4%ED%8A%B8-%EA%B4%91%EA%B5%90%EC%82%B0%EC%A3%BC%EB%B0%A9-%EC%8B%B1%ED%81%AC%EB%8C%80-%EC%A1%B0%EB%AA%85-IoT-%EC%97%B0%EB%8F%99) <br>


## Build & Flash

1. Prepare SDK (ESP-IDF)
    ```shell
    $ mkdir ~/tools
    $ cd ~/tools
    $ git clone --recursive https://github.com/espressif/esp-idf.git esp-idf
    $ cd ~/tools/esp-idf
    $ git fetch --all --tags
    $ git checkout v5.1.1
    ```
2. Activate development environment
    ```shell
    $ source ~/tools/esp-idf/export.sh
    ```
3. Build project
    ```shell
    $ mkdir ~/dev
    $ cd ~/dev
    $ git clone https://github.com/YOGYUI/hillstate-esp32-sink-light-iot.git
    $ cd hillstate-esp32-sink-light-iot
    $ idf.py set-target esp32
    $ idf.py build
    ```
4. Flash
    ```shell
    $ idf.py flash -p /dev/ttyUSB*
    ```

## 웹 서버 인터페이스

ESP32에 내장 웹 서버가 탑재되어 있어 별도의 앱 없이 브라우저만으로 조명 상태 확인, WiFi·MQTT·GPIO 설정 변경이 가능합니다.

### 접속 방법

| 상황 | 접속 주소 |
|---|---|
| WiFi(STA)에 연결된 경우 | ESP32에 할당된 IP (예: `192.168.1.x`) |
| WiFi 미설정 또는 연결 실패 시 | Soft AP에 직접 연결 → `192.168.4.1` |

### 화면 구성

<img src="docs/images/webui-sta-top.png" width="360" alt="웹 UI 메인 화면">

| 카드 | 기능 |
|---|---|
| 조명 제어 | 현재 상태(켜짐/꺼짐) 표시, 원격 토글 |
| 디바이스 정보 | IP 주소, MAC 주소, 펌웨어 버전 |
| WiFi 설정 | AP 스캔, SSID 선택, 자격증명 변경 |
| 장치 설정 | GPIO 핀 번호, MQTT 브로커·토픽 |

---

## WiFi 설정

### Soft AP 모드 (초기 설정 / 연결 실패 시 자동 전환)

WiFi 자격증명이 저장되지 않았거나 연결에 실패하면 ESP32가 자동으로 Soft AP를 열어 웹 서버에 접속할 수 있도록 합니다.

| 항목 | 값 |
|---|---|
| SSID | `Yogyui-SinkLight-XXYY` (MAC 마지막 2바이트) |
| 비밀번호 | `12345678` (WPA2) |
| 접속 IP | `192.168.4.1` |

> `defines.h`의 `DEFAULT_SOFT_AP_PASSWORD`를 변경하거나 8자 미만으로 설정하면 오픈 네트워크로 동작합니다.

AP 모드로 동작 중일 때 화면 상단에 안내 배너가 표시됩니다:

<img src="docs/images/webui-ap-banner.png" width="360" alt="AP 모드 배너">

### AP 스캔 및 WiFi 연결 변경

**AP 검색** 버튼을 눌러 주변 네트워크를 스캔하고, 목록에서 항목을 선택하면 SSID가 자동으로 입력됩니다. 보안 네트워크의 경우 비밀번호 입력란이 나타나고, 오픈 네트워크는 비밀번호 없이 연결합니다.

<img src="docs/images/webui-wifi-scan.png" width="360" alt="WiFi AP 스캔 화면">

**연결 후 재시작** 버튼을 누르면 자격증명이 저장되고 디바이스가 재시작되어 해당 네트워크로 연결을 시도합니다.

---

## 장치 설정 (GPIO · MQTT)

**장치 설정** 카드에서 GPIO 핀 번호와 MQTT 클라이언트 설정을 웹에서 직접 변경할 수 있습니다. 저장하면 NVS(비휘발성 저장소)에 기록되고 디바이스가 재시작됩니다.

<img src="docs/images/webui-device-config.png" width="360" alt="장치 설정 화면">

### GPIO 핀

| 항목 | 기본값 | 설명 |
|---|---|---|
| State 핀 | `22` | 조명 상태 읽기 (입력) |
| Control 핀 | `23` | 조명 제어 신호 출력 |

### MQTT 브로커

| 항목 | 기본값 | 설명 |
|---|---|---|
| 브로커 URI | `mqtt://127.0.0.1` | MQTT 브로커 주소 |
| 포트 | `1883` | MQTT 포트 |
| 사용자명 / 비밀번호 | - | 브로커 인증 정보 |
| 클라이언트 ID | `esp32-sink-light-iot` | 브로커에 등록되는 식별자 |

### MQTT 토픽

| 방향 | 기본 토픽 | 설명 |
|---|---|---|
| Publish | `home/hillstate/sinklight/state` | 조명 상태 전송 |
| Subscribe | `home/hillstate/sinklight/command` | 제어 명령 수신 |

---

## 로컬 개발 (모의 서버)

ESP32 없이 노트북에서 웹 UI를 테스트할 수 있습니다.

```shell
# STA 모드 (WiFi 연결 상태 시뮬레이션)
node scripts/dev-server.js

# AP 모드 시뮬레이션 (WiFi 미연결 배너 등 확인)
MOCK_AP_MODE=1 node scripts/dev-server.js
```

접속: http://localhost:3000
