# Phase 2: Interrupt-Driven Acquisition & SPSC Ring Buffer

**Goal:** Move from Phase 1's 2 Hz polled loop to a deterministic **400 Hz interrupt-driven pipeline** feeding a **static lock-free `128U` SPSC ring buffer**, ping-pong double buffer, and Zephyr's multi-thread priority hierarchy.

## Hardware & Driver Discoveries (Zephyr v4.5.0)

Inspecting `drivers/sensor/bosch/bmi270/bmi270_trigger.c` and the Arduino Nano 33 BLE Sense Rev 2 (`ABX00069`) pinout caught three crucial details:

1. **Both BMI270 interrupt lines are wired on Rev 2:**
   - `BMI270_INT1` → **`P0.11`** (`<&gpio0 11 GPIO_ACTIVE_HIGH>`) — used by Zephyr for motion / default FIFO interrupts.
   - `BMI270_INT2` → **`P0.20`** (`<&gpio0 20 GPIO_ACTIVE_HIGH>`) — **required** by Zephyr's `bmi270_trigger.c` for `SENSOR_TRIG_DATA_READY` (`if (!cfg->int2.port) return -ENOTSUP;`).
2. **Zephyr's BMI270 driver thread runs cooperatively:**
   - Under `CONFIG_BMI270_TRIGGER_OWN_THREAD=y`, `bmi270_trigger.c` creates its thread at **`K_PRIO_COOP(CONFIG_BMI270_THREAD_PRIORITY)`** (cooperative, NOT preemptive!).
   - Setting `CONFIG_BMI270_THREAD_PRIORITY=2` keeps our **Safety/Watchdog thread (`K_PRIO_COOP(0)`)** strictly higher priority than sensor acquisition.
3. **400 Hz ODR automatically engages Performance Filter Mode:**
   - In `bmi270.c`, any `ODR >= 100 Hz` sets `BMI270_ACC_FILT_PERF_OPT` (clean anti-aliasing / lower noise floor for vibration analysis).
4. **Watch item for real-hardware test — `INT_LATCH_PERMANENT`:**
   - `bmi270_trigger.c` programs `BMI270_INT_LATCH_PERMANENT` on init. Its `INT1` branch reads `INT_STATUS_0` to clear the latch, while its `INT2` (`DRDY`) branch relies on `drdy_handler` calling `sensor_sample_fetch(dev)`. We verify on the physical Nano whether `INT2` re-arms cleanly at 400 Hz; if it latches once, we have a crisp diagnostic counter (`rate_hz`) that immediately reveals it.

## Priority Hierarchy (Zephyr Inverted Numbering)

In Zephyr, **lower numbers = higher priority**:
- Negative values (`K_PRIO_COOP(n)`) are **cooperative** (cannot be preempted by other threads until they block/yield).
- Non-negative values (`K_PRIO_PREEMPT(n)`) are **preemptive** (`0` is highest preemptive).

| Thread | Zephyr Priority | Role |
| --- | --- | --- |
| **Safety / Watchdog** | `K_PRIO_COOP(0)` | Highest priority. Checks acquisition & DSP heartbeats every 500 ms; raises `fault_flags` and blinks LED fast on stall. |
| **BMI270 Acquisition** | `K_PRIO_COOP(2)` | Dedicated driver thread woken by `INT2` DRDY ISR via `k_sem`. Performs 12-byte I²C burst read, timestamps sample, pushes into `128U` SPSC ring buffer, signals `frame_ready_sem` every 128 samples. |
| **DSP / Frame Consumer** | `K_PRIO_PREEMPT(2)` | Wakes on `frame_ready_sem`. Drains 128 samples into ping-pong double buffer `frame_buf[2][128]`. Phase 2 computes AC RMS & timing benchmark; Phase 3 inserts Hann window + CMSIS-DSP `arm_rfft_fast_f32`. |
| **Main / Telemetry / Log** | `K_PRIO_PREEMPT(3)` | Lowest priority (`CONFIG_MAIN_THREAD_PRIORITY=3`). Prints ≤ 64 B USB CDC ACM metrics once per second. Future home for BLE GATT notifications & shell. |

## SPSC Ring Buffer Design (`src/spsc_ring.h`)

- **Capacity:** `128U` samples (`SPSC_RING_MASK = 127U`), static BSS allocation (**0 heap / malloc**).
- **Wrap-safe `uint8_t` indices:** `head` and `tail` are `uint8_t` (0–255). Occupancy is always `(uint8_t)(head - tail)` (0–128 unambiguous!), and slot indexing uses `head & SPSC_RING_MASK`.
- **Memory ordering:** Zephyr `k_spinlock` + `compiler_barrier()` protect metadata updates and prevent reordering across producer/consumer handoff on ARM Cortex-M4F.
- **Instrumentation:** Tracks `dropped_count` and `high_watermark` (peak occupancy before drain) so we can verify zero dropped samples under 400 Hz continuous load.

## Timing Budget Math (400 Hz @ 400 kHz I²C)

- Sample period at 400 Hz: **2,500 µs**
- Frame duration (128 samples): **320 ms** (`3.125 frames/s`)
- Estimated I²C 12-byte burst read @ 400 kHz: **~360–500 µs** (~15–20% bus utilization)
- Ring buffer hold time before overflow if DSP stalls: **320 ms** (128 samples)
- Phase 3 DSP processing target: **< 263 µs/frame** (benchmarked right in the `dsp_us` field!)

## Verification Metrics (USB Serial, ≤ 64 B per line)

Every second, the main thread emits two compact lines:
```text
r=400 p=128 drp=0 ac=0.03
f=4xxus d=xxus flt=0
```
- `r` — measured sample rate in Hz (expect **~400 Hz**; if `1`, `INT2` latch needs clearing!)
- `p` — SPSC peak occupancy (expect **≤ 128**, ideally ~128 just before frame drain)
- `drp` — dropped samples (expect **0**)
- `ac` — dynamic AC RMS acceleration magnitude in m/s² (gravity removed; spikes immediately when tapping/shaking)
- `f` — average `sensor_sample_fetch` + push duration in µs
- `d` — last frame processing duration in µs (compare vs 263 µs budget)
- `flt` — safety watchdog fault bitmask (expect **0**)
