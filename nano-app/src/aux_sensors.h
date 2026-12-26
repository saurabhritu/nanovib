/*
 * Phase 6: Configurable Onboard Multi-Sensor Hub & Hands-Free Gesture Engine
 *
 * Polls auxiliary sensors on a low-priority K_PRIO_PREEMPT(4) thread so the
 * 400 Hz IMU acquisition & DSP pipeline are never starved.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_AUX_SENSORS_H_
#define NANO_APP_AUX_SENSORS_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/sys/util.h>

/* sensor_mask bits */
#define SENS_BIT_GYRO    BIT(0)
#define SENS_BIT_HS3003  BIT(1)
#define SENS_BIT_DIETEMP BIT(2)
#define SENS_BIT_LPS22HB BIT(3)
#define SENS_BIT_BMM150  BIT(4)
#define SENS_BIT_LIGHT   BIT(5)
#define SENS_BIT_PROX    BIT(6)
#define SENS_MASK_ALL    0x7FU

/* sensor cfg flags */
#define SFLAG_LED_AUTO_DIM   BIT(0)
#define SFLAG_GESTURE_BLE_TX BIT(1)
#define SFLAG_PROX_RESET     BIT(2)
#define SFLAG_DEFAULT        0x07U

/* aux_flags bits in BLE Aux Telemetry */
#define AUX_FLAG_IS_DARK     BIT(0)
#define AUX_FLAG_TEMP_WARN   BIT(1)
#define AUX_FLAG_BLE_TX_ON   BIT(2)
#define AUX_FLAG_BMM_OK      BIT(3)
#define AUX_FLAG_HS_OK       BIT(4)
#define AUX_FLAG_LPS_OK      BIT(5)
#define AUX_FLAG_APDS_OK     BIT(6)

struct aux_snapshot {
	float gyro_rms_dps;
	float temp_c;
	float humidity_pct;
	float die_temp_c;
	float pressure_hpa;
	float mag_total_ut;
	uint16_t light_lux;
	uint8_t prox_raw;
	uint8_t aux_flags;
};

struct aux_cbs {
	void (*on_wave_toggle_ble)(void);
	void (*on_hold_factory_reset)(void);
	void (*on_snapshot)(const struct aux_snapshot *snap);
};

int aux_sensors_init(const struct aux_cbs *cbs);
void aux_sensors_set_gyro_rms(float rms_dps);
void aux_sensors_get_snapshot(struct aux_snapshot *out);

#endif /* NANO_APP_AUX_SENSORS_H_ */
