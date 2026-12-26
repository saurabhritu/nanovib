# NanoVib — Industrial Vibration Monitoring System

An end-to-end industrial vibration monitoring system built around a battery-capable
nRF52840 edge node, a BLE Mesh / Wi-Fi gateway, and a Flutter companion app.

## Repository layout

| Directory | Description |
| --- | --- |
| [`nano-app/`](nano-app/) | Zephyr firmware for the Arduino Nano 33 BLE Sense Rev2 (nRF52840): 400 Hz BMI270 acquisition, CMSIS-DSP FFT and ISO 10816 velocity features, BLE GATT, and BLE Mesh vendor model. |
| [`nano-mobile/`](nano-mobile/) | Flutter companion app for live vibration monitoring, node configuration, diagnostic spectrum, BLE fleet view, and MQTT cloud monitoring. |
| [`nano-s3/`](nano-s3/) | ESP-IDF gateway for the Seeed XIAO ESP32-S3: BLE Mesh node, Wi-Fi station, MQTT bridge, GATT fleet bridge, and local HTTP dashboard. |
| [`nano-agent-plan/`](nano-agent-plan/) | Engineering roadmap, architecture decisions, and phase-by-phase bring-up notes. |
| [`nano-ctrl/`](nano-ctrl/) | Planned control-plane application (see TODO below). |

## TODO

- [ ] **User account management** — authentication, profiles, and access control.
- [ ] **Fleet dashboard management web app** — this repo will include the web application for managing user accounts and the fleet dashboard (inside `nano-ctrl/`).

## Getting started

### Edge node (`nano-app`)

```sh
cd nano-app
zephyr_env
west build -p auto -b 'arduino_nano_33_ble@rev2/nrf52840/sense' -d build .
```

See [`nano-app/README.md`](nano-app/README.md) for flashing and serial-log details.

### Gateway (`nano-s3`)

The real Wi-Fi credentials are intentionally excluded from Git. Create the local
configuration header from the template before building:

```sh
cp nano-s3/main/wifi_config.example.h nano-s3/main/wifi_config.h
# edit nano-s3/main/wifi_config.h with your Wi-Fi SSID and password
cd nano-s3
idf.py set-target esp32s3
idf.py build
```

### Mobile app (`nano-mobile`)

```sh
cd nano-mobile
flutter pub get
flutter run
```

## Secret handling

- `nano-s3/main/wifi_config.h` is git-ignored and must never be committed.
- Build directories, dependency caches, local SDK paths, and signing keys are git-ignored.
- Use `wifi_config.example.h` as the tracked template for gateway configuration.
