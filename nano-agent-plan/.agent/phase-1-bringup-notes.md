# Phase 1: Board Bring-Up, Toolchain & Devicetree Overlay

**Goal:** Get deterministic, hardware-agnostic accelerometer readings from the onboard **BMI270** IMU on the **Arduino Nano 33 BLE Sense Rev 2** over USB CDC ACM serial logs.

## Important Hardware & Board Findings (from `build/zephyr/zephyr.dts`)

Reading the actual Zephyr v4.5.0 generated devicetree for `arduino_nano_33_ble@rev2/nrf52840/sense` caught three details that differ from generic docs or Rev 1 tutorials:

1. **Exact board target name includes `@rev2`:**
   - Use `arduino_nano_33_ble@rev2/nrf52840/sense` (as in `nano-app/README.md`).
   - Without `@rev2`, Zephyr targets **Rev 1** (LSM9DS1 IMU instead of BMI270).
2. **The board overlay already defines `i2c1`, `bmi270`, `accel0`, `vdd_env`, and `pull-up-gpios`:**
   - `aliases { accel0 = &bmi270; };`
   - `&i2c1` (`nordic,nrf-twim` @ `0x40004000`) runs at **400 kHz** (`clock-frequency = <0x61a80>`).
   - `vdd_env` (`P0.22`) is a `regulator-fixed` node with `regulator-boot-on` and `startup-delay-us = <5000>` — this powers the onboard sensors.
   - `zephyr,user { pull-up-gpios = <&gpio1 0 0>; };` (`P1.00`) enables the external I²C pull-up resistors; Zephyr's board init drives `P1.00` high automatically at boot.
   - `bmi270@68` is declared on `&i2c1` at I²C address `0x68` with `compatible = "bosch,bmi270"`.
3. **Hardware interrupt pin (`BMI270_INT1`):**
   - On the Rev 2 schematic (and confirmed in `ArduinoCore-mbed`), `BMI270_INT1` is wired internally to nRF52840 pin **`P0.11`** (`&gpio0 11 GPIO_ACTIVE_HIGH`).
   - It is **not** wired in the upstream Zephyr board overlay, so we add `irq-gpios = <&gpio0 11 GPIO_ACTIVE_HIGH>;` to `&bmi270` in `app.overlay` now—ready for Phase 2 interrupt/trigger-driven acquisition.
   - Note: `P0.11` is not exposed on the external Nano header pins and is not conflicted with any other enabled peripheral in `zephyr.dts`.

## What Happens Under the Hood at Boot

1. **Power & I²C bus setup:** `vdd_env` (`P0.22`) powers the BMI270 rail and waits 5 ms; board init asserts `P1.00` high to enable I²C1 pull-ups.
2. **BMI270 firmware blob upload:** Unlike simpler IMUs, the Bosch BMI270 requires the MCU to upload an ~8 KB configuration file over I²C into the sensor's internal SRAM on every power-up before it starts measuring. Zephyr's `bosch,bmi270` driver does this automatically during kernel init.
3. **`device_is_ready(imu_dev)`:** Only returns `true` if I²C communication succeeded, the chip ID matched (`0x24`), and the BMI270 config upload completed cleanly.
4. **Hardware-agnostic C code:** `src/main.c` never hardcodes `0x68`, `i2c1`, or `P0.11`. It asks Devicetree for `DEVICE_DT_GET(DT_ALIAS(accel0))` and uses Zephyr's unified Sensor API (`sensor_attr_set`, `sensor_sample_fetch`, `sensor_channel_get`, `sensor_value_to_double`).

## Phase 1 Configuration Changes (`nano-app`)

### `app.overlay`
- Preserves existing USB CDC ACM console/shell routing (`&zephyr_udc0` → `cdc_acm_uart0`).
- Extends `&bmi270` with `status = "okay";` and `irq-gpios = <&gpio0 11 GPIO_ACTIVE_HIGH>;` (readies `INT1` for Phase 2).

### `prj.conf`
- `CONFIG_I2C=y` — enables nRF52840 TWIM driver for `i2c1`.
- `CONFIG_SENSOR=y` and `CONFIG_BMI270=y` — enables Zephyr Sensor subsystem and Bosch BMI270 driver.
- `CONFIG_BMI270_TRIGGER_NONE=y` — keeps Phase 1 strictly deterministic and polled; Phase 2 switches to trigger/interrupt mode.
- `CONFIG_CBPRINTF_FP_SUPPORT=y` — allows `LOG_INF` to print floating-point m/s² values.
- `CONFIG_MAIN_STACK_SIZE=2048` — gives safe headroom over the 1024-byte default for I²C sensor calls and float formatting.

### `src/main.c`
- Keeps `led0` (red RGB LED) toggling as a visual heartbeat.
- Resolves `DT_ALIAS(accel0)` and checks `device_is_ready()`.
- Configures accelerometer defaults for bring-up:
  - Full-scale range: **±4 g** (plenty of headroom for bench vibration + gravity; we'll revisit range vs noise floor later).
  - Sampling frequency (ODR): **100 Hz** (Phase 2 raises this to 400 Hz+).
  - Oversampling: **1** (normal mode; higher oversampling lowers noise at the cost of bandwidth/power).
- Reads `SENSOR_CHAN_ACCEL_XYZ` every 500 ms and logs `ax`, `ay`, `az`, and total vector norm squared (`a²`) in `(m/s²)²` — or exact `|a|` in `m/s²` so sitting flat on a desk should read **~9.81 m/s²**.

## Verification Checklist

1. Build succeeds cleanly:
   ```sh
   zephyr_env
   west build -d ~/Code/nano-app/build ~/Code/nano-app
   ```
2. Double-tap Reset (orange pulsing LED) and flash with Arduino's `bossac`:
   ```sh
   west flash -d ~/Code/nano-app/build --bossac="$HOME/Library/Arduino15/packages/arduino/tools/bossac/1.9.1-arduino2/bossac"
   ```
3. Attach serial console (`screen /dev/cu.usbmodem* 115200`) and confirm:
   - `BMI270 IMU ready (accel0)`
   - Periodic X/Y/Z readings in m/s²
   - Stationary board reads `|a| ≈ 9.81 m/s²` (mostly on Z when lying flat)
   - Gently tilting/tapping shifts the axis readings immediately.
   - Red LED toggles with each sample batch.

## Notes for Phase 2 Transition
- In Phase 2, we will switch from `CONFIG_BMI270_TRIGGER_NONE=y` to interrupt-driven acquisition using `P0.11` (`INT1`), build the static lock-free SPSC ring buffer (`128U` depth), and introduce the inverted Zephyr priority hierarchy (0 = watchdog/safety, 1 = acquisition, 2 = DSP/FFT, 3+ = BLE/logging).
- Watch out for a known Nano 33 BLE Sense Rev 2 caveat: if we later enable `bmm150` on the same `i2c1` bus and `vdd_env` rail, check init ordering so `bmm150` doesn't disturb `bmi270` interrupts.
