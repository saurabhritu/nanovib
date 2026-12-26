/*
 * Phase 4: Persistent Configuration Store (Zephyr settings + NVS backend)
 *
 * Stores all provisioned node identity, sampling config, alert thresholds,
 * and zero-calibration offsets in the existing 32 KB `storage_partition`
 * (0xf8000 on Arduino Nano 33 BLE Sense Rev 2).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "config_store.h"

#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

LOG_MODULE_REGISTER(cfg, LOG_LEVEL_INF);

#define CFG_SETTINGS_KEY "nanovib/cfg2"

static struct k_mutex g_cfg_mutex;
static struct app_config g_cfg;

static void set_defaults(struct app_config *c)
{
	memset(c, 0, sizeof(*c));
	strncpy(c->node_id, "VX-01-014", sizeof(c->node_id) - 1U);
	strncpy(c->zone, "Zone B", sizeof(c->zone) - 1U);
	c->locked = 0U;
	c->odr_hz = 400U;
	c->fft_size = 128U;
	c->accel_range_g = 4U;
	c->vel_warn_mms = 2.8f;
	c->vel_crit_mms = 7.1f;
	c->peak_freq_min_hz = 10U;
	c->peak_freq_max_hz = 200U;
	c->zero_ax = 0.0f;
	c->zero_ay = 0.0f;
	c->zero_az = 0.0f;
	c->sensor_mask = 0x7FU;
	/* Bit 0: auto-dim, Bit 1: wave BLE toggle. Bit 2 (prox 5s reset) OFF by default
	 * so handling the board won't accidentally wipe Mesh provisioning. */
	c->sensor_flags = 0x03U;
	c->aux_poll_ms = 1000U;
	c->prox_threshold = 120U;
	c->light_night_lux = 25U;
	c->temp_warn_c = 60U;
}

static int cfg_settings_set(const char *name, size_t len,
			    settings_read_cb read_cb, void *cb_arg)
{
	if (strcmp(name, "cfg2") == 0) {
		if (len != sizeof(g_cfg)) {
			return -EINVAL;
		}
		int rc = read_cb(cb_arg, &g_cfg, sizeof(g_cfg));

		return (rc >= 0) ? 0 : rc;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(nanovib_cfg, "nanovib", NULL,
			       cfg_settings_set, NULL, NULL);

int config_store_init(void)
{
	k_mutex_init(&g_cfg_mutex);
	set_defaults(&g_cfg);

	int err = settings_subsys_init();

	if (err) {
		LOG_ERR("settings init %d", err);
	}
	return err;
}

int config_store_load(void)
{
	int err = settings_load();

	if (err) {
		LOG_ERR("settings load %d", err);
		return err;
	}

	k_mutex_lock(&g_cfg_mutex, K_FOREVER);

	/* Guard against corrupted/out-of-range values loaded from flash */
	if (g_cfg.odr_hz != 200U && g_cfg.odr_hz != 400U) {
		g_cfg.odr_hz = 400U;
	}
	if (g_cfg.fft_size != 128U && g_cfg.fft_size != 256U) {
		g_cfg.fft_size = 128U;
	}
	if (g_cfg.accel_range_g != 2U && g_cfg.accel_range_g != 4U &&
	    g_cfg.accel_range_g != 8U && g_cfg.accel_range_g != 16U) {
		g_cfg.accel_range_g = 4U;
	}
	if (g_cfg.vel_crit_mms < g_cfg.vel_warn_mms + 0.2f) {
		g_cfg.vel_warn_mms = 2.8f;
		g_cfg.vel_crit_mms = 7.1f;
	}
	if (g_cfg.aux_poll_ms < 250U) {
		g_cfg.aux_poll_ms = 1000U;
	}
	if (g_cfg.prox_threshold < 20U) {
		g_cfg.prox_threshold = 120U;
	}

	k_mutex_unlock(&g_cfg_mutex);
	return 0;
}

void config_store_get(struct app_config *out)
{
	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	*out = g_cfg;
	k_mutex_unlock(&g_cfg_mutex);
}

int config_store_save(const struct app_config *cfg)
{
	k_mutex_lock(&g_cfg_mutex, K_FOREVER);
	g_cfg = *cfg;
	int err = settings_save_one(CFG_SETTINGS_KEY, &g_cfg, sizeof(g_cfg));

	k_mutex_unlock(&g_cfg_mutex);
	return err;
}

int config_store_reset_defaults(struct app_config *out)
{
	struct app_config def;

	set_defaults(&def);
	int err = config_store_save(&def);

	if (out != NULL) {
		*out = def;
	}
	return err;
}
