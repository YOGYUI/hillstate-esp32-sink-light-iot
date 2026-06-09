# hillstate-esp32-sink-light-iot
힐스테이트 광교산 - 주방 싱크대 LED 조명 IoT 연동 (esp32) <br>
Reference URL: [힐스테이트 광교산::주방 싱크대 LED 조명 IoT 연동](https://yogyui.tistory.com/entry/%ED%9E%90%EC%8A%A4%ED%85%8C%EC%9D%B4%ED%8A%B8-%EA%B4%91%EA%B5%90%EC%82%B0%EC%A3%BC%EB%B0%A9-%EC%8B%B1%ED%81%AC%EB%8C%80-%EC%A1%B0%EB%AA%85-IoT-%EC%97%B0%EB%8F%99) <br>

```shell
$ mkdir ~/tools
$ cd ~/tools
$ git clone --recursive https://github.com/espressif/esp-idf.git esp-idf
$ cd ~/tools/esp-idf
$ git fetch --all --tags
$ git checkout v5.1.1
```

```shell
$ source ~/tools/esp-idf/export.sh
```

```shell
$ mkdir ~/dev
$ cd ~/dev
$ git clone https://github.com/YOGYUI/hillstate-esp32-sink-light-iot.git
$ cd hillstate-esp32-sink-light-iot
$ idf.py set-target esp32
$ idf.py build
```