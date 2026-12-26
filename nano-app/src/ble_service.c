/*
 * Phase 4: Custom 128-bit BLE GATT Vibration Monitoring Service
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ble_service.h"

#include <string.h>
#include "mesh_service.h"
#include "status_leds.h"
#include <zephyr/bluetooth/bluetooth.h>
#include <zephyr/bluetooth/conn.h>
#include <zephyr/bluetooth/gatt.h>
#include <zephyr/bluetooth/hci.h>
#include <zephyr/bluetooth/uuid.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

LOG_MODULE_REGISTER(ble, LOG_LEVEL_INF);

/* Base UUID: 8a4f0000-7c3d-4e92-b1a5-2f6e9d4c1b00 */
#define BT_UUID_NANOVIB_VAL(id) \
	BT_UUID_128_ENCODE(0x8a4f0000U | (uint32_t)(id), 0x7c3d, 0x4e92, \
			   0xb1a5, 0x2f6e9d4c1b00ULL)

#define BT_UUID_NANOVIB_SVC     BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0001))
#define BT_UUID_NANOVIB_PROV    BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0002))
#define BT_UUID_NANOVIB_SAMPL   BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0003))
#define BT_UUID_NANOVIB_THRESH  BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0004))
#define BT_UUID_NANOVIB_TELEM   BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0005))
#define BT_UUID_NANOVIB_CTRL    BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0006))
#define BT_UUID_NANOVIB_SPEC    BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0007))
#define BT_UUID_NANOVIB_SCFG    BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0008))
#define BT_UUID_NANOVIB_AUX     BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x0009))
#define BT_UUID_NANOVIB_FLEET   BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x000a))
#define BT_UUID_NANOVIB_FCMD    BT_UUID_DECLARE_128(BT_UUID_NANOVIB_VAL(0x000b))

static struct ble_app_cbs g_cbs;
static struct bt_conn *g_conn;
static atomic_t g_tx_enabled = ATOMIC_INIT(1);
static atomic_t g_telem_notify;
static atomic_t g_spec_notify;
static atomic_t g_aux_notify;
static atomic_t g_fleet_notify;
static struct k_spinlock g_telem_lock;
static struct ble_telemetry_pkt g_latest_telem;
static struct ble_aux_telemetry g_latest_aux;
static struct ble_spectrum_pkt g_spec_pkt;
static uint16_t g_spec_seq;

static void start_adv_work_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(g_adv_work, start_adv_work_fn);

static const struct bt_data g_ad[] = {
	BT_DATA_BYTES(BT_DATA_FLAGS, (BT_LE_AD_GENERAL | BT_LE_AD_NO_BREDR)),
	BT_DATA(BT_DATA_NAME_COMPLETE, CONFIG_BT_DEVICE_NAME,
		sizeof(CONFIG_BT_DEVICE_NAME) - 1),
};

static const struct bt_data g_sd[] = {
	BT_DATA_BYTES(BT_DATA_UUID128_ALL, BT_UUID_NANOVIB_VAL(0x0001)),
};

/* --- GATT Read/Write Handlers --- */

static ssize_t read_prov(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			 void *buf, uint16_t len, uint16_t offset)
{
	struct app_config cfg;
	struct ble_provisioning_cfg out;

	config_store_get(&cfg);
	memcpy(out.node_id, cfg.node_id, sizeof(out.node_id));
	memcpy(out.zone, cfg.zone, sizeof(out.zone));
	out.locked = cfg.locked;

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &out, sizeof(out));
}

static ssize_t write_prov(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  const void *buf, uint16_t len, uint16_t offset,
			  uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != sizeof(struct ble_provisioning_cfg)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct app_config cfg;
	struct ble_provisioning_cfg in;

	config_store_get(&cfg);
	if (cfg.locked != 0U) {
		return BT_GATT_ERR(BT_ATT_ERR_WRITE_NOT_PERMITTED);
	}

	memcpy(&in, buf, sizeof(in));
	memcpy(cfg.node_id, in.node_id, sizeof(cfg.node_id));
	cfg.node_id[sizeof(cfg.node_id) - 1U] = '\0';
	memcpy(cfg.zone, in.zone, sizeof(cfg.zone));
	cfg.zone[sizeof(cfg.zone) - 1U] = '\0';
	cfg.locked = (in.locked != 0U) ? 1U : 0U;

	int err = config_store_save(&cfg);

	if (err) {
		return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
	}

	LOG_INF("prov saved (lock=%u)", cfg.locked);
	return len;
}

static ssize_t read_sampling(struct bt_conn *conn,
			     const struct bt_gatt_attr *attr,
			     void *buf, uint16_t len, uint16_t offset)
{
	struct app_config cfg;
	struct ble_sampling_cfg out;

	config_store_get(&cfg);
	out.odr_hz = cfg.odr_hz;
	out.fft_size = cfg.fft_size;
	out.accel_range_g = cfg.accel_range_g;

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &out, sizeof(out));
}

static ssize_t write_sampling(struct bt_conn *conn,
			      const struct bt_gatt_attr *attr,
			      const void *buf, uint16_t len, uint16_t offset,
			      uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != sizeof(struct ble_sampling_cfg)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct ble_sampling_cfg in;

	memcpy(&in, buf, sizeof(in));

	if ((in.odr_hz != 200U && in.odr_hz != 400U) ||
	    (in.fft_size != 128U && in.fft_size != 256U) ||
	    (in.accel_range_g != 2U && in.accel_range_g != 4U &&
	     in.accel_range_g != 8U && in.accel_range_g != 16U)) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}

	if (g_cbs.on_sampling_cfg != NULL) {
		int rc = g_cbs.on_sampling_cfg(in.odr_hz, in.fft_size,
					       in.accel_range_g);
		if (rc < 0) {
			return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
		}
	}

	struct app_config cfg;

	config_store_get(&cfg);
	cfg.odr_hz = in.odr_hz;
	cfg.fft_size = in.fft_size;
	cfg.accel_range_g = in.accel_range_g;
	if (config_store_save(&cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
	}

	LOG_INF("cfg %uHz %upt %ug", in.odr_hz, in.fft_size, in.accel_range_g);
	return len;
}

static ssize_t read_thresholds(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr,
			       void *buf, uint16_t len, uint16_t offset)
{
	struct app_config cfg;
	struct ble_alert_thresholds out;

	config_store_get(&cfg);
	out.vel_warn_mms = cfg.vel_warn_mms;
	out.vel_crit_mms = cfg.vel_crit_mms;
	out.peak_freq_min_hz = cfg.peak_freq_min_hz;
	out.peak_freq_max_hz = cfg.peak_freq_max_hz;

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &out, sizeof(out));
}

static ssize_t write_thresholds(struct bt_conn *conn,
				const struct bt_gatt_attr *attr,
				const void *buf, uint16_t len, uint16_t offset,
				uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != sizeof(struct ble_alert_thresholds)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct ble_alert_thresholds in;

	memcpy(&in, buf, sizeof(in));

	if (in.vel_warn_mms < 0.1f || in.vel_crit_mms < in.vel_warn_mms + 0.2f ||
	    in.vel_crit_mms > 100.0f || in.peak_freq_max_hz < in.peak_freq_min_hz) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}

	struct app_config cfg;

	config_store_get(&cfg);
	cfg.vel_warn_mms = in.vel_warn_mms;
	cfg.vel_crit_mms = in.vel_crit_mms;
	cfg.peak_freq_min_hz = in.peak_freq_min_hz;
	cfg.peak_freq_max_hz = in.peak_freq_max_hz;
	if (config_store_save(&cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
	}

	LOG_INF("thr w=%.1f c=%.1f", (double)in.vel_warn_mms,
		(double)in.vel_crit_mms);
	return len;
}

static ssize_t read_telem(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  void *buf, uint16_t len, uint16_t offset)
{
	struct ble_telemetry_pkt snap;
	k_spinlock_key_t key = k_spin_lock(&g_telem_lock);

	snap = g_latest_telem;
	k_spin_unlock(&g_telem_lock, key);

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &snap, sizeof(snap));
}

static ssize_t write_ctrl(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  const void *buf, uint16_t len, uint16_t offset,
			  uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != 1U) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	uint8_t cmd = ((const uint8_t *)buf)[0];

	if (cmd > CTRL_CMD_SIM_TOGGLE) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}

	LOG_INF("ctrl cmd=%u", cmd);
	if (g_cbs.on_control_cmd != NULL) {
		g_cbs.on_control_cmd(cmd);
	}
	return len;
}

static void telem_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	bool on = (value == BT_GATT_CCC_NOTIFY);

	atomic_set(&g_telem_notify, on ? 1 : 0);
	LOG_INF("telem ntf=%u", on ? 1U : 0U);
}

static void spec_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	bool on = (value == BT_GATT_CCC_NOTIFY);

	atomic_set(&g_spec_notify, on ? 1 : 0);
	LOG_INF("spec ntf=%u", on ? 1U : 0U);
}

static void aux_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	bool on = (value == BT_GATT_CCC_NOTIFY);

	atomic_set(&g_aux_notify, on ? 1 : 0);
	LOG_INF("aux ntf=%u", on ? 1U : 0U);
}

static ssize_t read_sensor_cfg(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr,
			       void *buf, uint16_t len, uint16_t offset)
{
	struct app_config cfg;
	struct ble_sensor_cfg out;

	config_store_get(&cfg);
	out.sensor_mask = cfg.sensor_mask;
	out.flags = cfg.sensor_flags;
	out.aux_poll_ms = cfg.aux_poll_ms;
	out.prox_threshold = cfg.prox_threshold;
	out.light_night_lux = cfg.light_night_lux;
	out.temp_warn_c = cfg.temp_warn_c;

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &out, sizeof(out));
}

static ssize_t write_sensor_cfg(struct bt_conn *conn,
				const struct bt_gatt_attr *attr,
				const void *buf, uint16_t len, uint16_t offset,
				uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len != sizeof(struct ble_sensor_cfg)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	struct ble_sensor_cfg in;
	struct app_config cfg;

	memcpy(&in, buf, sizeof(in));
	if (in.aux_poll_ms < 250U || in.prox_threshold < 20U) {
		return BT_GATT_ERR(BT_ATT_ERR_VALUE_NOT_ALLOWED);
	}

	config_store_get(&cfg);
	cfg.sensor_mask = in.sensor_mask;
	cfg.sensor_flags = in.flags;
	cfg.aux_poll_ms = in.aux_poll_ms;
	cfg.prox_threshold = in.prox_threshold;
	cfg.light_night_lux = in.light_night_lux;
	cfg.temp_warn_c = in.temp_warn_c;
	if (config_store_save(&cfg) < 0) {
		return BT_GATT_ERR(BT_ATT_ERR_UNLIKELY);
	}

	LOG_INF("scfg m=0x%x p=%ums", in.sensor_mask, in.aux_poll_ms);
	return len;
}

static ssize_t read_aux(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			void *buf, uint16_t len, uint16_t offset)
{
	struct ble_aux_telemetry snap;
	k_spinlock_key_t key = k_spin_lock(&g_telem_lock);

	snap = g_latest_aux;
	k_spin_unlock(&g_telem_lock, key);

	return bt_gatt_attr_read(conn, attr, buf, len, offset,
				 &snap, sizeof(snap));
}

static void fleet_ccc_changed(const struct bt_gatt_attr *attr, uint16_t value)
{
	ARG_UNUSED(attr);
	bool on = (value == BT_GATT_CCC_NOTIFY);

	atomic_set(&g_fleet_notify, on ? 1 : 0);
	LOG_INF("fleet ntf=%u", on ? 1U : 0U);
	if (on) {
		ble_service_notify_fleet();
	}
}

static ssize_t read_fleet(struct bt_conn *conn, const struct bt_gatt_attr *attr,
			  void *buf, uint16_t len, uint16_t offset)
{
	nanovib_fleet_pkt_t pkt;
	uint16_t pkt_len = mesh_service_build_fleet_pkt(&pkt);

	return bt_gatt_attr_read(conn, attr, buf, len, offset, &pkt, pkt_len);
}

static ssize_t write_fleet_cmd(struct bt_conn *conn,
			       const struct bt_gatt_attr *attr,
			       const void *buf, uint16_t len, uint16_t offset,
			       uint8_t flags)
{
	ARG_UNUSED(conn);
	ARG_UNUSED(attr);
	ARG_UNUSED(flags);

	if (offset != 0U || len < sizeof(nanovib_fleet_cmd_t)) {
		return BT_GATT_ERR(BT_ATT_ERR_INVALID_ATTRIBUTE_LEN);
	}

	nanovib_fleet_cmd_t cmd;

	memcpy(&cmd, buf, sizeof(cmd));
	if (g_cbs.on_fleet_cmd != NULL) {
		g_cbs.on_fleet_cmd(&cmd);
	}
	return len;
}

BT_GATT_SERVICE_DEFINE(nanovib_svc,
	BT_GATT_PRIMARY_SERVICE(BT_UUID_NANOVIB_SVC),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_PROV,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ_ENCRYPT |
			       BT_GATT_PERM_WRITE_ENCRYPT,
			       read_prov, write_prov, NULL),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_SAMPL,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ_ENCRYPT |
			       BT_GATT_PERM_WRITE_ENCRYPT,
			       read_sampling, write_sampling, NULL),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_THRESH,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ_ENCRYPT |
			       BT_GATT_PERM_WRITE_ENCRYPT,
			       read_thresholds, write_thresholds, NULL),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_TELEM,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_READ,
			       read_telem, NULL, NULL),
	BT_GATT_CCC(telem_ccc_changed,
		    BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_CTRL,
			       BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_WRITE_ENCRYPT,
			       NULL, write_ctrl, NULL),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_SPEC,
			       BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_NONE,
			       NULL, NULL, NULL),
	BT_GATT_CCC(spec_ccc_changed,
		    BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_SCFG,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_READ_ENCRYPT |
			       BT_GATT_PERM_WRITE_ENCRYPT,
			       read_sensor_cfg, write_sensor_cfg, NULL),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_AUX,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_READ,
			       read_aux, NULL, NULL),
	BT_GATT_CCC(aux_ccc_changed,
		    BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_FLEET,
			       BT_GATT_CHRC_READ | BT_GATT_CHRC_NOTIFY,
			       BT_GATT_PERM_READ,
			       read_fleet, NULL, NULL),
	BT_GATT_CCC(fleet_ccc_changed,
		    BT_GATT_PERM_READ | BT_GATT_PERM_WRITE),

	BT_GATT_CHARACTERISTIC(BT_UUID_NANOVIB_FCMD,
			       BT_GATT_CHRC_WRITE,
			       BT_GATT_PERM_WRITE,
			       NULL, write_fleet_cmd, NULL),
);

/* --- Connection & Advertising --- */

static void start_adv_work_fn(struct k_work *work)
{
	ARG_UNUSED(work);

	if (atomic_get(&g_tx_enabled) == 0) {
		status_leds_set_ble(LED_BLE_OFF);
		return;
	}

	int err = bt_le_adv_start(BT_LE_ADV_CONN_FAST_1,
				  g_ad, ARRAY_SIZE(g_ad),
				  g_sd, ARRAY_SIZE(g_sd));

	if (err == 0 || err == -EALREADY) {
		status_leds_set_ble(LED_BLE_ADVERTISING);
		if (err == 0) {
			LOG_INF("BLE adv ok");
		}
	} else {
		LOG_ERR("adv start %d", err);
	}
}

static void on_connected(struct bt_conn *conn, uint8_t err)
{
	if (err) {
		LOG_ERR("conn err %u", err);
		k_work_schedule(&g_adv_work, K_MSEC(100));
		return;
	}

	if (g_conn != NULL) {
		LOG_INF("BLE 2nd conn");
		return;
	}

	g_conn = bt_conn_ref(conn);
	/* Keep restored bonded CCCDs; bt_gatt_get_mtu() guards prevent oversized
	 * notifies on un-negotiated links (e.g. nRF Mesh PB-GATT / Proxy). */
	status_leds_set_ble(LED_BLE_CONNECTED);
	LOG_INF("BLE connected");

	int phy_err = bt_conn_le_phy_update(conn, BT_CONN_LE_PHY_PARAM_2M);

	if (phy_err) {
		LOG_WRN("2M PHY err %d", phy_err);
	}
}

static void on_disconnected(struct bt_conn *conn, uint8_t reason)
{
	LOG_INF("BLE disc r=%u", reason);

	if (g_conn == conn) {
		atomic_set(&g_telem_notify, 0);
		atomic_set(&g_spec_notify, 0);
		atomic_set(&g_aux_notify, 0);
		atomic_set(&g_fleet_notify, 0);
		bt_conn_unref(g_conn);
		g_conn = NULL;
	} else {
		return;
	}

	if (atomic_get(&g_tx_enabled) != 0) {
		status_leds_set_ble(LED_BLE_ADVERTISING);
		k_work_schedule(&g_adv_work, K_MSEC(150));
	} else {
		status_leds_set_ble(LED_BLE_OFF);
	}
}

static void on_le_phy_updated(struct bt_conn *conn,
			      struct bt_conn_le_phy_info *param)
{
	ARG_UNUSED(conn);
	LOG_INF("PHY tx=%u rx=%u", param->tx_phy, param->rx_phy);
}

static void on_security_changed(struct bt_conn *conn, bt_security_t level,
				enum bt_security_err err)
{
	ARG_UNUSED(conn);
	LOG_INF("SMP lvl=%u err=%d", (uint8_t)level, (int)err);
}

BT_CONN_CB_DEFINE(nanovib_conn_cb) = {
	.connected = on_connected,
	.disconnected = on_disconnected,
	.le_phy_updated = on_le_phy_updated,
	.security_changed = on_security_changed,
};

/* --- Public API --- */

int ble_service_init(const struct ble_app_cbs *cbs)
{
	if (cbs != NULL) {
		g_cbs = *cbs;
	}

	int err = bt_enable(NULL);

	if (err) {
		LOG_ERR("bt_enable %d", err);
		return err;
	}

	LOG_INF("BLE init ok");
	return 0;
}

int ble_service_start_adv(void)
{
	if (atomic_get(&g_tx_enabled) == 0) {
		status_leds_set_ble(LED_BLE_OFF);
		return 0;
	}

	return k_work_schedule(&g_adv_work, K_NO_WAIT);
}

bool ble_service_is_connected(void)
{
	return (g_conn != NULL);
}

bool ble_service_tx_active(void)
{
	return (atomic_get(&g_tx_enabled) != 0);
}

void ble_service_set_tx_enabled(bool enabled)
{
	atomic_set(&g_tx_enabled, enabled ? 1 : 0);

	if (enabled) {
		if (g_conn == NULL) {
			k_work_schedule(&g_adv_work, K_NO_WAIT);
		}
		LOG_INF("BLE TX ON");
	} else {
		(void)bt_le_adv_stop();
		if (g_conn != NULL) {
			(void)bt_conn_disconnect(g_conn,
						 BT_HCI_ERR_REMOTE_USER_TERM_CONN);
		}
		status_leds_set_ble(LED_BLE_OFF);
		LOG_INF("BLE TX OFF");
	}
}

bool ble_service_spectrum_subscribed(void)
{
	return (g_conn != NULL) && (atomic_get(&g_spec_notify) != 0);
}

void ble_service_update_aux(const struct ble_aux_telemetry *pkt)
{
	k_spinlock_key_t key = k_spin_lock(&g_telem_lock);

	g_latest_aux = *pkt;
	k_spin_unlock(&g_telem_lock, key);

	if (g_conn == NULL || atomic_get(&g_aux_notify) == 0) {
		return;
	}
	if (bt_gatt_get_mtu(g_conn) < (sizeof(*pkt) + 3U)) {
		return;
	}

	const struct bt_gatt_attr *attr = bt_gatt_find_by_uuid(
		nanovib_svc.attrs, nanovib_svc.attr_count,
		BT_UUID_NANOVIB_AUX);

	if (attr != NULL) {
		(void)bt_gatt_notify(g_conn, attr, pkt, sizeof(*pkt));
	}
}

void ble_service_update_telemetry(const struct ble_telemetry_pkt *pkt)
{
	k_spinlock_key_t key = k_spin_lock(&g_telem_lock);

	g_latest_telem = *pkt;
	k_spin_unlock(&g_telem_lock, key);

	if (g_conn == NULL || atomic_get(&g_telem_notify) == 0) {
		return;
	}
	if (bt_gatt_get_mtu(g_conn) < (sizeof(*pkt) + 3U)) {
		return;
	}

	const struct bt_gatt_attr *attr = bt_gatt_find_by_uuid(
		nanovib_svc.attrs, nanovib_svc.attr_count,
		BT_UUID_NANOVIB_TELEM);

	if (attr != NULL) {
		(void)bt_gatt_notify(g_conn, attr, pkt, sizeof(*pkt));
	}
}

void ble_service_notify_spectrum(uint16_t odr_hz, const uint16_t *bins,
				 uint8_t num_bins)
{
	if (g_conn == NULL || atomic_get(&g_spec_notify) == 0) {
		return;
	}

	if (num_bins > DSP_SPECTRUM_MAX_BINS) {
		num_bins = DSP_SPECTRUM_MAX_BINS;
	}

	uint16_t pkt_len = (uint16_t)(6U + (num_bins * 2U));

	if (bt_gatt_get_mtu(g_conn) < (pkt_len + 3U)) {
		return;
	}

	g_spec_pkt.seq = ++g_spec_seq;
	g_spec_pkt.odr_hz = odr_hz;
	g_spec_pkt.num_bins = num_bins;
	g_spec_pkt.scale_x100_mms = 1U;
	memcpy(g_spec_pkt.bins, bins, (size_t)num_bins * sizeof(uint16_t));

	const struct bt_gatt_attr *attr = bt_gatt_find_by_uuid(
		nanovib_svc.attrs, nanovib_svc.attr_count,
		BT_UUID_NANOVIB_SPEC);

	if (attr != NULL) {
		(void)bt_gatt_notify(g_conn, attr, &g_spec_pkt, pkt_len);
	}
}

void ble_service_notify_fleet(void)
{
	if (g_conn == NULL || atomic_get(&g_fleet_notify) == 0) {
		return;
	}

	nanovib_fleet_pkt_t pkt;
	uint16_t pkt_len = mesh_service_build_fleet_pkt(&pkt);

	if (bt_gatt_get_mtu(g_conn) < (pkt_len + 3U)) {
		return;
	}

	const struct bt_gatt_attr *attr = bt_gatt_find_by_uuid(
		nanovib_svc.attrs, nanovib_svc.attr_count,
		BT_UUID_NANOVIB_FLEET);

	if (attr != NULL) {
		(void)bt_gatt_notify(g_conn, attr, &pkt, pkt_len);
	}
}
