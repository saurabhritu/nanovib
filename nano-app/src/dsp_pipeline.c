/*
 * Phase 4: Optimized CMSIS-DSP Pipeline (mag_squared + ISO 10816 mm/s velocity)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "dsp_pipeline.h"

#include <math.h>
#include <arm_math.h>
#include <cmsis_core.h>
#include <zephyr/kernel.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* nRF52840 Cortex-M4F core clock = 64 MHz (15.625 ns per DWT cycle) */
#define CPU_CYCLES_PER_US 64U

static arm_rfft_fast_instance_f32 g_rfft;
static uint16_t g_odr_hz = 400U;
static uint16_t g_fft_size = 128U;
static uint16_t g_half_bins = 64U;
static float g_bin_hz = 3.125f;
static uint32_t g_k_min = 3U; /* ceil(10 Hz / bin_hz) */

/* Precomputed tables (rebuilt only on odr_hz / fft_size change) */
static float g_hann[DSP_MAX_FFT_SIZE];
static float g_vel_sq_scale[DSP_MAX_HALF_BINS]; /* (4*1000 / (N*2*pi*f_k))^2 */

/* Static working buffers (zero heap, zero thread stack bloat) */
static float g_mag_ac[DSP_MAX_FFT_SIZE];
static float g_fft_in[DSP_MAX_FFT_SIZE];
static float g_fft_out[DSP_MAX_FFT_SIZE];
static float g_power[DSP_MAX_HALF_BINS];        /* Re^2 + Im^2 (raw FFT^2) */
static float g_vel_power[DSP_MAX_HALF_BINS];    /* Single-sided peak^2 (mm/s)^2 */
static struct imu_sample g_sim_buf[DSP_MAX_FFT_SIZE];
static uint32_t g_sim_phase;

static struct k_spinlock g_spec_lock;

static void rebuild_tables(uint16_t odr_hz, uint16_t fft_size)
{
	const float inv_n = 1.0f / (float)fft_size;
	const float acc_scale = 4.0f * inv_n; /* Hann coherent gain = 0.5 */

	g_odr_hz = odr_hz;
	g_fft_size = fft_size;
	g_half_bins = fft_size / 2U;
	g_bin_hz = (float)odr_hz * inv_n;

	uint32_t kmin = (uint32_t)ceilf(DSP_VEL_MIN_FREQ_HZ / g_bin_hz);

	if (kmin < 1U) {
		kmin = 1U;
	}
	if (kmin >= g_half_bins) {
		kmin = g_half_bins - 1U;
	}
	g_k_min = kmin;

	for (uint32_t i = 0U; i < fft_size; i++) {
		g_hann[i] = 0.5f * (1.0f - cosf((2.0f * (float)M_PI * (float)i) /
						(float)(fft_size - 1U)));
	}

	g_vel_sq_scale[0] = 0.0f;
	for (uint32_t k = 1U; k < g_half_bins; k++) {
		float fk = (float)k * g_bin_hz;
		float v_scale = (acc_scale * 1000.0f) /
				(2.0f * (float)M_PI * fk);

		g_vel_sq_scale[k] = v_scale * v_scale;
	}
}

int dsp_pipeline_configure(uint16_t odr_hz, uint16_t fft_size)
{
	if ((odr_hz != 200U && odr_hz != 400U) ||
	    (fft_size != 128U && fft_size != 256U)) {
		return -EINVAL;
	}

	arm_status st = arm_rfft_fast_init_f32(&g_rfft, fft_size);

	if (st != ARM_MATH_SUCCESS) {
		return -EIO;
	}

	rebuild_tables(odr_hz, fft_size);
	return 0;
}

int dsp_pipeline_init(uint16_t odr_hz, uint16_t fft_size)
{
	CoreDebug->DEMCR |= CoreDebug_DEMCR_TRCENA_Msk;
	DWT->CYCCNT = 0U;
	DWT->CTRL |= DWT_CTRL_CYCCNTENA_Msk;

	return dsp_pipeline_configure(odr_hz, fft_size);
}

uint16_t dsp_pipeline_get_fft_size(void)
{
	return g_fft_size;
}

uint16_t dsp_pipeline_get_odr_hz(void)
{
	return g_odr_hz;
}

void dsp_pipeline_process(const struct imu_sample *frame,
			  struct dsp_features *out)
{
	const uint32_t n = g_fft_size;
	const uint32_t half = g_half_bins;
	const float inv_n = 1.0f / (float)n;
	uint32_t cyc0 = DWT->CYCCNT;
	float sum = 0.0f;

	/* Orientation-independent magnitude via hardware VSQRT.F32 */
	for (uint32_t i = 0U; i < n; i++) {
		float ax = frame[i].ax;
		float ay = frame[i].ay;
		float az = frame[i].az;
		float m;

		arm_sqrt_f32(ax * ax + ay * ay + az * az, &m);
		g_mag_ac[i] = m;
		sum += m;
	}

	/* Subtract DC gravity mean, apply Hann window, compute AC RMS & peak */
	float neg_mean = -(sum * inv_n);
	float sum_sq = 0.0f;
	float max_abs = 0.0f;

	for (uint32_t i = 0U; i < n; i++) {
		float v = g_mag_ac[i] + neg_mean;
		float av = (v >= 0.0f) ? v : -v;

		g_fft_in[i] = v * g_hann[i];
		sum_sq += v * v;
		if (av > max_abs) {
			max_abs = av;
		}
	}

	float rms_acc;

	arm_sqrt_f32(sum_sq * inv_n, &rms_acc);
	out->rms_acc_mps2 = rms_acc;
	out->crest_factor = (rms_acc > 1e-4f) ? (max_abs / rms_acc) : 0.0f;

	/* Real FFT -> power spectrum (Re^2 + Im^2, zero per-bin VSQRT!) */
	arm_rfft_fast_f32(&g_rfft, g_fft_in, g_fft_out, 0);
	g_power[0] = 0.0f;
	arm_cmplx_mag_squared_f32(&g_fft_out[2], &g_power[1], half - 1U);

	/* Convert bins to single-sided velocity peak^2 (mm/s)^2 */
	float e_total = 0.0f;
	float e_low = 0.0f;
	float e_mid = 0.0f;
	float e_hi = 0.0f;
	float peak_v2 = 0.0f;
	uint32_t peak_idx = g_k_min;

	k_spinlock_key_t key = k_spin_lock(&g_spec_lock);

	g_vel_power[0] = 0.0f;
	for (uint32_t k = 1U; k < half; k++) {
		float vp = g_power[k] * g_vel_sq_scale[k];

		g_vel_power[k] = vp;

		if (k < g_k_min) {
			continue;
		}

		float fk = (float)k * g_bin_hz;

		e_total += vp;
		if (fk <= 50.0f) {
			e_low += vp;
		} else if (fk <= 125.0f) {
			e_mid += vp;
		} else {
			e_hi += vp;
		}

		if (vp > peak_v2) {
			peak_v2 = vp;
			peak_idx = k;
		}
	}

	/* Only 6 VSQRT calls total: 1 peak + 2 neighbors + 4 RMS/bands */
	float peak_amp = 0.0f;

	arm_sqrt_f32(peak_v2, &peak_amp);
	out->peak_amp_mms = peak_amp;

	float bin_est = (float)peak_idx;

	if (peak_idx > g_k_min && peak_idx < (half - 1U)) {
		float a = 0.0f;
		float c = 0.0f;

		arm_sqrt_f32(g_vel_power[peak_idx - 1U], &a);
		arm_sqrt_f32(g_vel_power[peak_idx + 1U], &c);
		float denom = a - (2.0f * peak_amp) + c;
		float abs_d = (denom >= 0.0f) ? denom : -denom;

		if (abs_d > 1e-6f) {
			float delta = 0.5f * (a - c) / denom;

			if (delta > -0.5f && delta < 0.5f) {
				bin_est += delta;
			}
		}
	}

	k_spin_unlock(&g_spec_lock, key);

	out->peak_freq_hz = bin_est * g_bin_hz;

	/* Divide sum of peak^2 by 2 for sinusoidal RMS^2 (ISO 10816 mm/s) */
	arm_sqrt_f32(e_total * 0.5f, &out->rms_vel_mms);
	arm_sqrt_f32(e_low * 0.5f, &out->band_low_mms);
	arm_sqrt_f32(e_mid * 0.5f, &out->band_mid_mms);
	arm_sqrt_f32(e_hi * 0.5f, &out->band_high_mms);

	out->exec_us = (DWT->CYCCNT - cyc0) / CPU_CYCLES_PER_US;
}

uint8_t dsp_pipeline_export_spectrum(uint16_t *out_bins, uint8_t max_bins)
{
	uint32_t half = g_half_bins;
	uint8_t count = (uint8_t)(half - 1U);

	if (count > max_bins) {
		count = max_bins;
	}

	/* If fft_size=256 (127 bins), pair-average into 63 bins to fit 1 notify */
	uint32_t step = (half - 1U > max_bins) ? 2U : 1U;

	k_spinlock_key_t key = k_spin_lock(&g_spec_lock);

	for (uint8_t i = 0U; i < count; i++) {
		uint32_t k0 = 1U + (uint32_t)i * step;
		float vp = g_vel_power[k0];

		if (step == 2U && (k0 + 1U) < half) {
			float vp2 = g_vel_power[k0 + 1U];

			if (vp2 > vp) {
				vp = vp2; /* Max-hold preserves sharp peaks */
			}
		}

		float v_mms = 0.0f;

		arm_sqrt_f32(vp, &v_mms);
		float scaled = v_mms * 100.0f; /* 0.01 mm/s per LSB */

		if (scaled > 65535.0f) {
			scaled = 65535.0f;
		}
		out_bins[i] = (uint16_t)(scaled + 0.5f);
	}

	k_spin_unlock(&g_spec_lock, key);
	return count;
}

void dsp_pipeline_run_sim_fault(struct dsp_features *out)
{
	const uint32_t n = g_fft_size;
	const float dt = 1.0f / (float)g_odr_hz;
	const float two_pi = 2.0f * (float)M_PI;

	/*
	 * Synthetic Pump P-204 outer-race bearing wear (mm/s converted to m/s^2
	 * via a = 2*pi*f*v/1000): 24.2 Hz (1x), 87.0 Hz BPFO, sidebands +-24.2 Hz.
	 */
	g_sim_phase++;
	float jitter = 1.0f + 0.04f * sinf((float)g_sim_phase * 0.7f);

	for (uint32_t i = 0U; i < n; i++) {
		float t = (float)i * dt;
		float a_dyn = jitter * (
			0.23f * sinf(two_pi * 24.2f * t) +
			0.47f * sinf(two_pi * 62.8f * t) +
			1.31f * sinf(two_pi * 87.0f * t) +
			0.94f * sinf(two_pi * 111.2f * t));

		g_sim_buf[i].timestamp_us = (uint32_t)(t * 1e6f);
		g_sim_buf[i].ax = 0.0f;
		g_sim_buf[i].ay = 0.0f;
		g_sim_buf[i].az = 9.81f + a_dyn;
	}

	dsp_pipeline_process(g_sim_buf, out);
}
