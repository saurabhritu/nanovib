/*
 * Phase 4: Persistent Configuration Store (Zephyr settings + NVS backend)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_CONFIG_STORE_H_
#define NANO_APP_CONFIG_STORE_H_

#include <stdint.h>

struct app_config {
	char node_id[16];
	char zone[16];
	uint8_t locked;
	uint16_t odr_hz;           /* 200 or 400 */
	uint16_t fft_size;         /* 128 or 256 */
	uint8_t accel_range_g;     /* 2, 4, 8, or 16 */
	float vel_warn_mms;        /* ISO 10816 B/C default: 2.8 */
	float vel_crit_mms;        /* ISO 10816 C/D default: 7.1 */
	uint16_t peak_freq_min_hz; /* default: 10 */
	uint16_t peak_freq_max_hz; /* default: 200 */
	float zero_ax;
	float zero_ay;
	float zero_az;
	/* Phase 6: configurable multi-sensor & UX fields */
	uint8_t sensor_mask;       /* BIT0..BIT6 (default 0x7F = all enabled) */
	uint8_t sensor_flags;      /* auto-dim, gesture BLE toggle, prox reset */
	uint16_t aux_poll_ms;      /* 250..60000 ms (default 1000 ms) */
	uint8_t prox_threshold;    /* 20..250 (default 120) */
	uint16_t light_night_lux;  /* default 25 */
	uint8_t temp_warn_c;       /* default 60 */
};

int config_store_init(void);
int config_store_load(void);
void config_store_get(struct app_config *out);
int config_store_save(const struct app_config *cfg);
int config_store_reset_defaults(struct app_config *out);

#endif /* NANO_APP_CONFIG_STORE_H_ */
