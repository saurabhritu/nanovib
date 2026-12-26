# Engineering Decisions & Progress Log

Workspace layout:
- `~/Code/nano-agent-plan/.agent/` — Roadmap (`pdr.md`), brainstorming, architecture decisions, and phase-by-phase learning notes.
- `~/Code/nano-app/` — Zephyr RTOS firmware (`arduino_nano_33_ble@rev2/nrf52840/sense`, Zephyr v4.5.0, SDK 1.0.1).
- `~/Code/nano-mobile/` — Companion mobile app (Flutter 3.35.5 / `flutter_reactive_ble` 5.4.2).
- `~/Code/nano-s3/` — ESP-IDF v6.0 BLE Mesh + Wi-Fi coexistence gateway (`esp32s3` / `esp32`).

## Key Decisions

| Date | Topic | Decision | Notes |
| --- | --- | --- | --- |
| 2026-12-21 | Firmware RTOS | **Zephyr RTOS v4.5.0** | Finalized. Out-of-tree app at `~/Code/nano-app`. |
| 2026-12-21 | Board Target | `arduino_nano_33_ble@rev2/nrf52840/sense` | Exact target required for Rev 2 (BMI270 + BMM150 + HS3003). `pdr.md` omits `@rev2` in one example command. |
| 2026-12-21 | Mobile Framework & BLE Plugin | **Flutter + `flutter_reactive_ble`** (BSD-3-Clause) | See [mobile-stack-decision.md](mobile-stack-decision.md). Avoids `flutter_blue_plus` commercial license requirement (supersedes `pdr.md` Phase 5 note). Triggers SMP implicitly via encrypted GATT ops; request 2M PHY from Zephyr side (`bt_conn_le_phy_update`). |
| 2026-12-21 | Reference UI & GATT Contract | **Adopted `Ostinato VX-01` style + 6th `Spectrum Bins` notify char + velocity `mm/s` ISO 10816 units** | See [ui-and-gatt-spec.md](ui-and-gatt-spec.md). `mag_squared` stays for always-on DSP; 63-bin spectrum computes on-demand only when mobile subscribes. |
| 2026-12-21 | Phase 1 IMU Strategy | Polled bring-up first (`CONFIG_BMI270_TRIGGER_NONE=y`), `irq-gpios` (`P0.11`) pre-wired in `app.overlay` | Separates I²C/power/config-blob verification from interrupt/trigger complexity (Phase 2). |

## Phase Progress

- [x] **Phase 1 (verified on hardware):** Board Bring-Up, Toolchain & Devicetree Overlay — verified live BMI270 output (`a=(0.81,1.45,9.58) |9.72` at 500 ms).
- [x] **Phase 2 (verified on hardware):** Timer-ISR-Triggered Acquisition & SPSC Ring Buffer — verified live at **`r=399–400 Hz`**, **`p=64/128` (exact 50%)**, **`d=0`**, **`ac=0.02–0.03` rest → `1.38` shaken**, **`f=822–824 µs`**, **`dsp=61 µs`**, **`flt=0`**.
- [x] **Phase 3 (verified on hardware):** CMSIS-DSP FFT & Feature Extraction Pipeline — `FLASH: 176,284 B / 928 KB (18.55%)`, `RAM: 39,704 B / 256 KB (15.15%)`. Verified `st=50.0Hz`, `a=0.99 m/s²`, `cf=1.41`, `±4g` warning cleared, `r=399 Hz`, `p=64/128`, `d=0`, `flt=0`, true **DWT `297 µs/frame`** (0.09% CPU @ 320 ms frame period; 34 µs over the 263 µs bare-FFT target due to 3-axis norm + full feature extraction).
- [x] **Phase 4 (verified on hardware):** BLE GATT Schema, NVS Persistence, SMP Security & 2M PHY — `FLASH: 321,916 B / 928 KB (33.88%)`, `RAM: 79,904 B / 256 KB (30.48%)`. Verified live boot: **BLE 5.4 Controller up (`NanoVib`)**, NVS settings clean, **`r=399–400 Hz`**, **`p=64/128`**, **`d=0`**, **`v=0.07–0.09 mm/s`** (`s=0` Nominal), **`f=773–795 µs`**, **`dsp=287–289 µs`** (down from `297 µs` even with velocity conversion + spinlock!). *Optional: test read/write + power-cycle persistence in nRF Connect for Mobile.*
- [x] **Phase 5 (complete + tested):** Flutter Companion App (`~/Code/nano-mobile`, Flutter 3.35.5 / `flutter_reactive_ble` 5.4.2 BSD-3-Clause) — implements both **Ostinato VX-01**-style interfaces (**Live Node + Configurator** & **Diagnostic Spectrum** with ISO 10816 lines + touch crosshair), BLE node discovery, provisioning/freq-bounds sheet, offline Demo simulation mode, and 1:1 little-endian `ByteData` codecs. `flutter analyze`: **0 issues**; `flutter test`: **6/6 passed**. *Ready to run on a physical Android/iOS device against live `NanoVib`.*
- [x] **Phase 6 (verified on hardware):** Multi-Sensor R&D Suite, Hands-Free Proximity Controls, Dual-LED State Machine & Extended BLE GATT (`0008`/`0009`) — `FLASH: 325,020 B / 928 KB (34.20%)`, `RAM: 82,464 B / 256 KB (31.46%)`. Verified live on hardware: **`BLE ready`**, **`T=18.5–18.6 °C` (HS3003)**, **`L=58 lux` (APDS9960)**, **`r=399 Hz`**, **`p=64/128`**, **`d=0`**, **`v=0.07–0.09 mm/s` (`s=0`)**, **`f=832–834 µs`** (with free BMI270 gyro burst!), **`d=288–289 µs`**. Flutter `Sensors` tab passing (`flutter analyze`: 0 issues, `flutter test`: **8/8 passed**); release APK built at `nano-mobile/build/app/outputs/flutter-apk/app-release.apk` (**`48.1 MB`**).
- [x] **Phase 7a (verified on hardware):** ESP-IDF v6.0 BLE Mesh + Wi-Fi Coexistence Gateway (`~/Code/nano-s3`) — flashed & verified on **Seeed XIAO ESP32S3** (`/dev/cu.usbmodem211301`, QFN56 rev v0.2, 8 MB flash `c8/4017`, 8 MB embedded PSRAM, MAC `98:3d:ae:ed:af:c8`). Custom 8 MB `partitions.csv` (`ota_0` 3 MB, `ota_1` 3 MB, `storage` 1.875 MB, `nvs` 24 KB), `USB_SERIAL_JTAG` primary console, binary `1,340,512 B` (**57% free**). Clean 863 ms boot: `Mesh prov register err=0`, `BLE Mesh node ready (provision via nRF Mesh app)`, `HTTP dashboard ready at http://192.168.4.1/`. Shared `mesh_protocol.h` (`CID 0xFFFF`, `Model 0x0001`, group `0xC001`, 11 B `HEALTH_STATUS`, `HEALTH_GET`, `SET_THRESH`).
- [x] **Phase 7b (verified on hardware):** Zephyr BLE Mesh + Custom GATT Coexistence (`~/Code/nano-app`) — `FLASH: 456,836 B / 928 KB (48.07%)`, `RAM: 106,770 B / 256 KB (40.73%)`. Verified clean live boot with **zero `<err>` / `<wrn>` lines** and provisioned as **`0x0004`** (ESP32-S3 provisioned as **`0x0005`**).
- [x] **Phase 8 (VERIFIED bidirectional Mesh + MQTT + auto-sub `0xC001`):** Unified GATT Fleet Bridge (`000A`/`000B`) + Wi-Fi STA + Mosquitto MQTT (`nano-s3` + `nano-app` + `nano-mobile`) + **8 B unsegmented Mesh payload (Option A)**.
  - Shrunk `nanovib_mesh_health_t` from `11 B` → **`8 B`** (`3 B opcode + 8 B payload = 11 B` exact unsegmented Access PDU; packed `state_flags` + rolling `uint8_t seq` w/ wrap-safe gap check). **Eliminated** Zephyr `No multi-segment message` / `mesh tx err -16`. `mesh_protocol.h` verified byte-for-byte identical across `nano-app` and `nano-s3`. Zero changes required in `nano-mobile`.
  - **Auto-subscribe `0xC001` workaround for nRF Mesh (New) & ESP-IDF v6.0 CID `0xFFFF` quirk:**
    - `nano-app` (`0x0006`, Zephyr v4.5.0): clean re-provision after full `storage_partition` erase on `CTRL_CMD_FACTORY_RESET` (eliminated stale PSA ITS key `0x20000000`); `ensure_group_sub()` binds `g=0xc001` automatically (`460,652 B`).
    - `nano-s3` (`0x0005`, ESP-IDF v6.0 + `espressif/mqtt 1.2.0`): `0x15e4f0` B (**54% free**), flashed at `0x20000` preserving `0x0005` NVS. Caught ESP-IDF v6.0 `core/local.c:39` treating `cid == 0xFFFF` as `BLE_MESH_CID_NVAL` (SIG model lookup → `ModelNotFound`); fixed `ensure_group_sub()` to assign `0xC001` directly into `g_vnd_models[0].groups[]` (zero-copy with `bt_mesh_init()`, matched directly in `access.c`). *For production, move off unassigned test CID `0xFFFF` to a real SIG-assigned Company ID.*
  - **Verified bidirectional cross-stack BLE Mesh + Mosquitto MQTT live (`2026-12-24`):**
    - `S3 → Nano`: `MESH tx dst=0xc001 op=0xc0ffff app=0x0000 g=0xc001 len=8 err=0` → `mesh: rx 0x0005 v=0.00 s=0 q=1..4`
    - `Nano → S3 → MQTT`: `MESH rx 0x0006 v=0.07 pk=12.5 T=25C s=0 rssi=-86 seq=97` → `nanovib/fleet/0x0006/health {"addr":"0x0006","v":0.07,"pk":12.5,"T":25,"s":0,"flags":0,"light":5,"rssi":-86,"seq":97,"rx":2,"gaps":0}`
    - **76 ms MQTT ping round-trip:** `mosquitto_pub nanovib/cmd/ping 0x0006` → `S3` (`MQTT ping target=0x0006`, `op=0xc1ffff`) → `Nano` (`HEALTH_GET 0x0005`, `q=100`) → `S3` (`MESH rx 0x0006 v=0.12 pk=15.0 T=25C s=0 rssi=-85 seq=100`).
    - Wi-Fi STA (`192.168.1.70`) ran **11.6+ hrs** overnight; BOOT button (`GPIO0`) toggles `NanoVib-GW` GATT adv cleanly.
    - **Self-loopback filter verified live on MQTT (`2026-12-24`):** `if (src == g_primary_addr) return;` in `custom_model_cb()` eliminated both duplicate `nanovib/fleet/0x0005/health` publishes and `rx` double-counting (`seq:14, rx:14, gaps:0`). *(Hard-resetting `S3` also cleared a transient `getaddrinfo() returns 202` DNS hang that left the broker's retained LWT `{"online":false}` visible until reconnect.)*
    - **Hardening & 4.5-hr soak (`2026-12-24`):**
      - `nano-app`: disabled `SFLAG_PROX_RESET` by default (`sensor_flags = 0x03U` in `config_store.c`) after accidental 5 s APDS9960 cover hold wiped `0x0006` (re-provisioned cleanly as `0x0007`); enabled **`CONFIG_BT_CTLR_TX_PWR_PLUS_8=y`** (+8 dBm, up from 0 dBm). Reflashed (`460,652 B`, 113 pages) preserving `0x0007` provisioning.
      - `nano-s3`: confirmed already built at **`+9 dBm`** (`CONFIG_BT_CTRL_DFT_TX_POWER_LEVEL_P9=y`, `EFF=11`). Ran **26.8+ hrs continuous uptime** before broker switch.
      - **Measured RSSI improvement on `0x0007`:** jumped from **`-78..-84 dBm` → `-69..-70 dBm`**. *(Still worth checking U.FL antenna seating on XIAO ESP32S3 if range is critical.)*
    - **Switched MQTT broker to `broker.hivemq.com:1883` (`2026-12-26`):** `test.mosquitto.org:1883` started dropping/hanging `CONNECT` packets (EOF `errno=128` on `S3`, no `CONNACK` on Mac). Switched both `nano-s3/main/wifi_config.h` (flashed `0x20000` preserving `0x0005` NVS) and `nano-mobile` default (`nanovib_mqtt_host_v2` prefs key so existing installs update automatically), plus added a 12 s connect timeout, `CANCEL CONNECT` button, and live MQTT status/error line in the Cloud MQTT card. Verified live on `broker.hivemq.com:1883`: `0x0005` (`seq 2→6, rx 2→6, gaps:0`) and `0x0007` (`seq 246→249, rx 3→6, gaps:0, rssi:-78..-79`). `flutter analyze`: **0 issues**, `flutter test`: **13/13 passed**, release APK rebuilt (`49.9 MB`).
  - `nano-mobile` (Flutter 3.35.5): auto-detects `NanoVib` (5 tabs) vs `NanoVib-GW` (2 tabs); retries `requestMtu(247)` after service discovery, shows negotiated MTU, and falls back to a 3 s `readFleet()` Read Blob poll whenever `000A` notifications stall (fixes `MTU=23` silent-drop on `NanoVib-GW`).
- [x] **Phase 9 (`nano-mobile` Cloud MQTT, built + tested):** Added global internet Fleet monitoring via `mqtt_client 10.14.0` (MIT) + `shared_preferences 2.5.5` + `INTERNET` permission in `AndroidManifest.xml` (no firmware changes required).
  - **Dynamic wildcard subscription:** subscribes to `<prefix>/fleet/#` (`lib/services/mqtt_service.dart`), parses `<prefix>/fleet/<addr>/health` and `<prefix>/fleet/gateway/status` dynamically with zero hardcoded node IDs (new IDs after re-provisioning appear automatically; `CLEAR STALE` removes nodes older than 30 s).
  - **Analysis & control:** rolling 60-sample RMS velocity sparklines + `MIN / AVG / MAX` per sensor node (works over both BLE & MQTT), gateway online/uptime badge, live `ageS` ticker, and remote `PING` / `SET THRESHOLDS` over `<prefix>/cmd/ping` & `<prefix>/cmd/thresh`. Editable Host, Port, Topic Prefix, TLS (`8883`), and optional Username/Password saved locally.
  - Verified: `flutter analyze`: **0 issues**, `flutter test`: **13/13 passed** (`test/mqtt_service_test.dart` added), release APK built at `nano-mobile/build/app/outputs/flutter-apk/app-release.apk` (**`49.9 MB`**). `gatt_fleet.c` logs rate-limited warning when `len + 3 > g_mtu` (`0x15e5b0` B, **54% free**, flashed preserving `0x0005` NVS).

## Workflow Preference

- After each firmware build completes, **ask the user to double-tap Reset** so the assistant can flash and automatically capture/analyze live serial logs directly from `/dev/cu.usbmodem*`.

## Phase 3 Notes (2026-12-21)

- **50 Hz synthetic sine self-test passed on hardware:** `st=50.0Hz`, `a=0.99 m/s²` (vs `1.00` injected — 1% error), `cf=1.41` (exact √2).
- **Bug #4 caught in boot log (`<wrn> app: fs=4g err -134`):** Zephyr v4.5.0's `bmi270.c` `set_accel_range()` switches on integer **G** values (`2, 4, 8, 16`), NOT `sensor_g_to_ms2()` m/s²! Fixed in `main.c` (`full_scale.val1 = 4`).
- **Measurement insight (`305 µs` was quantized):** `CONFIG_SYS_CLOCK_HW_CYCLES_PER_SEC=32768` (`RTC1` = **`30.517 µs/tick`**). Every `dsp=305us` reading was exactly `10` coarse RTC1 ticks (`305.17 µs`), and Phase 2's `61us` was `2` ticks (`61.03 µs`). Switched DSP benchmarking to Cortex-M4F **`DWT->CYCCNT`** (`64 MHz`, `15.625 ns` resolution) — measured **exact `297 µs/frame`** (`19,008` cycles, deterministic across both self-test and live frames).
- Optional micro-optimization: switching `arm_cmplx_mag_f32` → `arm_cmplx_mag_squared_f32` skips 63 `VSQRT.F32` calls and should bring total end-to-end feature extraction comfortably under `263 µs/frame`.

## Phase 2 Notes (2026-12-21)

- Wired both BMI270 interrupts in `app.overlay`: `INT1 = P0.11` (motion/FIFO), `INT2 = P0.20` (DRDY).
- **Hardware bug #3 confirmed on real Nano 33 BLE Sense Rev 2:** As predicted from reading Zephyr v4.5.0's `bmi270_trigger.c`, enabling `SENSOR_TRIG_DATA_READY` on `INT2` fired **exactly 1 sample (`r=0 p=1 d=0 ac=0.00`)** and stalled forever because `bmi270_trigger.c` sets `BMI270_INT_LATCH_PERMANENT` without reading `INT_STATUS_0/1` in the `INT2` branch.
- **Clean fix:** Switched Phase 2 acquisition to a hardware-timed **400 Hz `k_timer` ISR** (`K_USEC(2500)`) waking a dedicated **`K_PRIO_PREEMPT(1)`** acquisition thread via `k_sem_give(&acq_sem)` — zero I²C in ISR, zero upstream Zephyr patch, 100% hardware-agnostic, exact priority match to `pdr.md`! (`CONFIG_BMI270_TRIGGER_NONE=y`; `irq-gpios` stay wired in `app.overlay` for Phase 6 FIFO/motion wake.)
- **USB CDC ACM back-to-back line fix:** Two `LOG_INF` calls back-to-back in the same ms overflowed one 64 B bulk `net_buf` (truncating line 2 at `[00:00:04.096`). Alternating one `LOG_INF` every 500 ms keeps both metrics updating at 1 Hz with zero truncation.
- Enabled `CONFIG_FPU=y` (Cortex-M4F hardware FPU) and set `CONFIG_MAIN_THREAD_PRIORITY=3` (below DSP `K_PRIO_PREEMPT(2)`).
- Half-ring wakeup (`BATCH_SAMPLES = 64U` into `SPSC_RING_CAPACITY = 128U`) keeps 50% overflow slack (~160 ms @ 400 Hz).

## Build & Hardware Bench Observations (2026-12-21)

- Clean build for `arduino_nano_33_ble@rev2/nrf52840/sense` on Zephyr v4.5.0 + SDK 1.0.1.
- First flash succeeded (`86,020 B` via Arduino `bossac 1.9.1-arduino2` on `/dev/cu.usbmodem21201`), and `device_is_ready(imu_dev)` **passed** (confirming `VDD_ENV`, `P1.00` pull-up, `i2c1`, BMI270 chip ID, and 8 KB config blob upload all succeeded).
- **Bug #1 caught on hardware:** `sensor_sample_fetch_chan(imu_dev, SENSOR_CHAN_ACCEL_XYZ)` returns `-ENOTSUP` (`-134`) in Zephyr's `bmi270.c` (`if (chan != SENSOR_CHAN_ALL) return -ENOTSUP;`). Fixed by calling `sensor_sample_fetch(imu_dev)` (single 12-byte accel+gyro I²C burst read).
- **Bug #2 caught on hardware:** Zephyr v4.5.0's `log_backend_uart.c` calls `uart_poll_out()`, and `usbd_cdc_acm.c` (`cdc_acm_poll_out()`) fills only a single 64-byte USB Full-Speed bulk `net_buf` and drops bytes 65+ of a continuous log burst before `tx_fifo_work` fires. Fixed for Phase 1 by setting `CONFIG_LOG_BACKEND_SHOW_COLOR=n`, using `LOG_MODULE_REGISTER(app, ...)`, and keeping log lines ≤ 64 B.
- Notice `CONFIG_SENSOR=y` auto-linked drivers for all DTS-enabled sensors (`bmm150`, `hs300x`, `apds9960`, `lps22hb`, `nordic/temp`) in addition to `bmi270` — good candidate to trim in Phase 6 (or earlier if `bmm150` interferes with `bmi270` on `i2c1`).
- Also note `app.overlay` pre-wires `irq-gpios = <&gpio0 11 GPIO_ACTIVE_HIGH>;` (`BMI270_INT1`) cleanly under Zephyr v4.5.0.

## Open Questions

1. Target vibration frequency range / ODR for your real hardware use case (e.g., motor bearing, fan, structural vibration) — this determines final `accel_range_g`, `odr_hz`, and `fft_size` defaults.
2. Confirm whether flashing is done with the physical Arduino Nano 33 BLE Sense Rev 2 attached right now so we can verify real sensor output together.
