# Phase 7: ESP-IDF BLE Mesh + Wi-Fi Coexistence Gateway (`nano-s3`)

**Direction Pivot (2026-12-23):** Exploring **single-radio 2.4 GHz Wi-Fi + BLE Mesh coexistence** using **ESP-IDF v6.0** on **ESP32-S3** (`~/Code/nano-s3`), while staying interoperable with **Zephyr on Nano 33 BLE Sense Rev 2** and **ESP32** via one shared Vendor Model protocol.

## Shared Wire Protocol (`mesh_protocol.h`)

Identical across Zephyr (`nano-app`) and ESP-IDF (`nano-s3` / ESP32):
- **Company ID (CID):** `0xFFFF` (Bluetooth SIG unassigned test ID for R&D)
- **Vendor Model ID:** `0x0001` (NanoVib Fleet Model)
- **Group Address:** `0xC001` (assign all nodes to publish & subscribe here in **nRF Mesh**)
- **3-byte Vendor OpCodes:**
  - `0xC0` — `HEALTH_STATUS` (**11 bytes, unsegmented!**): `version`, `rms_vel_x100`, `peak_freq_x10`, `temp_c`, `state`, `alert_flags`, `light_pct`, `seq`
  - `0xC1` — `HEALTH_GET` (`0 bytes`): requests immediate status publish
  - `0xC2` — `SET_THRESH` (`4 bytes`): `warn_x100` (`uint16`), `crit_x100` (`uint16`)

## Built-In Coexistence Experiments (`nano-s3`)

- **Verified Hardware (2026-12-23):** Seeed XIAO ESP32S3 (`/dev/cu.usbmodem211301`), `ESP32-S3 (QFN56) rev v0.2`, 8 MB flash (`c8/4017`, quad, 3.3V), 8 MB embedded PSRAM (`AP_3v3`), MAC `98:3d:ae:ed:af:c8`.
- **8 MB Partition Table (`partitions.csv`):** `nvs` 24 KB, `otadata` 8 KB, `phy_init` 4 KB, `ota_0` **3 MB**, `ota_1` **3 MB**, `storage` 1.875 MB (`1,340,512 B` app = **57% free**). Primary console switched to `CONFIG_ESP_CONSOLE_USB_SERIAL_JTAG=y`.
- **Verified cold boot (863 ms, zero errors):** `Mesh prov register err=0` → `BLE Mesh node ready (provision via nRF Mesh app)` → `HTTP dashboard ready at http://192.168.4.1/`.

- **BLE Mesh + Bluedroid (`PB-ADV`, `PB-GATT`, `GATT Proxy`, NVS settings)**
- **Wi-Fi SoftAP (`NanoVib-GW` / `nanovib123`)** or optional **STA mode** (`menuconfig`)
- **Software Coexistence (`CONFIG_ESP_COEX_SW_COEXIST_ENABLE=y`)** with **live switching** via HTTP:
  - `POST /api/coex?mode=balance|bt|wifi` → calls `esp_coex_preference_set()` without reflashing!
- **Live Industrial Dashboard (`http://192.168.4.1/`):**
  - `GET /api/fleet` — JSON list of all Mesh nodes, RMS velocity, peak freq, temp, state, RSSI, packet count, and coexistence stats
  - `POST /api/ping` — broadcasts `HEALTH_GET` (`0xC1`) to `0xC001`
  - `POST /api/thresh?warn=2.8&crit=7.1` — broadcasts `SET_THRESH` (`0xC2`) to `0xC001`

## What to Measure in Coexistence Lab Tests
1. **Default `balance` vs `bt` vs `wifi`:** Compare Mesh packet drops (`seq` gaps in `/api/fleet`) while running continuous HTTP polling or `curl` load over Wi-Fi.
2. **Relay ON vs OFF:** Toggle `CONFIG_BLE_MESH_RELAY` via `menuconfig` to see how relaying affects Wi-Fi HTTP latency on a single 2.4 GHz radio.
3. **Provisioning note:** Provision `nano-s3` (and later `nano-app` + plain `ESP32`) using the free **nRF Mesh** phone app with the same NetKey/AppKey and Group `0xC001`.

### Real-World Coexistence Finding #1 (2026-12-23)
- **Symptom:** Phone failed joining `NanoVib-GW` (`nanovib123`) with `reason = 15` (`4WAY_HANDSHAKE_TIMEOUT`, exact 4.017 s) while `nano-s3` was running `ESP_COEX_PREFER_BALANCE` + default `HT40` (`40U`, ch 1).
- **Root Cause:** Primarily **single-radio time-slicing** (BLE Mesh keeps a ~100% RX scan duty cycle, starving EAPOL handshake frames) compounded by **HT40 bandwidth** overlapping BLE adv ch 37 (2402 MHz) and ch 38 (2426 MHz).
- **Fix applied in `nano-s3/main/main.c`:** `channel = 6`, `WIFI_BW20` (2427–2447 MHz, avoiding ch 37/38/39), `esp_wifi_set_ps(WIFI_PS_NONE)`, PMF-capable, boot default `ESP_COEX_PREFER_WIFI` (switchable live at `/api/coex`), Wi-Fi STA/IP event logs (`IP_EVENT_ASSIGNED_IP_TO_CLIENT`), and NVS restore of `g_provisioned` / `g_primary_addr` / `g_app_idx` across reboots.
- **A/B Test Result (Verified 2026-12-23):** Added `ssid_len`, `pmf_cfg.capable = false`, `esp_wifi_set_max_tx_power(52)` (13 dBm), and a 30 s Wi-Fi-only startup window before starting BLE Mesh. Phone joined cleanly (`16:28:43.923 AID=1`, DHCP **`192.168.4.2`** at `16:28:44.252`, **329 ms**!) and **stayed connected** after BLE Mesh started at `16:28:50.093` (restoring `addr=0x0005` from NVS). Confirmed `app_idx=0xffff` pending AppKey 1 binding in nRF Mesh.

## Phase 7b: Zephyr BLE Mesh + Custom GATT (`nano-app`, Verified 2026-12-23)

- **Build size:** `FLASH: 456,836 B / 928 KB (48.07%)`, `RAM: 106,770 B / 256 KB (40.73%)`.
- **Two boot errors found & fixed:**
  1. **`CONFIG_BT_EXT_ADV_MAX_ADV_SET` defaulted to `1`** (even though `CONFIG_BT_CTLR_ADV_SET=3`), starving concurrent Mesh + custom `NanoVib` advertising. Fixed by setting `CONFIG_BT_EXT_ADV_MAX_ADV_SET=3` and `CONFIG_BT_MESH_ADV_EXT_GATT_SEPARATE=y` (slot 0: PB-ADV/local/relay, slot 1: PB-GATT/Proxy, slot 2: `NanoVib` GATT adv).
  2. **Init order race:** `ble_service_init()` and `mesh_service_init()` started advertising / PB-GATT provisioning *before* `config_store_load()` ran `settings_load()` (before `bt_hci_core` restored the identity address). Split into `mesh_service_start()` and `ble_service_start_adv()`, ordering `main.c` as:
     `ble_service_init()` → `mesh_service_init()` → `config_store_load()` → `mesh_service_start()` → `ble_service_start_adv()`.
  - Also guarded `g_conn` in `ble_service.c` so a second concurrent link (e.g., nRF Mesh connecting while `nano-mobile` is open, `CONFIG_BT_MAX_CONN=2`) cannot leak a `bt_conn` ref.
- **Verified live boot log (zero `<err>` / `<wrn>`):**
  - `BLE init ok` → `bt_hci_core: Identity` loaded → `Device UUID: 4e560747-eacb-5ba1-a9d8-000000000000` (`NV…` prefix) → `mesh: Mesh awaiting prov` → `ble: BLE adv ok`
  - Steady-state: `r=399–400 Hz`, `p=64/128`, `d=0`, `v=0.09–0.11 mm/s`, `f=842–845 µs`, `d=288–290 µs`, `T=23.7–24.0 °C`, `L=25–27 lux`.
