# Phase 3: CMSIS-DSP FFT & Feature Extraction Pipeline

**Goal:** Replace Phase 2's placeholder RMS computation with a Cortex-M4F hardware-FPU **Hann window + 128-pt CMSIS-DSP Real FFT (`arm_rfft_fast_f32`) + feature extraction pipeline**, verified with a **50 Hz synthetic sine self-test** and benchmarked against the **`263 µs/frame`** budget.

## Zephyr v4.5.0 CMSIS-DSP Discovery

- `cmsis-dsp` was **not** in the initial west `project-filter` or `nano-app/west.yml` allowlist.
- We added `cmsis-dsp` to [west.yml](../../nano-app/west.yml) and fetched Zephyr v4.5.0's pinned revision (`45d23287f5b41be49612281a5e7c802c6a415388`).
- In Zephyr v4.5.0, the old per-category Kconfig flags (`CONFIG_CMSIS_DSP_TRANSFORM`, etc.) were replaced by a single `CONFIG_CMSIS_DSP=y` (with `CONFIG_CMSIS_DSP_LOOPUNROLL=y` defaulting on). Linker `--gc-sections` automatically strips unused FFT tables.

## Signal Processing Math (`N = 128`, `Fs = 400 Hz`)

| Parameter | Value | Why |
| --- | --- | --- |
| **FFT size (`N`)** | `128` | Matches `FRAME_SAMPLES` from Phase 2 and static ping-pong double buffer. |
| **Sample rate (`Fs`)** | `400 Hz` | Matches Phase 2 hardware-verified crystal-timed `k_timer` acquisition. |
| **Bin resolution (`Δf`)** | `3.125 Hz/bin` | `400 / 128 = 3.125 Hz`. Bin `16` lands *exactly* on `50.0 Hz`! |
| **Nyquist (`Fs/2`)** | `200 Hz` | Single-sided spectrum spans bins `1..63` (`3.125 – 196.875 Hz`). |
| **Window** | **Hann** | Reduces spectral leakage; coherent gain `0.5`, so single-sided amplitude scale is `4.0f / N`. |
| **Input signal** | Dynamic `|a| - mean(|a|)` | Orientation-independent; subtracting frame mean removes static 1g gravity DC component. |
| **Frequency refinement** | 3-point parabolic interpolation | Refines off-bin peaks (e.g. 47 Hz or 60 Hz) to sub-bin accuracy. |

## Extracted Features (Compact, BLE-Ready)

1. **`rms_acc` (m/s²):** AC RMS acceleration magnitude (overall vibration severity).
2. **`peak_freq_hz` (Hz):** Dominant non-DC spectral peak frequency.
3. **`peak_amp` (m/s²):** Window-corrected single-sided amplitude of the dominant peak.
4. **`crest_factor`:** `max(|x|) / rms_acc` (`≈ 1.41` for pure sine, `> 3–4` for impulsive taps/bearing impacts).
5. **3-Band Energy (`band_low`, `band_mid`, `band_high` in m/s²):**
   - **Low (`3.1 – 50.0 Hz`, bins `1..16`):** unbalance, looseness, mains hum
   - **Mid (`53.1 – 125.0 Hz`, bins `17..40`):** misalignment, harmonics, blade pass
   - **High (`128.1 – 196.9 Hz`, bins `41..63`):** resonance, high-frequency buzz

## Boot Self-Test (`50.0 Hz` Sine Wave)

Before starting live acquisition, `main()` synthesizes a 128-sample `1.0 m/s²` peak `50.0 Hz` sine wave riding on a `9.81 m/s²` DC gravity offset and runs it through the exact same `dsp_pipeline_process()` function:
- Expected **peak frequency:** **`50.0 Hz`** (bin 16)
- Expected **peak amplitude:** **`~1.00 m/s²`**
- Expected **crest factor:** **`~1.41`**
- Expected **DSP time:** **`< 263 µs`** on 64 MHz Cortex-M4F with hardware FPU + CMSIS-DSP loop unrolling.

## Workflow Note
- After building, notify user to **double-tap Reset** so the assistant can flash and automatically capture/analyze live serial logs directly from `/dev/cu.usbmodem*`.
