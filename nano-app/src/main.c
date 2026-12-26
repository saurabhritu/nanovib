/*
 * Phase 4: Zephyr RTOS Vibration Monitor + BLE GATT Service + NVS + 2M PHY
 *
 * Thread priority hierarchy (Zephyr inverted numbering: lower = higher):
 *   - Safety / Watchdog  : K_PRIO_COOP(0)    (cooperative, highest)
 *   - Acquisition Thread : K_PRIO_PREEMPT(1) (woken by 200/400 Hz k_timer ISR)
 *   - DSP / FFT Thread   : K_PRIO_PREEMPT(2) (mag_squared + ISO 10816 mm/s)
 *   - Main / BLE Log     : K_PRIO_PREEMPT(3) (lowest)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/logging/log.h>
#include <zephyr/storage/flash_map.h>
#include <zephyr/sys/atomic.h>
#include <zephyr/sys/reboot.h>

#include "aux_sensors.h"
#include "ble_service.h"
#include "config_store.h"
#include "dsp_pipeline.h"
#include "mesh_service.h"
#include "spsc_ring.h"
#include "status_leds.h"

LOG_MODULE_REGISTER(app, LOG_LEVEL_INF);

#define IMU_OVERSAMPLING     1
#define BATCH_SAMPLES        64U /* Half of 128U SPSC ring = 50% headroom */

#define SAFETY_STACK_SIZE    1024
#define ACQ_STACK_SIZE       1536
#define DSP_STACK_SIZE       2560
#define SAFETY_PRIO          K_PRIO_COOP(0)
#define ACQ_PRIO             K_PRIO_PREEMPT(1)
#define DSP_PRIO             K_PRIO_PREEMPT(2)

#define FAULT_IMU_INIT       BIT(0)
#define FAULT_ACQ_STALL      BIT(1)
#define FAULT_DSP_STALL      BIT(2)
#define FAULT_RING_DROP      BIT(3)
#define FAULT_DSP_INIT       BIT(4)
#define FAULT_BLE_INIT       BIT(5)

#define IMU_NODE             DT_ALIAS(accel0)

static const struct device *const imu_dev = DEVICE_DT_GET(IMU_NODE);

/* Static buffers: zero heap allocation */
static struct spsc_ring g_ring;
static struct imu_sample g_frame_buf[2][DSP_MAX_FFT_SIZE];
static uint8_t g_active_buf;
static uint16_t g_frame_fill;
static uint8_t g_batch_fill;
static uint16_t g_spec_bins[DSP_SPECTRUM_MAX_BINS];

static struct k_spinlock g_feat_lock;
static struct dsp_features g_latest_feat;
static uint8_t g_latest_state;

static K_SEM_DEFINE(acq_sem, 0, 1);
static K_SEM_DEFINE(frame_ready_sem, 0, 4);

static atomic_t g_acq_samples;
static atomic_t g_dsp_frames;
static atomic_t g_fetch_us_sum;
static atomic_t g_fetch_us_cnt;
static atomic_t g_fault_flags;

/* Runtime control flags (updated from BLE GATT handlers) */
static atomic_t g_running = ATOMIC_INIT(1);
static atomic_t g_sim_fault;
static atomic_t g_zero_cal_req;
static atomic_t g_reconfig_req;
static atomic_t g_req_odr = ATOMIC_INIT(400);
static atomic_t g_req_fft = ATOMIC_INIT(128);
static atomic_t g_req_range = ATOMIC_INIT(4);

K_THREAD_STACK_DEFINE(safety_stack, SAFETY_STACK_SIZE);
K_THREAD_STACK_DEFINE(acq_stack, ACQ_STACK_SIZE);
K_THREAD_STACK_DEFINE(dsp_stack, DSP_STACK_SIZE);
static struct k_thread safety_thread_data;
static struct k_thread acq_thread_data;
static struct k_thread dsp_thread_data;

static void sample_timer_isr(struct k_timer *timer)
{
	ARG_UNUSED(timer);
	k_sem_give(&acq_sem);
}

K_TIMER_DEFINE(sample_timer, sample_timer_isr, NULL);

static int configure_imu(const struct device *dev, uint16_t odr_hz,
			 uint8_t range_g)
{
	struct sensor_value full_scale = { .val1 = range_g, .val2 = 0 };
	struct sensor_value odr = { .val1 = odr_hz, .val2 = 0 };
	struct sensor_value osr = { .val1 = IMU_OVERSAMPLING, .val2 = 0 };
	int ret;

	/* Zephyr v4.5.0 bmi270.c expects integer G (2, 4, 8, 16) */
	ret = sensor_attr_set(dev, SENSOR_CHAN_ACCEL_XYZ,
			      SENSOR_ATTR_FULL_SCALE, &full_scale);
	if (ret < 0) {
		LOG_WRN("fs=%ug err %d", range_g, ret);
	}

	ret = sensor_attr_set(dev, SENSOR_CHAN_ACCEL_XYZ,
			      SENSOR_ATTR_SAMPLING_FREQUENCY, &odr);
	if (ret < 0) {
		LOG_WRN("odr=%uHz err %d", odr_hz, ret);
		return ret;
	}

	ret = sensor_attr_set(dev, SENSOR_CHAN_ACCEL_XYZ,
			      SENSOR_ATTR_OVERSAMPLING, &osr);
	if (ret < 0) {
		LOG_WRN("osr=%d err %d", IMU_OVERSAMPLING, ret);
	}

	return 0;
}

static void start_timer_for_odr(uint16_t odr_hz)
{
	uint32_t period_us = 1000000U / (uint32_t)odr_hz;

	k_timer_start(&sample_timer, K_USEC(period_us), K_USEC(period_us));
}

static int on_ble_sampling_cfg(uint16_t odr_hz, uint16_t fft_size,
			       uint8_t accel_range_g)
{
	atomic_set(&g_req_odr, (atomic_val_t)odr_hz);
	atomic_set(&g_req_fft, (atomic_val_t)fft_size);
	atomic_set(&g_req_range, (atomic_val_t)accel_range_g);
	atomic_set(&g_reconfig_req, 1);

	if (atomic_get(&g_running) != 0) {
		start_timer_for_odr(odr_hz);
	}
	return 0;
}

static void on_ble_control_cmd(uint8_t cmd)
{
	struct app_config cfg;

	switch (cmd) {
	case CTRL_CMD_STOP:
		atomic_set(&g_running, 0);
		k_timer_stop(&sample_timer);
		break;
	case CTRL_CMD_START:
		config_store_get(&cfg);
		atomic_set(&g_running, 1);
		start_timer_for_odr(cfg.odr_hz);
		break;
	case CTRL_CMD_ZERO_CAL:
		atomic_set(&g_zero_cal_req, 1);
		status_leds_flash_confirm();
		break;
	case CTRL_CMD_FACTORY_RESET: {
		const struct flash_area *fa = NULL;

		LOG_WRN("FACTORY RESET: wiping NVS/Mesh");
		mesh_service_reset();
		if (flash_area_open(FIXED_PARTITION_ID(storage_partition), &fa) == 0) {
			(void)flash_area_erase(fa, 0, fa->fa_size);
			flash_area_close(fa);
		}
		status_leds_flash_confirm();
		k_msleep(250);
		sys_reboot(SYS_REBOOT_COLD);
		break;
	}
	case CTRL_CMD_SIM_TOGGLE: {
		atomic_val_t next = (atomic_get(&g_sim_fault) == 0) ? 1 : 0;

		atomic_set(&g_sim_fault, next);
		break;
	}
	default:
		break;
	}
}

static void acq_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	struct sensor_value accel[3];
	struct sensor_value gyro[3];
	struct imu_sample s;
	uint8_t cal_cnt = 0U;
	float cal_sx = 0.0f;
	float cal_sy = 0.0f;
	float cal_sz = 0.0f;
	float gyro_sq_sum = 0.0f;
	uint8_t gyro_cnt = 0U;

	while (1) {
		k_sem_take(&acq_sem, K_FOREVER);

		if (atomic_cas(&g_reconfig_req, 1, 0)) {
			uint16_t odr = (uint16_t)atomic_get(&g_req_odr);
			uint16_t fft = (uint16_t)atomic_get(&g_req_fft);
			uint8_t rng = (uint8_t)atomic_get(&g_req_range);

			(void)configure_imu(imu_dev, odr, rng);
			(void)dsp_pipeline_configure(odr, fft);
			g_frame_fill = 0U;
		}

		uint32_t t0 = k_cycle_get_32();

		if (sensor_sample_fetch(imu_dev) < 0) {
			continue;
		}
		if (sensor_channel_get(imu_dev, SENSOR_CHAN_ACCEL_XYZ,
				       accel) < 0) {
			continue;
		}

		/* Gyroscope rides free inside the same 12-byte BMI270 burst! */
		if (sensor_channel_get(imu_dev, SENSOR_CHAN_GYRO_XYZ,
				       gyro) == 0) {
			const float rad_to_deg = 57.2957795f;
			float gx = sensor_value_to_float(&gyro[0]) * rad_to_deg;
			float gy = sensor_value_to_float(&gyro[1]) * rad_to_deg;
			float gz = sensor_value_to_float(&gyro[2]) * rad_to_deg;

			gyro_sq_sum += gx * gx + gy * gy + gz * gz;
			gyro_cnt++;
			if (gyro_cnt >= 64U) {
				float rms_dps = 0.0f;

				if (gyro_sq_sum > 0.0f) {
					float avg = gyro_sq_sum / (float)gyro_cnt;

					/* Fast Newton sqrt */
					float x = avg;

					for (int k = 0; k < 4; k++) {
						x = 0.5f * (x + avg / x);
					}
					rms_dps = x;
				}
				aux_sensors_set_gyro_rms(rms_dps);
				gyro_sq_sum = 0.0f;
				gyro_cnt = 0U;
			}
		}

		s.timestamp_us = k_cyc_to_us_floor32(t0);
		s.ax = sensor_value_to_float(&accel[0]);
		s.ay = sensor_value_to_float(&accel[1]);
		s.az = sensor_value_to_float(&accel[2]);

		if (atomic_get(&g_zero_cal_req) != 0) {
			cal_sx += s.ax;
			cal_sy += s.ay;
			cal_sz += s.az - 9.80665f;
			cal_cnt++;
			if (cal_cnt >= 16U) {
				struct app_config cfg;

				config_store_get(&cfg);
				cfg.zero_ax = cal_sx / 16.0f;
				cfg.zero_ay = cal_sy / 16.0f;
				cfg.zero_az = cal_sz / 16.0f;
				(void)config_store_save(&cfg);
				cal_sx = cal_sy = cal_sz = 0.0f;
				cal_cnt = 0U;
				atomic_set(&g_zero_cal_req, 0);
				LOG_INF("zero cal saved");
			}
		}

		if (!spsc_ring_push(&g_ring, &s)) {
			atomic_or(&g_fault_flags, FAULT_RING_DROP);
		}

		atomic_inc(&g_acq_samples);

		uint32_t dt_us = k_cyc_to_us_floor32(k_cycle_get_32() - t0);

		atomic_add(&g_fetch_us_sum, dt_us);
		atomic_inc(&g_fetch_us_cnt);

		g_batch_fill++;
		if (g_batch_fill >= BATCH_SAMPLES) {
			g_batch_fill = 0U;
			k_sem_give(&frame_ready_sem);
		}
	}
}

static void publish_frame(const struct dsp_features *feat, bool sim_active)
{
	struct app_config cfg;
	struct ble_telemetry_pkt pkt;
	uint8_t flags = 0U;
	uint8_t state = VIB_STATE_NOMINAL;

	config_store_get(&cfg);

	if (feat->rms_vel_mms >= cfg.vel_crit_mms) {
		flags |= ALERT_FLAG_CRIT;
		state = VIB_STATE_CRITICAL;
	} else if (feat->rms_vel_mms >= cfg.vel_warn_mms) {
		flags |= ALERT_FLAG_WARN;
		state = VIB_STATE_WARNING;
	}

	if (feat->peak_freq_hz < (float)cfg.peak_freq_min_hz ||
	    feat->peak_freq_hz > (float)cfg.peak_freq_max_hz) {
		flags |= ALERT_FLAG_FREQ_OOB;
	}
	if (atomic_get(&g_fault_flags) != 0) {
		flags |= ALERT_FLAG_HW_FAULT;
	}
	if (sim_active) {
		flags |= ALERT_FLAG_SIM_FAULT;
	}

	k_spinlock_key_t key = k_spin_lock(&g_feat_lock);

	g_latest_feat = *feat;
	g_latest_state = state;
	k_spin_unlock(&g_feat_lock, key);

	pkt.timestamp_ms = k_uptime_get_32();
	pkt.rms_vel_mms = feat->rms_vel_mms;
	pkt.peak_freq_hz = feat->peak_freq_hz;
	pkt.peak_amp_mms = feat->peak_amp_mms;
	pkt.crest_factor = feat->crest_factor;
	pkt.band_low_mms = feat->band_low_mms;
	pkt.band_mid_mms = feat->band_mid_mms;
	pkt.band_high_mms = feat->band_high_mms;
	pkt.alert_flags = flags;
	pkt.state = state;

	if (atomic_get(&g_fault_flags) != 0) {
		status_leds_set_vib(LED_VIB_FAULT);
	} else if (state == VIB_STATE_CRITICAL) {
		status_leds_set_vib(LED_VIB_CRITICAL);
	} else if (state == VIB_STATE_WARNING) {
		status_leds_set_vib(LED_VIB_WARNING);
	} else {
		status_leds_set_vib(LED_VIB_NOMINAL);
	}

	ble_service_update_telemetry(&pkt);

	/* On-demand: compute & send 63-bin spectrum only if subscribed */
	if (ble_service_spectrum_subscribed()) {
		uint8_t n = dsp_pipeline_export_spectrum(
			g_spec_bins, DSP_SPECTRUM_MAX_BINS);
		ble_service_notify_spectrum(dsp_pipeline_get_odr_hz(),
					    g_spec_bins, n);
	}
}

static void dsp_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	struct imu_sample scratch[BATCH_SAMPLES];
	struct dsp_features feat;

	while (1) {
		k_sem_take(&frame_ready_sem, K_FOREVER);

		uint8_t n = spsc_ring_pop_batch(&g_ring, scratch,
						BATCH_SAMPLES);
		uint16_t target_len = dsp_pipeline_get_fft_size();

		for (uint8_t i = 0U; i < n; i++) {
			g_frame_buf[g_active_buf][g_frame_fill++] = scratch[i];

			if (g_frame_fill >= target_len) {
				const struct imu_sample *ready =
					g_frame_buf[g_active_buf];
				bool sim = (atomic_get(&g_sim_fault) != 0);

				g_active_buf ^= 1U;
				g_frame_fill = 0U;

				if (sim) {
					dsp_pipeline_run_sim_fault(&feat);
				} else {
					dsp_pipeline_process(ready, &feat);
				}

				publish_frame(&feat, sim);
				atomic_inc(&g_dsp_frames);
			}
		}
	}
}

static void safety_thread(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	atomic_val_t prev_acq = 0;
	atomic_val_t prev_dsp = 0;
	uint8_t dsp_idle_ticks = 0U;

	k_msleep(2500);

	while (1) {
		k_msleep(500);

		if (atomic_get(&g_running) == 0) {
			atomic_and(&g_fault_flags,
				   ~(FAULT_ACQ_STALL | FAULT_DSP_STALL));
			prev_acq = atomic_get(&g_acq_samples);
			prev_dsp = atomic_get(&g_dsp_frames);
			dsp_idle_ticks = 0U;
			continue;
		}

		atomic_val_t cur_acq = atomic_get(&g_acq_samples);
		atomic_val_t cur_dsp = atomic_get(&g_dsp_frames);

		if (cur_acq == prev_acq) {
			atomic_or(&g_fault_flags, FAULT_ACQ_STALL);
		} else {
			atomic_and(&g_fault_flags, ~FAULT_ACQ_STALL);
		}

		if (cur_dsp == prev_dsp) {
			dsp_idle_ticks++;
			if (dsp_idle_ticks >= 3U) {
				atomic_or(&g_fault_flags, FAULT_DSP_STALL);
			}
		} else {
			dsp_idle_ticks = 0U;
			atomic_and(&g_fault_flags, ~FAULT_DSP_STALL);
		}

		prev_acq = cur_acq;
		prev_dsp = cur_dsp;
	}
}

static void snapshot_features(struct dsp_features *out, uint8_t *state_out)
{
	k_spinlock_key_t key = k_spin_lock(&g_feat_lock);

	*out = g_latest_feat;
	*state_out = g_latest_state;
	k_spin_unlock(&g_feat_lock, key);
}

static void on_wave_toggle_ble(void)
{
	bool next = !ble_service_tx_active();

	ble_service_set_tx_enabled(next);
	status_leds_flash_confirm();
}

static void on_hold_factory_reset(void)
{
	on_ble_control_cmd(CTRL_CMD_FACTORY_RESET);
}

static void on_aux_snapshot(const struct aux_snapshot *snap)
{
	struct ble_aux_telemetry pkt = {
		.gyro_rms_dps = snap->gyro_rms_dps,
		.temp_c = snap->temp_c,
		.humidity_pct = snap->humidity_pct,
		.die_temp_c = snap->die_temp_c,
		.pressure_hpa = snap->pressure_hpa,
		.mag_total_ut = snap->mag_total_ut,
		.light_lux = snap->light_lux,
		.prox_raw = snap->prox_raw,
		.aux_flags = snap->aux_flags,
	};

	ble_service_update_aux(&pkt);
}

static void publish_mesh_now(void)
{
	struct dsp_features feat;
	struct aux_snapshot aux;
	uint8_t state;
	uint8_t flags = 0U;

	k_spinlock_key_t key = k_spin_lock(&g_feat_lock);

	feat = g_latest_feat;
	state = g_latest_state;
	k_spin_unlock(&g_feat_lock, key);
	aux_sensors_get_snapshot(&aux);

	if (state == VIB_STATE_CRITICAL) {
		flags |= ALERT_FLAG_CRIT;
	} else if (state == VIB_STATE_WARNING) {
		flags |= ALERT_FLAG_WARN;
	}
	if (atomic_get(&g_fault_flags) != 0) {
		flags |= ALERT_FLAG_HW_FAULT;
	}
	if (atomic_get(&g_sim_fault) != 0) {
		flags |= ALERT_FLAG_SIM_FAULT;
	}

	mesh_service_publish_health(feat.rms_vel_mms, feat.peak_freq_hz,
				    aux.temp_c, state, flags, aux.light_lux);
}

static void on_mesh_health_get(void)
{
	publish_mesh_now();
}

static void on_mesh_set_thresh(uint16_t warn_x100, uint16_t crit_x100)
{
	struct app_config cfg;

	if (crit_x100 < warn_x100 + 20U) {
		return;
	}
	config_store_get(&cfg);
	cfg.vel_warn_mms = (float)warn_x100 / 100.0f;
	cfg.vel_crit_mms = (float)crit_x100 / 100.0f;
	(void)config_store_save(&cfg);
	status_leds_flash_confirm();
}

static void on_mesh_fleet_updated(void)
{
	ble_service_notify_fleet();
}

static void on_ble_fleet_cmd(const nanovib_fleet_cmd_t *cmd)
{
	if (cmd->cmd == NANOVIB_FLEET_CMD_HEALTH_GET) {
		(void)mesh_service_send_health_get(cmd->target_addr);
	} else if (cmd->cmd == NANOVIB_FLEET_CMD_SET_THRESH) {
		(void)mesh_service_send_set_thresh(cmd->target_addr,
						   cmd->warn_x100,
						   cmd->crit_x100);
	}
}

int main(void)
{
	static const struct ble_app_cbs ble_cbs = {
		.on_sampling_cfg = on_ble_sampling_cfg,
		.on_control_cmd = on_ble_control_cmd,
		.on_fleet_cmd = on_ble_fleet_cmd,
	};
	static const struct aux_cbs aux_callbacks = {
		.on_wave_toggle_ble = on_wave_toggle_ble,
		.on_hold_factory_reset = on_hold_factory_reset,
		.on_snapshot = on_aux_snapshot,
	};
	static const struct mesh_app_cbs mesh_callbacks = {
		.on_health_get = on_mesh_health_get,
		.on_set_thresh = on_mesh_set_thresh,
		.on_fleet_updated = on_mesh_fleet_updated,
	};
	struct app_config cfg;
	struct dsp_features feat;
	uint8_t state = 0U;
	uint8_t prev_state = 0U;
	uint8_t log_slot = 0U;
	uint32_t last_mesh_ms = 0U;
	atomic_val_t last_acq = 0;
	uint32_t last_rate_ms = 0U;

	if (status_leds_init() < 0) {
		LOG_ERR("Status LEDs not ready");
		return 0;
	}

	spsc_ring_init(&g_ring);
	(void)config_store_init();

	k_msleep(1000);
	LOG_INF("Phase 7: GATT + BLE Mesh");
	k_msleep(200);

	/*
	 * Required Zephyr order when BT_SETTINGS + BT_MESH are both enabled:
	 *   1. bt_enable() + bt_mesh_init()
	 *   2. settings_load() (restores BLE ID address, SMP keys, Mesh keys)
	 *   3. bt_mesh_prov_enable() (if unprovisioned) + custom GATT advertising
	 */
	if (ble_service_init(&ble_cbs) < 0) {
		atomic_or(&g_fault_flags, FAULT_BLE_INIT);
		status_leds_set_vib(LED_VIB_FAULT);
		goto fault_blink;
	}
	k_msleep(120);

	(void)mesh_service_init(&mesh_callbacks);
	k_msleep(120);

	(void)config_store_load();
	k_msleep(120);

	(void)mesh_service_start();
	k_msleep(120);

	(void)ble_service_start_adv();
	k_msleep(120);

	(void)aux_sensors_init(&aux_callbacks);

	config_store_get(&cfg);
	atomic_set(&g_req_odr, (atomic_val_t)cfg.odr_hz);
	atomic_set(&g_req_fft, (atomic_val_t)cfg.fft_size);
	atomic_set(&g_req_range, (atomic_val_t)cfg.accel_range_g);

	if (dsp_pipeline_init(cfg.odr_hz, cfg.fft_size) < 0) {
		LOG_ERR("DSP init failed");
		atomic_or(&g_fault_flags, FAULT_DSP_INIT);
		goto fault_blink;
	}

	if (!device_is_ready(imu_dev)) {
		LOG_ERR("IMU not ready: %s", imu_dev->name);
		atomic_or(&g_fault_flags, FAULT_IMU_INIT);
		goto fault_blink;
	}

	if (configure_imu(imu_dev, cfg.odr_hz, cfg.accel_range_g) < 0) {
		atomic_or(&g_fault_flags, FAULT_IMU_INIT);
		goto fault_blink;
	}

	k_thread_create(&dsp_thread_data, dsp_stack,
			K_THREAD_STACK_SIZEOF(dsp_stack),
			dsp_thread, NULL, NULL, NULL,
			DSP_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&dsp_thread_data, "dsp");

	k_thread_create(&acq_thread_data, acq_stack,
			K_THREAD_STACK_SIZEOF(acq_stack),
			acq_thread, NULL, NULL, NULL,
			ACQ_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&acq_thread_data, "acq");

	k_thread_create(&safety_thread_data, safety_stack,
			K_THREAD_STACK_SIZEOF(safety_stack),
			safety_thread, NULL, NULL, NULL,
			SAFETY_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&safety_thread_data, "safety");

	last_rate_ms = k_uptime_get_32();
	start_timer_for_odr(cfg.odr_hz);

	/*
	 * Rotate one compact <= 64 B LOG_INF every 500 ms for clean USB CDC ACM
	 * output alongside live BLE GATT notifications.
	 */
	while (1) {
		k_msleep(500);
		snapshot_features(&feat, &state);

		/* Publish 11 B Mesh health every 5 s or instantly on state change */
		uint32_t mesh_now = k_uptime_get_32();

		if ((state != prev_state) || (mesh_now - last_mesh_ms) >= 5000U) {
			prev_state = state;
			last_mesh_ms = mesh_now;
			publish_mesh_now();
		}

		switch (log_slot) {
		case 0U: {
			uint32_t now_ms = k_uptime_get_32();
			uint32_t elapsed = now_ms - last_rate_ms;
			atomic_val_t cur_acq = atomic_get(&g_acq_samples);
			uint32_t delta = (uint32_t)(cur_acq - last_acq);
			uint32_t rate_hz = (elapsed > 0U)
				? (delta * 1000U) / elapsed : 0U;
			uint8_t peak = 0U;
			uint32_t dropped = 0U;

			last_acq = cur_acq;
			last_rate_ms = now_ms;
			spsc_ring_snapshot_stats(&g_ring, &peak, &dropped,
						 true);
			LOG_INF("r=%u p=%u d=%u v=%.2f",
				rate_hz, peak, dropped,
				(double)feat.rms_vel_mms);
			break;
		}
		case 1U:
			LOG_INF("pk=%.1fHz a=%.2f cf=%.2f",
				(double)feat.peak_freq_hz,
				(double)feat.peak_amp_mms,
				(double)feat.crest_factor);
			break;
		case 2U:
			LOG_INF("b=(%.2f,%.2f,%.2f) s=%u",
				(double)feat.band_low_mms,
				(double)feat.band_mid_mms,
				(double)feat.band_high_mms,
				state);
			break;
		default: {
			uint32_t f_sum = (uint32_t)atomic_set(&g_fetch_us_sum,
							      0);
			uint32_t f_cnt = (uint32_t)atomic_set(&g_fetch_us_cnt,
							      0);
			uint32_t avg_fetch_us =
				(f_cnt > 0U) ? (f_sum / f_cnt) : 0U;
			uint32_t ble = ble_service_is_connected() ? 1U : 0U;
			struct aux_snapshot aux;

			aux_sensors_get_snapshot(&aux);
			LOG_INF("f=%u d=%u T=%.1f L=%u b=%u",
				avg_fetch_us, feat.exec_us,
				(double)aux.temp_c, aux.light_lux, ble);
			break;
		}
		}

		log_slot = (uint8_t)((log_slot + 1U) & 0x03U);
	}

fault_blink:
	while (1) {
		k_msleep(500);
	}

	return 0;
}
