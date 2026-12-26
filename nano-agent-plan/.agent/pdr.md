Here is the complete engineering roadmap for your **Zephyr RTOS Vibration Monitoring System** on the **Arduino Nano 33 BLE Sense Rev 2 (nRF52840)**, paired with a **Flutter mobile app** over **BLE GATT** for provisioning and parameter configuration.

---

### Phase 1: Board Bring-Up, Toolchain & Devicetree Overlay

Target board: `arduino_nano_33_ble@rev2/nrf52840` (256 KiB RAM, 1 MiB Flash, ARM Cortex-M4F, no D-cache).

1. **Verify flashing flow:** Build with `west build -b arduino_nano_33_ble/nrf52840/sense` and flash using Arduino's `bossac` variant after double-tapping the RESET button (pulsing orange LED indicates bootloader mode).
* *Verification:* Serial console at `115200` baud outputs the Zephyr boot banner and I2C probe logs.


2. **Create `app.overlay` for the onboard IMU & pull-ups:** Keep your C sensor application code hardware-agnostic by defining the sensor alias and I2C pull-up configuration (`P1.00` high) in Devicetree.
* *Note:* Rev 2 replaces the Rev 1 LSM9DS1 IMU with the **BMI270** (accelerometer/gyroscope) and **BMM150** (magnetometer). Enable the BMI270 driver in `prj.conf` (`CONFIG_SENSOR=y`, `CONFIG_BMI270=y`) and route its interrupt pin (`DRDY` / motion threshold) to a GPIO trigger node.
* *Verification:* `device_is_ready(imu_dev)` returns `true` and periodic X/Y/Z acceleration reads print valid m/s² values.



---

### Phase 2: Interrupt-Driven Acquisition & SPSC Ring Buffer

Building directly on your single-core Cortex-M4F benchmark (static `128U` SPSC design, `k_spinlock`, compiler fences, `uint8_t` wrap fixes, and `263 µs/frame` processing budget):

1. **Configure hardware-timed or DRDY-triggered sampling:** Use a `k_timer` or GPIO interrupt callback (`ISR` context) to push raw 3-axis samples into a **double buffer / static lock-free SPSC ring buffer**. Avoid doing I2C blocking reads directly inside the ISR—either submit to a dedicated high-priority `k_work` item or use Zephyr's `sensor_trigger_set()` handler running on the system/sensor workqueue.
2. **Thread priority hierarchy:** Using Zephyr's inverted priority numbering:
* **Priority `0` (Cooperative):** Safety/watchdog cutoff & critical fault handler.
* **Priority `1` (Preemptive):** Sensor acquisition / DMA drain into the double buffer.
* **Priority `2` (Preemptive):** DSP / FFT processing thread (woken via `k_sem` when a frame completes).
* **Priority `3+` (Preemptive):** BLE GATT notification & `CONFIG_LOG` / shell diagnostics.
* *Verification:* Triggering a simulated burst (e.g., 400 Hz ODR) keeps buffer utilization below overflow thresholds without dropping frames or starving the safety thread.



---

### Phase 3: CMSIS-DSP FFT & Feature Extraction Pipeline

1. **Enable CMSIS-DSP in `prj.conf`:** Turn on `CONFIG_FPU=y`, `CONFIG_CMSIS_DSP=y`, and `CONFIG_CMSIS_DSP_TRANSFORM=y` to leverage the Cortex-M4F hardware floating-point unit.
2. **Frame processing pipeline:**
* Apply a **Hann window** to each double-buffered time-domain frame (e.g., 128 or 256 samples).
* Run `arm_rfft_fast_f32()` followed by `arm_cmplx_mag_f32()` to compute the single-sided magnitude spectrum.
* Extract compact summary features: **RMS velocity/acceleration**, **Peak Frequency (Hz)**, **Peak Amplitude**, **Crest Factor**, and **3-band energy bins** (low/mid/high) so BLE notifications stay small and deterministic.
* *Verification:* Compare computed dominant FFT bin frequency against a known test input (e.g., a 50 Hz sine wave injected in software or a vibrating motor) and verify processing time stays under your `263 µs/frame` budget.



---

### Phase 4: BLE GATT Schema, Security & Provisioning (Zephyr Peripheral)

Define a custom 128-bit **Vibration Monitoring Service** in Zephyr (`BT_GATT_SERVICE_DEFINE`) paired with Zephyr's `settings` subsystem (NVS backend on flash) so provisioned parameters survive reboots:

| Characteristic | Properties | Payload / Purpose |
| --- | --- | --- |
| **Device Provisioning** | `Write` (Encrypted) | Node ID, deployment zone tag, and initial commissioning lock flag. |
| **Sampling Config** | `Read`, `Write` (Encrypted) | `odr_hz` (`uint16_t`), `fft_size` (`uint16_t`), `accel_range_g` (`uint8_t`). |
| **Alert Thresholds** | `Read`, `Write` (Encrypted) | `rms_warn_mg` (`float`), `rms_crit_mg` (`float`), `peak_freq_min/max` (`uint16_t`). |
| **Telemetry Stream** | `Notify` | Compact packed struct: `timestamp`, `rms_total`, `peak_freq_hz`, `peak_amp`, `alert_flags` (fits comfortably inside a single 20-byte default ATT payload or larger post-MTU exchange). |
| **Control Command** | `Write` (Encrypted) | Start/stop acquisition, trigger manual zero-calibration, or factory reset NVS config. |

* **Security & MTU:** Enable `CONFIG_BT_SMP=y` (bonding + MITM passkey or Just Works with explicit provisioning lock) and request MTU exchange (`bt_gatt_exchange_mtu`) plus 2M PHY (`CONFIG_BT_CTLR_PHY_2M=y`) if you later stream raw FFT bins.
* **OTA Readiness:** Include **MCUboot + MCUmgr (`CONFIG_BOOTLOADER_MCUBOOT=y`, `CONFIG_MCUMGR_TRANSPORT_BT=y`)** so the Flutter app or nRF Connect can push signed firmware updates over BLE.
* *Verification:* Connect via **nRF Connect for Mobile**, write a new `odr_hz` and `rms_warn_mg`, power-cycle the Arduino Nano 33 BLE Sense Rev 2, and confirm the board boots with the updated parameters read back from NVS flash.

---

### Phase 5: Flutter Companion Mobile App

1. **BLE layer:** Use `flutter_blue_plus` for scanning (filtering by your custom 128-bit Service UUID), connecting, requesting MTU, and subscribing to the **Telemetry Stream** characteristic.
2. **State & Provisioning Flow:**
* **Discovery Screen:** Displays unprovisioned vs. provisioned nodes with RSSI.
* **Provisioning & Config Screen:** Form inputs mapped directly to the **Sampling Config** and **Alert Thresholds** characteristics, with binary `ByteData` serialization (`Endian.little`) matching your Zephyr C `__packed` structs.
* **Live Dashboard:** Real-time sparkline/chart of RMS vibration, peak frequency readout, and visual warning/critical badges driven by `alert_flags`.
* *Verification:* Updating a threshold in the Flutter app immediately updates the board's alert trigger behavior, and shaking/tapping the sensor flips the app's live alert indicator in under 1 second.



---

### Phase 6: Power Profiling, Field Hardening & Diagnostics

1. **Low-power tuning:** Put the nRF52840 into sleep between sampling bursts using `k_msleep()` / tickless idle, lower BLE advertising intervals when idle, and gate non-essential onboard sensors (APDS9960, LPS22HB, HTS221) in Devicetree (`status = "disabled"`).
2. **Diagnostics:** Keep `CONFIG_LOG=y` and `CONFIG_SHELL=y` active during bench testing, then strip or gate verbose UART logging in release builds to save RAM/flash and current draw.