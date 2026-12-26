/*
 * Phase 6: Configurable Onboard Multi-Sensor Hub & Hands-Free Gesture Engine
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "aux_sensors.h"

#include <math.h>
#include <zephyr/device.h>
#include <zephyr/drivers/sensor.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include "ble_service.h"
#include "config_store.h"
#include "status_leds.h"

LOG_MODULE_REGISTER(aux, LOG_LEVEL_INF);

#define AUX_STACK_SIZE 2048
#define AUX_PRIO       K_PRIO_PREEMPT(4)
#define PROX_TICK_MS   100U
#define HOLD_RESET_MS  5000U
#define WAVE_MIN_MS    150U
#define WAVE_MAX_MS    1500U

static const struct device *const g_hs3003 = DEVICE_DT_GET(DT_NODELABEL(hs3003));
static const struct device *const g_lps22hb = DEVICE_DT_GET(DT_NODELABEL(lps22hb));
static const struct device *const g_bmm150 = DEVICE_DT_GET(DT_NODELABEL(bmm150));
static const struct device *const g_apds = DEVICE_DT_GET(DT_NODELABEL(apds9960));
static const struct device *const g_dietemp = DEVICE_DT_GET(DT_NODELABEL(temp));

static struct aux_cbs g_cbs;
static struct k_spinlock g_snap_lock;
static struct aux_snapshot g_snap;
static atomic_t g_gyro_mdps;

K_THREAD_STACK_DEFINE(aux_stack, AUX_STACK_SIZE);
static struct k_thread g_aux_thread;

static void aux_thread_fn(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	const bool hs_ok = device_is_ready(g_hs3003);
	const bool lps_ok = device_is_ready(g_lps22hb);
	const bool bmm_ok = device_is_ready(g_bmm150);
	const bool apds_ok = device_is_ready(g_apds);
	const bool dt_ok = device_is_ready(g_dietemp);

	uint32_t last_env_ms = 0U;
	bool prox_active = false;
	bool reset_fired = false;
	uint32_t prox_start_ms = 0U;

	struct aux_snapshot cur = {0};

	if (hs_ok) {
		cur.aux_flags |= AUX_FLAG_HS_OK;
	}
	if (lps_ok) {
		cur.aux_flags |= AUX_FLAG_LPS_OK;
	}
	if (bmm_ok) {
		cur.aux_flags |= AUX_FLAG_BMM_OK;
	}
	if (apds_ok) {
		cur.aux_flags |= AUX_FLAG_APDS_OK;
	}

	k_msleep(1500);

	while (1) {
		struct app_config cfg;
		uint32_t now_ms = k_uptime_get_32();
		uint8_t mask;
		uint8_t flags;

		config_store_get(&cfg);
		mask = cfg.sensor_mask;
		flags = cfg.sensor_flags;

		/* Fast proximity tick (100 ms) for responsive wave / 5s hold */
		if (apds_ok && (mask & SENS_BIT_PROX) != 0U) {
			if (sensor_sample_fetch(g_apds) == 0) {
				struct sensor_value prox;

				if (sensor_channel_get(g_apds, SENSOR_CHAN_PROX,
						       &prox) == 0) {
					uint8_t raw = (uint8_t)prox.val1;

					cur.prox_raw = raw;
					if (raw >= cfg.prox_threshold) {
						if (!prox_active) {
							prox_active = true;
							reset_fired = false;
							prox_start_ms = now_ms;
						} else if (!reset_fired &&
							   (flags & SFLAG_PROX_RESET) != 0U &&
							   (now_ms - prox_start_ms) >= HOLD_RESET_MS) {
							reset_fired = true;
							LOG_INF("prox 5s reset");
							if (g_cbs.on_hold_factory_reset != NULL) {
								g_cbs.on_hold_factory_reset();
							}
						}
					} else if (prox_active) {
						uint32_t held = now_ms - prox_start_ms;

						prox_active = false;
						if (!reset_fired &&
						    (flags & SFLAG_GESTURE_BLE_TX) != 0U &&
						    held >= WAVE_MIN_MS &&
						    held <= WAVE_MAX_MS) {
							LOG_INF("wave toggle BLE");
							if (g_cbs.on_wave_toggle_ble != NULL) {
								g_cbs.on_wave_toggle_ble();
							}
						}
					}
				}

				if ((mask & SENS_BIT_LIGHT) != 0U) {
					struct sensor_value lux;

					if (sensor_channel_get(g_apds, SENSOR_CHAN_LIGHT,
							       &lux) == 0) {
						cur.light_lux = (uint16_t)(lux.val1 < 0 ? 0 : lux.val1);
						bool dark = (cur.light_lux < cfg.light_night_lux);

						if (dark) {
							cur.aux_flags |= AUX_FLAG_IS_DARK;
						} else {
							cur.aux_flags &= ~AUX_FLAG_IS_DARK;
						}
						status_leds_set_night_dim(
							dark && ((flags & SFLAG_LED_AUTO_DIM) != 0U));
					}
				}
			}
		}

		/* Configurable slower poll for env / magnetic sensors */
		uint32_t poll_ms = (cfg.aux_poll_ms < 250U) ? 250U : cfg.aux_poll_ms;

		if ((now_ms - last_env_ms) >= poll_ms) {
			last_env_ms = now_ms;

			if ((mask & SENS_BIT_GYRO) != 0U) {
				cur.gyro_rms_dps = (float)atomic_get(&g_gyro_mdps) / 1000.0f;
			} else {
				cur.gyro_rms_dps = 0.0f;
			}

			if (hs_ok && (mask & SENS_BIT_HS3003) != 0U) {
				if (sensor_sample_fetch(g_hs3003) == 0) {
					struct sensor_value tv, hv;

					if (sensor_channel_get(g_hs3003,
							       SENSOR_CHAN_AMBIENT_TEMP,
							       &tv) == 0) {
						cur.temp_c = sensor_value_to_float(&tv);
					}
					if (sensor_channel_get(g_hs3003,
							       SENSOR_CHAN_HUMIDITY,
							       &hv) == 0) {
						cur.humidity_pct = sensor_value_to_float(&hv);
					}
				}
			}

			if (dt_ok && (mask & SENS_BIT_DIETEMP) != 0U) {
				if (sensor_sample_fetch(g_dietemp) == 0) {
					struct sensor_value dtv;

					if (sensor_channel_get(g_dietemp,
							       SENSOR_CHAN_DIE_TEMP,
							       &dtv) == 0) {
						cur.die_temp_c = sensor_value_to_float(&dtv);
					}
				}
			}

			if (lps_ok && (mask & SENS_BIT_LPS22HB) != 0U) {
				if (sensor_sample_fetch(g_lps22hb) == 0) {
					struct sensor_value pv;

					if (sensor_channel_get(g_lps22hb,
							       SENSOR_CHAN_PRESS,
							       &pv) == 0) {
						/* Zephyr reports kPa -> convert to hPa */
						cur.pressure_hpa =
							sensor_value_to_float(&pv) * 10.0f;
					}
				}
			}

			if (bmm_ok && (mask & SENS_BIT_BMM150) != 0U) {
				if (sensor_sample_fetch(g_bmm150) == 0) {
					struct sensor_value mag[3];

					if (sensor_channel_get(g_bmm150,
							       SENSOR_CHAN_MAGN_XYZ,
							       mag) == 0) {
						float mx = sensor_value_to_float(&mag[0]);
						float my = sensor_value_to_float(&mag[1]);
						float mz = sensor_value_to_float(&mag[2]);
						/* Zephyr reports Gauss -> * 100 = uT */
						cur.mag_total_ut =
							sqrtf(mx * mx + my * my + mz * mz) * 100.0f;
					}
				}
			}

			if (cur.temp_c >= (float)cfg.temp_warn_c) {
				cur.aux_flags |= AUX_FLAG_TEMP_WARN;
			} else {
				cur.aux_flags &= ~AUX_FLAG_TEMP_WARN;
			}

			if (ble_service_tx_active()) {
				cur.aux_flags |= AUX_FLAG_BLE_TX_ON;
			} else {
				cur.aux_flags &= ~AUX_FLAG_BLE_TX_ON;
			}

			k_spinlock_key_t key = k_spin_lock(&g_snap_lock);

			g_snap = cur;
			k_spin_unlock(&g_snap_lock, key);

			if (g_cbs.on_snapshot != NULL) {
				g_cbs.on_snapshot(&cur);
			}
		}

		k_msleep(PROX_TICK_MS);
	}
}

int aux_sensors_init(const struct aux_cbs *cbs)
{
	if (cbs != NULL) {
		g_cbs = *cbs;
	}

	k_thread_create(&g_aux_thread, aux_stack,
			K_THREAD_STACK_SIZEOF(aux_stack),
			aux_thread_fn, NULL, NULL, NULL,
			AUX_PRIO, 0, K_NO_WAIT);
	k_thread_name_set(&g_aux_thread, "aux_hub");
	return 0;
}

void aux_sensors_set_gyro_rms(float rms_dps)
{
	atomic_set(&g_gyro_mdps, (atomic_val_t)(rms_dps * 1000.0f));
}

void aux_sensors_get_snapshot(struct aux_snapshot *out)
{
	k_spinlock_key_t key = k_spin_lock(&g_snap_lock);

	*out = g_snap;
	k_spin_unlock(&g_snap_lock, key);
}
