# Reference UI & BLE GATT Specification

**Source:** Analyzed live reference site (`Ostinato VX-01`) via Chrome DevTools on 2026-12-21.  
**Goal:** Align both our **Flutter mobile app (`~/Code/nano-mobile`, Phase 5)** and our **Zephyr BLE GATT contract (`~/Code/nano-app`, Phase 4)** to the exact two interfaces, visual language, and real hardware data streams.

---

## 1. Visual Design System (Industrial Instrumentation Aesthetic)

- **Typography:** `Archivo` (UI/display) + `JetBrains Mono` (numbers, micro-labels, axes, badges, GATT payloads).
- **Palette:**
  - **Light surface (`#live`):** Pure white card (`#FFFFFF`) on warm off-white background (`#F5F3F2`), near-black ink (`#2A2624`), crisp hairline borders (`#DEDAD8`).
  - **Signal Red accent:** Primary peak bars, slider thumbs, critical dot, diagnostic `#spectrum` band background.
  - **Semantic alert states:**
    - `Nominal (ok)`: Green badge & dot
    - `Warning (warn)`: Amber badge, dot & dashed trend threshold line
    - `Critical (crit)`: Signal-red badge, blinking dot & dashed trend threshold line
- **Responsive Mobile Notes:** Clean single-column stack on phone width, `>= 44 px` segmented preset touch targets, crisp hairline tables, zero clutter.

---

## 2. The Two Companion App Interfaces

### A. Diagnostic Spectrum View (matches `#spectrum`)
- Condition/mode switcher (e.g., Live snapshot, Baseline, Comparison).
- **Continuous FFT Velocity Spectrum** (`0 – ODR/2 Hz`, line + filled translucent area chart).
- **ISO 10816 Reference Threshold Lines:** dashed `2.8 mm/s` (Zone B/C) and `7.1 mm/s` (Zone C/D).
- **Interactive Cursor:** touch/drag readout showing exact `<freq> Hz · <amp> mm/s`.
- **5-row KPI table:** `RMS velocity (mm/s)`, `Peak frequency (Hz)`, `Peak amplitude (mm/s)`, `Crest factor`, `3-band energy (Low / Mid / High)`.

### B. Live Node & Configurator View (matches `#live`)
- **Top Status Bar:** Colored status dot + `Node ID` · `Machine Name · Zone` · `BLE · BONDED · 2M PHY`.
- **Primary KPI Block:** Hero **`RMS VELOCITY` (`mm/s`)** + status pill (`Nominal` / `Warning` / `Critical`) + 2×2 grid (`PEAK Hz`, `CREST`, `1× mm/s`, `HF BAND mm/s`).
- **Live RMS Trend Chart:** Rolling **60-sample** SVG/Canvas line + area chart (`0–8 mm/s` or auto-scale) with live dynamic dashed **Warn** & **Critical** lines moving as sliders change.
- **Live 48-Bar FFT Spectrum Chart:** Vertical bars (`0 – ODR/2 Hz`, gamma-compressed height), bars above peak threshold highlighted in **signal red**, header shows `FFT pt · Hann · ±Range g`.
- **Configurator Controls:**
  - **Machine Presets** (`Pump · 1,450 rpm`, `Fan · 980 rpm`, `Motor · 2,950 rpm`) — auto-fills reference thresholds & `1×` expected frequency.
  - **Sampling Config:** `ODR` (`200`, `400 Hz`), `FFT` (`128`, `256 pt`), `Range` (`±2`, `±4`, `±8`, `±16 g`).
  - **Alert Threshold Sliders:** `Warn` (`1.0 – 6.0 mm/s`, default `2.8`) and `Critical` (`3.0 – 10.0 mm/s`, default `7.1`), enforcing `crit >= warn + 0.2`.
  - **Control Actions (from GATT table, add cleanly on mobile):** Start/Stop acquisition, Zero-calibration, Factory Reset NVS, Provisioning (Node ID / Zone / Lock), and a **Demo / Fault Simulation toggle** when disconnected.

---

## 3. Critical Architectural Alignments (Firmware ↔ Mobile)

1. **Frequency-Domain Velocity Conversion (Exact, Zero Integration Drift):**
   - Reference UI uses **velocity RMS (`mm/s`)** per ISO 10816, NOT acceleration `mg`.
   - Inside `dsp_pipeline.c`, convert each FFT bin $k \ge 1$ directly:
     $$V[k]\text{ (mm/s)} = \frac{A[k]\text{ (m/s}^2\text{)}}{2\pi f_k} \times 1000$$
   - Expose **both** `rms_vel_mms` (primary UI & alert threshold unit) and `rms_acc_mps2` (diagnostics).
2. **`mag_squared` Optimization + On-Demand Spectrum Stream:**
   - Always-on background DSP uses `arm_cmplx_mag_squared_f32` (only 6 `sqrt` calls/frame instead of 66 — fast & low power).
   - Add a **6th BLE GATT characteristic (`Spectrum Bins`, `Notify`)** computed **only when mobile subscribes**: sends all 63 frequency bins (downsampled or exact `uint16` `0.01 mm/s` = **126 bytes**, or `uint8` `0.05 mm/s` = **63 bytes**) in **one single BLE 2M PHY notification** after MTU exchange!
3. **Updated 6-Characteristic BLE GATT Service (Phase 4):**

| # | Characteristic | Properties | Packed Little-Endian Payload |
| --- | --- | --- | --- |
| 1 | **Device Provisioning** | `Read`, `Write` (Enc) | `node_id[16]`, `zone[16]`, `locked` (`uint8`) — **33 B** |
| 2 | **Sampling Config** | `Read`, `Write` (Enc) | `odr_hz` (`uint16`), `fft_size` (`uint16`), `accel_range_g` (`uint8`) — **5 B** |
| 3 | **Alert Thresholds** | `Read`, `Write` (Enc) | `vel_warn_mms` (`float`), `vel_crit_mms` (`float`), `peak_freq_min` (`uint16`), `peak_freq_max` (`uint16`) — **12 B** |
| 4 | **Telemetry Stream** | `Notify` | `timestamp_ms` (`uint32`), `rms_vel_mms` (`float`), `peak_freq_hz` (`float`), `peak_amp_mms` (`float`), `crest_factor` (`float`), `band_low_mms` (`float`), `band_mid_mms` (`float`), `band_high_mms` (`float`), `alert_flags` (`uint8`), `state` (`uint8`) — **34 B** *(fits 1 notification post-MTU; core subset also readable)* |
| 5 | **Control Command** | `Write` (Enc) | `cmd` (`uint8`): `0=stop`, `1=start`, `2=zero_cal`, `3=factory_reset`, `4=sim_fault_toggle` — **1 B** |
| 6 | **Spectrum Bins** | `Notify` | `seq` (`uint16`), `odr_hz` (`uint16`), `num_bins` (`uint8`), `scale_x100_mms` (`uint8`), `bins[63]` (`uint8` or `uint16` `0.01 mm/s`) — **69 B (`uint8`) / 132 B (`uint16`)** *(computed only when subscribed; fits 1 BLE 2M PHY notification!)* |

- **Security:** `BT_GATT_PERM_READ_ENCRYPT` / `BT_GATT_PERM_WRITE_ENCRYPT` triggers implicit SMP bonding in **`flutter_reactive_ble`** (no explicit `createBond` needed).
- **2M PHY:** Requested from Zephyr peripheral via `bt_conn_le_phy_update()` right after connect.
- **Persistence:** `settings` subsystem + NVS backend in `storage_partition` (`0xf8000`, `32 KB` already defined in `zephyr.dts`!).
