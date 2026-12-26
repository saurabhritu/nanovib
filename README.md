# NanoVib — Industrial Vibration Monitoring System

![NanoVib project preview: Zephyr nRF52840 edge node, Flutter companion app, and BLE Mesh fleet](docs/media/social-preview.jpg)

An end-to-end industrial vibration monitoring system built around a battery-capable
nRF52840 edge node, a BLE Mesh / Wi-Fi gateway, and a Flutter companion app.

## Preview

### Flutter companion app

<table>
  <tr>
    <td align="center" width="33%"><a href="docs/media/app-live-critical.jpg"><img src="docs/media/app-live-critical.jpg" width="230" alt="Live monitoring screen showing critical RMS velocity, trend and spectrum"></a><br><sub><b>Live monitoring</b></sub></td>
    <td align="center" width="33%"><a href="docs/media/app-spectrum.jpg"><img src="docs/media/app-spectrum.jpg" width="230" alt="Diagnostic FFT velocity spectrum screen"></a><br><sub><b>Diagnostic spectrum</b></sub></td>
    <td align="center" width="33%"><a href="docs/media/app-sensors.jpg"><img src="docs/media/app-sensors.jpg" width="230" alt="Onboard sensors screen showing temperature, humidity, pressure, light and proximity"></a><br><sub><b>Onboard sensors</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="33%"><a href="docs/media/app-fleet-mesh-warning.jpg"><img src="docs/media/app-fleet-mesh-warning.jpg" width="230" alt="BLE Mesh fleet screen showing a warning state on the connected node"></a><br><sub><b>BLE Mesh fleet — warning</b></sub></td>
    <td align="center" width="33%"><a href="docs/media/app-fleet-mesh-nominal.jpg"><img src="docs/media/app-fleet-mesh-nominal.jpg" width="230" alt="BLE Mesh fleet screen showing nominal nodes"></a><br><sub><b>BLE Mesh fleet — nominal</b></sub></td>
    <td align="center" width="33%"><a href="docs/media/app-fleet-mqtt.jpg"><img src="docs/media/app-fleet-mqtt.jpg" width="230" alt="MQTT cloud fleet screen showing gateway and remote node health"></a><br><sub><b>MQTT cloud fleet</b></sub></td>
  </tr>
</table>

### Hardware

<table>
  <tr>
    <td align="center" width="65%"><a href="docs/media/hardware-node-nano-33-ble-sense.jpg"><img src="docs/media/hardware-node-nano-33-ble-sense.jpg" width="400" alt="Arduino Nano 33 BLE Sense Rev2 edge node on a breadboard"></a><br><sub><b>Arduino Nano 33 BLE Sense Rev2</b> — Zephyr edge node</sub></td>
    <td align="center" width="35%"><a href="docs/media/hardware-gateway-esp32-s3.jpg"><img src="docs/media/hardware-gateway-esp32-s3.jpg" width="200" alt="Seeed XIAO ESP32-S3 gateway with external BLE antenna"></a><br><sub><b>Seeed XIAO ESP32-S3</b> — ESP-IDF BLE Mesh / Wi-Fi gateway</sub></td>
  </tr>
</table>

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
