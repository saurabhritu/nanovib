# Phase 6: Multi-Sensor R&D Suite, Hands-Free Gestures, LED State Machine & Configurable Telemetry

**Goal:** Turn all onboard Nano 33 BLE Sense Rev 2 sensors (except the mic) into a **BLE-configurable R&D platform**—balancing latency, power, and critical-condition awareness without disturbing our 400 Hz vibration pipeline.

## Hardware Reality Check: Onboard Button vs Touchless Reset

Checking `build/zephyr/zephyr.dts` confirmed the Arduino Nano 33 BLE Sense Rev 2 has **no onboard user GPIO button**—its single tactile switch is hardwired to `nRESET` (`gpio-as-nreset`).
- **Default zero-hardware solution:** Use the onboard **`APDS9960` proximity sensor**:
  - **Quick wave / hover (`150 ms – 1.5 s`):** Toggle **BLE TX / Advertising ON ↔ OFF** hands-free while running.
  - **Long hold (`>= 5.0 s`):** **Factory-reset NVS configuration** (acts as a touchless long-press reset, confirmed by rapid cyan/yellow triple-flash!).
- **Optional physical button:** Can be wired between header pin **`D2`** and **`GND`** anytime if desired.

## Dedicated Dual-LED State Machine (`src/status_leds.c`)

Onboard LEDs verified in `zephyr.dts`: `led0` (Red), `led1` (Green), `led2` (Blue), `led3` (Yellow built-in).

| Scenario | RGB LED (`led0/1/2`) | Yellow LED (`led3`) |
| --- | --- | --- |
| **Nominal (`state=0`)** | Green slow heartbeat (100 ms / 2 s) | — |
| **Warning (`state=1`)** | Amber double-blink every 1 s | — |
| **Critical (`state=2`)** | Red fast strobe (100 ms / 100 ms) | — |
| **Hardware Fault (`flt != 0`)** | Red/Blue alternating flash | — |
| **Reset / Zero-Cal Confirm** | Cyan rapid triple-flash | Rapid triple-flash |
| **BLE Advertising (TX active)** | — | Slow blink (150 ms / 850 ms) |
| **BLE Connected** | — | Solid ON |
| **BLE TX Stopped (gesture)** | — | OFF |
| **Dark/Night (`auto_dim` enabled)** | Skips nominal idle blink to reduce glare/draw (alerts still flash!) | Dimmed / reduced pulse |

## Configurable Onboard Sensor Hub (`K_PRIO_PREEMPT(4)`)

Runs strictly **below** Safety (`COOP 0`), Acquisition (`PREEMPT 1`), DSP (`PREEMPT 2`), and Main/BLE (`PREEMPT 3`) so slow I²C auxiliary reads never drop a 400 Hz vibration sample!

| Bit | Sensor | Metric / Purpose |
| --- | --- | --- |
| `BIT(0)` | **BMI270 Gyro** *(free in existing 12 B burst!)* | RMS angular velocity (`°/s`) — torsional/rocking/loose-bolt detection |
| `BIT(1)` | **HS3003** (`0x44`) | Temp (`°C`) + Humidity (`%RH`) — overheating & condensation risk |
| `BIT(2)` | **nRF52840 Die Temp** | Internal MCU/enclosure temperature (`°C`) |
| `BIT(3)` | **LPS22HB** (`0x5c`) | Barometric pressure (`hPa`) — HVAC/fan filter clog & ambient context |
| `BIT(4)` | **BMM150** (`0x10`) | Magnetic field norm (`µT`) — motor stray-flux / EMF baseline |
| `BIT(5)` | **APDS9960 Light** (`0x39`) | Ambient light (`lux`) — day/night detection & auto-dim |
| `BIT(6)` | **APDS9960 Proximity** (`0x39`) | Hands-free wave = BLE TX toggle, 5 s hold = factory reset |

## Extended BLE GATT Characteristics (`0008` & `0009`)

- **`0008` — Sensor Config (`Read`, `Write Enc`, 8 B packed):** `sensor_mask` (`uint8`, default `0x7F`), `flags` (`uint8`, default `0x07`), `aux_poll_ms` (`uint16`, default `1000`), `prox_threshold` (`uint8`, default `120`), `light_night_lux` (`uint16`, default `25`), `temp_warn_c` (`uint8`, default `60`).
- **`0009` — Aux Telemetry (`Read`, `Notify`, 28 B packed):** `gyro_rms_dps`, `temp_c`, `humidity_pct`, `die_temp_c`, `pressure_hpa`, `mag_total_ut` (6 floats), `light_lux` (`uint16`), `prox_raw` (`uint8`), `aux_flags` (`uint8`).
- NVS key bumped to **`nanovib/cfg2`** so Phase 4 flash entries never fail size validation.
