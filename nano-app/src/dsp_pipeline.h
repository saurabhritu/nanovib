/*
 * Phase 4: Optimized CMSIS-DSP Pipeline (mag_squared + ISO 10816 mm/s velocity)
 *
 * Supports runtime reconfiguration between:
 *   - ODR:      200 Hz or 400 Hz
 *   - FFT size: 128 or 256 samples
 *
 * Always-on background path uses arm_cmplx_mag_squared_f32() to avoid 60+
 * redundant VSQRT.F32 calls per frame. On-demand spectrum bin export converts
 * bins to uint16_t (0.01 mm/s) only when a BLE client subscribes.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_DSP_PIPELINE_H_
#define NANO_APP_DSP_PIPELINE_H_

#include <stdint.h>
#include <stdbool.h>
#include "spsc_ring.h"

#define DSP_MAX_FFT_SIZE      256U
#define DSP_MAX_HALF_BINS     (DSP_MAX_FFT_SIZE / 2U)
#define DSP_SPECTRUM_MAX_BINS 63U   /* Fits single BLE 2M PHY notify (132 B) */
#define DSP_VEL_MIN_FREQ_HZ   10.0f /* ISO 10816 lower velocity cutoff */

struct dsp_features {
	float rms_acc_mps2;   /* Time-domain AC RMS acceleration (m/s^2) */
	float rms_vel_mms;    /* ISO 10816 RMS velocity, 10 Hz..Nyquist (mm/s) */
	float peak_freq_hz;   /* Dominant peak frequency >= 10 Hz (Hz) */
	float peak_amp_mms;   /* Window-corrected velocity peak (mm/s) */
	float crest_factor;   /* Time-domain max(|x_ac|) / rms_acc_mps2 */
	float band_low_mms;   /* 10 - 50 Hz band RMS (mm/s) */
	float band_mid_mms;   /* 50 - 125 Hz band RMS (mm/s) */
	float band_high_mms;  /* 125 - Nyquist band RMS (mm/s) */
	uint32_t exec_us;     /* Measured DWT processing time (us) */
};

int dsp_pipeline_init(uint16_t odr_hz, uint16_t fft_size);
int dsp_pipeline_configure(uint16_t odr_hz, uint16_t fft_size);
uint16_t dsp_pipeline_get_fft_size(void);
uint16_t dsp_pipeline_get_odr_hz(void);

void dsp_pipeline_process(const struct imu_sample *frame,
			  struct dsp_features *out);

/*
 * On-demand export of quantized single-sided velocity spectrum (0.01 mm/s
 * per LSB, little-endian uint16_t). Call only when BLE client subscribes to
 * the Spectrum Bins characteristic. Returns number of bins written (<= 63).
 */
uint8_t dsp_pipeline_export_spectrum(uint16_t *out_bins, uint8_t max_bins);

/*
 * Injects synthetic 1x + outer-race bearing wear vibration (matching the
 * Ostinato VX-01 pump preset) into the exact same DSP pipeline.
 */
void dsp_pipeline_run_sim_fault(struct dsp_features *out);

#endif /* NANO_APP_DSP_PIPELINE_H_ */
