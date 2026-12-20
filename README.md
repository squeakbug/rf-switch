# 8-channel 12V relay switch controller

## Build & flash

```bash
cd rf-switch && mkdir 3rdparty && cd 3rdparty
git clone --recursive https://github.com/espressif/ESP8266_RTOS_SDK --branch release/v3.4
cd ESP8266_RTOS_SDK
./install.sh
export IDF_PATH="$PWD"
. ./export.sh
cd ../..

cd src
export PORT="/dev/ttyUSB0"
idf.py menuconfig
idf.py build
idf.py -p $PORT flash
idf.py -p $PORT -b 115200 monitor
```

## Operation

You can control switch by sending commands by 115200 8N1 UART0 (that is also CH340 USB output):

- `1`..`8` - toggle D1..D8
- `0` - turn all relays off
- `?` - print status

By default the device starts as a WiFi access point:

- SSID: `rf-switch-ap`
- Password: `rfswitch1234`
- URL: `http://192.168.4.1/`

You can configure STA/AP mode and credentials via `idf.py menuconfig` -> `RF Switch Configuration`.

Service provide Web API:

- `GET /api/status` -> `{"ok":true,"pins":[0,1,0,0,0,0,0,0]}`
- `GET /api/pin?d=<1-8>&v=<0|1>` - set pin
- `GET /api/toggle?d=<1-8>` - toggle pin
- `POST /api/alloff` - all off

## Fails in v1 PCB

- The controller is stationary, so the power supply was not optimized.
- LEDs are useless for this placement
- No triggers to store state of switch, while MCU is in sleep
- No ESD protection in power supply and external control circuits
- Too many space across transistors
- Too many vias
- Too tight ways

## Links

- [Custom antenna for ESP12F](https://www.instructables.com/Enhanced-NRF24L01)
- [Relay board](https://aliexpress.ru/item/1005009787403754.html)
