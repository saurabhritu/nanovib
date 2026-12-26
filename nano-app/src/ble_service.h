/*
 * Phase 4: Custom 128-bit BLE GATT Vibration Monitoring Service
 *
 * Base UUID: 8a4f0000-7c3d-4e92-b1a5-2f6e9d4c1b00
 *   0001: Primary Service
 *   0002: Device Provisioning (Read, Write Enc)  - 33 B
 *   0003: Sampling Config     (Read, Write Enc)  -  5 B
 *   0004: Alert Thresholds    (Read, Write Enc)  - 12 B
 *   0005: Telemetry Stream    (Read, Notify)     - 34 B
 *   0006: Control Command     (Write Enc)        -  1 B
 *   0007: Spectrum Bins       (Notify)           -  6 + 2*N B (up to 132 B)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_BLE_SERVICE_H_
#define NANO_APP_BLE_SERVICE_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/sys/util.h>

#include "config_store.h"
#include "dsp_pipeline.h"
#include "mesh_protocol.h"

/* Alert flag bits in ble_telemetry_pkt.alert_flags */
#define ALERT_FLAG_WARN      BIT(0)
#define ALERT_FLAG_CRIT      BIT(1)
#define ALERT_FLAG_FREQ_OOB  BIT(2)
#define ALERT_FLAG_HW_FAULT  BIT(3)
#define ALERT_FLAG_SIM_FAULT BIT(4)

/* High-level alert state enum */
#define VIB_STATE_NOMINAL    0U
#define VIB_STATE_WARNING    1U
#define VIB_STATE_CRITICAL   2U

/* Control Command characteristic values */
#define CTRL_CMD_STOP          0U
#define CTRL_CMD_START         1U
#define CTRL_CMD_ZERO_CAL      2U
#define CTRL_CMD_FACTORY_RESET 3U
#define CTRL_CMD_SIM_TOGGLE    4U

struct __packed ble_provisioning_cfg {
	char node_id[16];
	char zone[16];
	uint8_t locked;
};

struct __packed ble_sampling_cfg {
	uint16_t odr_hz;
	uint16_t fft_size;
	uint8_t accel_range_g;
};

struct __packed ble_alert_thresholds {
	float vel_warn_mms;
	float vel_crit_mms;
	uint16_t peak_freq_min_hz;
	uint16_t peak_freq_max_hz;
};

struct __packed ble_telemetry_pkt {
	uint32_t timestamp_ms;
	float rms_vel_mms;
	float peak_freq_hz;
	float peak_amp_mms;
	float crest_factor;
	float band_low_mms;
	float band_mid_mms;
	float band_high_mms;
	uint8_t alert_flags;
	uint8_t state;
};

struct __packed ble_spectrum_pkt {
	uint16_t seq;
	uint16_t odr_hz;
	uint8_t num_bins;
	uint8_t scale_x100_mms;
	uint16_t bins[DSP_SPECTRUM_MAX_BINS];
};

struct __packed ble_sensor_cfg {
	uint8_t sensor_mask;
	uint8_t flags;
	uint16_t aux_poll_ms;
	uint8_t prox_threshold;
	uint16_t light_night_lux;
	uint8_t temp_warn_c;
};

struct __packed ble_aux_telemetry {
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

BUILD_ASSERT(sizeof(struct ble_provisioning_cfg) == 33, "Provisioning size");
BUILD_ASSERT(sizeof(struct ble_sampling_cfg) == 5, "Sampling cfg size");
BUILD_ASSERT(sizeof(struct ble_alert_thresholds) == 12, "Thresholds size");
BUILD_ASSERT(sizeof(struct ble_telemetry_pkt) == 34, "Telemetry pkt size");
BUILD_ASSERT(sizeof(struct ble_spectrum_pkt) == 132, "Spectrum pkt size");
BUILD_ASSERT(sizeof(struct ble_sensor_cfg) == 8, "Sensor cfg size");
BUILD_ASSERT(sizeof(struct ble_aux_telemetry) == 28, "Aux telemetry size");

struct ble_app_cbs {
	int (*on_sampling_cfg)(uint16_t odr_hz, uint16_t fft_size,
			       uint8_t accel_range_g);
	void (*on_control_cmd)(uint8_t cmd);
	void (*on_fleet_cmd)(const nanovib_fleet_cmd_t *cmd);
};

int ble_service_init(const struct ble_app_cbs *cbs);
int ble_service_start_adv(void);
bool ble_service_is_connected(void);
bool ble_service_tx_active(void);
void ble_service_set_tx_enabled(bool enabled);
bool ble_service_spectrum_subscribed(void);
void ble_service_update_telemetry(const struct ble_telemetry_pkt *pkt);
void ble_service_update_aux(const struct ble_aux_telemetry *pkt);
void ble_service_notify_spectrum(uint16_t odr_hz, const uint16_t *bins,
				 uint8_t num_bins);
void ble_service_notify_fleet(void);

#endif /* NANO_APP_BLE_SERVICE_H_ */
