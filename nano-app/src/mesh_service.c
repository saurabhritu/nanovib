/*
 * Phase 7/8: Zephyr BLE Mesh Vendor Model Service + GATT Fleet Cache
 *
 * Shares CID 0xFFFF, Vendor Model 0x0001, Group 0xC001, 11-byte unsegmented
 * HEALTH_STATUS payload, AND 000A/000B GATT Fleet Bridge contract with ESP-IDF
 * v6.0 on Seeed XIAO ESP32S3 (`nano-s3`).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "mesh_service.h"

#include <string.h>
#include <zephyr/bluetooth/mesh.h>
#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

LOG_MODULE_REGISTER(mesh, LOG_LEVEL_INF);

#define OP_HEALTH_STATUS BT_MESH_MODEL_OP_3(NANOVIB_OP_ID_HEALTH_STATUS, NANOVIB_MESH_CID)
#define OP_HEALTH_GET    BT_MESH_MODEL_OP_3(NANOVIB_OP_ID_HEALTH_GET,    NANOVIB_MESH_CID)
#define OP_SET_THRESH    BT_MESH_MODEL_OP_3(NANOVIB_OP_ID_SET_THRESH,    NANOVIB_MESH_CID)

struct fleet_slot {
	bool used;
	uint16_t addr;
	uint8_t last_seq;
	uint32_t rx_count;
	uint32_t seq_gaps;
	int8_t rssi;
	uint32_t last_seen_ms;
	nanovib_mesh_health_t health;
};

static struct mesh_app_cbs g_cbs;
static uint8_t g_dev_uuid[16];
static uint8_t g_seq;
static uint16_t g_bound_net_idx;
static uint16_t g_bound_app_idx = BT_MESH_KEY_UNUSED;
static bool g_prov_active;

static struct k_spinlock g_fleet_lock;
static struct fleet_slot g_fleet[NANOVIB_FLEET_GATT_MAX_NODES];

static void fleet_upsert(uint16_t src_addr, int8_t rssi,
			 const nanovib_mesh_health_t *h)
{
	uint32_t now_ms = k_uptime_get_32();
	k_spinlock_key_t key = k_spin_lock(&g_fleet_lock);
	int slot = -1;
	int free_slot = -1;

	for (int i = 0; i < (int)NANOVIB_FLEET_GATT_MAX_NODES; i++) {
		if (g_fleet[i].used && g_fleet[i].addr == src_addr) {
			slot = i;
			break;
		}
		if (!g_fleet[i].used && free_slot < 0) {
			free_slot = i;
		}
	}

	if (slot < 0) {
		slot = (free_slot >= 0) ? free_slot : 0;
		memset(&g_fleet[slot], 0, sizeof(g_fleet[slot]));
		g_fleet[slot].used = true;
		g_fleet[slot].addr = src_addr;
	} else {
		uint8_t delta = (uint8_t)(h->seq - g_fleet[slot].last_seq);

		if (delta > 1U && delta < 128U) {
			g_fleet[slot].seq_gaps += (uint32_t)(delta - 1U);
		}
	}

	g_fleet[slot].last_seq = h->seq;
	g_fleet[slot].rx_count++;
	g_fleet[slot].rssi = rssi;
	g_fleet[slot].last_seen_ms = now_ms;
	g_fleet[slot].health = *h;

	k_spin_unlock(&g_fleet_lock, key);

	if (g_cbs.on_fleet_updated != NULL) {
		g_cbs.on_fleet_updated();
	}
}

/* --- Vendor Model Handlers --- */

static int handle_health_status(const struct bt_mesh_model *model,
				struct bt_mesh_msg_ctx *ctx,
				struct net_buf_simple *buf)
{
	ARG_UNUSED(model);
	if (buf->len < sizeof(nanovib_mesh_health_t)) {
		return -EINVAL;
	}

	nanovib_mesh_health_t h;

	memcpy(&h, net_buf_simple_pull_mem(buf, sizeof(h)), sizeof(h));
	fleet_upsert(ctx->addr, ctx->recv_rssi, &h);
	LOG_INF("rx 0x%04x v=%.2f s=%u q=%u",
		ctx->addr, (double)h.rms_vel_x100 / 100.0,
		NANOVIB_SF_STATE(h.state_flags), h.seq);
	return 0;
}

static int handle_health_get(const struct bt_mesh_model *model,
			     struct bt_mesh_msg_ctx *ctx,
			     struct net_buf_simple *buf)
{
	ARG_UNUSED(model);
	ARG_UNUSED(buf);
	LOG_INF("HEALTH_GET 0x%04x", ctx->addr);
	if (g_cbs.on_health_get != NULL) {
		g_cbs.on_health_get();
	}
	return 0;
}

static int handle_set_thresh(const struct bt_mesh_model *model,
			     struct bt_mesh_msg_ctx *ctx,
			     struct net_buf_simple *buf)
{
	ARG_UNUSED(model);
	if (buf->len < sizeof(nanovib_mesh_thresh_t)) {
		return -EINVAL;
	}

	nanovib_mesh_thresh_t t;

	memcpy(&t, net_buf_simple_pull_mem(buf, sizeof(t)), sizeof(t));
	LOG_INF("THR 0x%04x %.2f/%.2f",
		ctx->addr,
		(double)t.warn_x100 / 100.0,
		(double)t.crit_x100 / 100.0);
	if (g_cbs.on_set_thresh != NULL) {
		g_cbs.on_set_thresh(t.warn_x100, t.crit_x100);
	}
	return 0;
}

static const struct bt_mesh_model_op g_vnd_ops[] = {
	{ OP_HEALTH_STATUS, BT_MESH_LEN_MIN(sizeof(nanovib_mesh_health_t)), handle_health_status },
	{ OP_HEALTH_GET,    BT_MESH_LEN_EXACT(0),                          handle_health_get },
	{ OP_SET_THRESH,    BT_MESH_LEN_MIN(sizeof(nanovib_mesh_thresh_t)), handle_set_thresh },
	BT_MESH_MODEL_OP_END,
};

BT_MESH_MODEL_PUB_DEFINE(g_vnd_pub, NULL, 3 + sizeof(nanovib_mesh_health_t));

BT_MESH_HEALTH_PUB_DEFINE(g_health_pub, 0);

static struct bt_mesh_health_srv g_health_srv;
static struct bt_mesh_cfg_cli g_cfg_cli;

static struct bt_mesh_model g_sig_models[] = {
	BT_MESH_MODEL_CFG_SRV,
	BT_MESH_MODEL_CFG_CLI(&g_cfg_cli),
	BT_MESH_MODEL_HEALTH_SRV(&g_health_srv, &g_health_pub),
};

static struct bt_mesh_model g_vnd_models[] = {
	BT_MESH_MODEL_VND(NANOVIB_MESH_CID, NANOVIB_VND_MODEL_ID_SERVER,
			  g_vnd_ops, &g_vnd_pub, NULL),
};

static struct bt_mesh_elem g_elements[] = {
	BT_MESH_ELEM(0, g_sig_models, g_vnd_models),
};

static const struct bt_mesh_comp g_comp = {
	.cid = NANOVIB_MESH_CID,
	.elem = g_elements,
	.elem_count = ARRAY_SIZE(g_elements),
};

/* --- Provisioning Callbacks --- */

static void ensure_group_sub(void)
{
	struct bt_mesh_model *vnd = &g_vnd_models[0];

	for (int i = 0; i < (int)vnd->groups_cnt; i++) {
		if (vnd->groups[i] == NANOVIB_DEFAULT_GROUP_ADDR) {
			return;
		}
	}
	for (int i = 0; i < (int)vnd->groups_cnt; i++) {
		if (vnd->groups[i] == BT_MESH_ADDR_UNASSIGNED) {
			vnd->groups[i] = NANOVIB_DEFAULT_GROUP_ADDR;
			LOG_INF("Auto-sub 0x%04x", NANOVIB_DEFAULT_GROUP_ADDR);
			return;
		}
	}
}

static void prov_complete(uint16_t net_idx, uint16_t addr)
{
	g_bound_net_idx = net_idx;
	g_prov_active = true;
	ensure_group_sub();
	LOG_INF("Mesh prov 0x%04x", addr);
}

static void prov_reset(void)
{
	g_prov_active = false;
	g_bound_app_idx = BT_MESH_KEY_UNUSED;
	(void)bt_mesh_prov_enable(BT_MESH_PROV_ADV | BT_MESH_PROV_GATT);
	LOG_WRN("Mesh reset");
}

static const struct bt_mesh_prov g_prov = {
	.uuid = g_dev_uuid,
	.complete = prov_complete,
	.reset = prov_reset,
};

static uint16_t self_unicast_addr(void)
{
	return (bt_mesh_is_provisioned() && g_elements[0].rt != NULL)
		? g_elements[0].rt->addr : 0x0001U;
}

static uint16_t resolve_app_idx(void)
{
	struct bt_mesh_model *vnd = &g_vnd_models[0];

	if (g_bound_app_idx != BT_MESH_KEY_UNUSED) {
		return g_bound_app_idx;
	}
	if (vnd->keys[0] != BT_MESH_KEY_UNUSED) {
		g_bound_app_idx = vnd->keys[0];
		return g_bound_app_idx;
	}
	return BT_MESH_KEY_UNUSED;
}

/* --- Public API --- */

int mesh_service_init(const struct mesh_app_cbs *cbs)
{
	if (cbs != NULL) {
		g_cbs = *cbs;
	}

	memset(g_dev_uuid, 0, sizeof(g_dev_uuid));
	g_dev_uuid[0] = 'N';
	g_dev_uuid[1] = 'V';
	(void)hwinfo_get_device_id(&g_dev_uuid[2], 8);

	int err = bt_mesh_init(&g_prov, &g_comp);

	if (err) {
		LOG_ERR("mesh_init %d", err);
		return err;
	}

	return 0;
}

int mesh_service_start(void)
{
	if (!bt_mesh_is_provisioned()) {
		int err = bt_mesh_prov_enable(BT_MESH_PROV_ADV | BT_MESH_PROV_GATT);

		if (err) {
			LOG_ERR("prov_enable %d", err);
			return err;
		}
		LOG_INF("Mesh awaiting prov");
	} else {
		g_prov_active = true;
		ensure_group_sub();
		LOG_INF("Mesh loaded from NVS");
	}

	return 0;
}

bool mesh_service_is_provisioned(void)
{
	return bt_mesh_is_provisioned();
}

void mesh_service_reset(void)
{
	k_spinlock_key_t key = k_spin_lock(&g_fleet_lock);

	memset(g_fleet, 0, sizeof(g_fleet));
	k_spin_unlock(&g_fleet_lock, key);
	g_bound_app_idx = BT_MESH_KEY_UNUSED;
	g_prov_active = false;
	bt_mesh_reset();
	LOG_WRN("Mesh reset requested");
}

void mesh_service_publish_health(float rms_vel_mms, float peak_freq_hz,
				 float temp_c, uint8_t state,
				 uint8_t alert_flags, uint16_t light_lux)
{
	float v_scaled = rms_vel_mms * 100.0f;
	float f_scaled = peak_freq_hz * 10.0f;
	float l_pct = (float)light_lux * 0.25f;

	if (v_scaled < 0.0f) {
		v_scaled = 0.0f;
	}
	if (v_scaled > 65535.0f) {
		v_scaled = 65535.0f;
	}
	if (f_scaled < 0.0f) {
		f_scaled = 0.0f;
	}
	if (f_scaled > 65535.0f) {
		f_scaled = 65535.0f;
	}
	if (l_pct > 100.0f) {
		l_pct = 100.0f;
	}

	nanovib_mesh_health_t h = {
		.rms_vel_x100 = (uint16_t)(v_scaled + 0.5f),
		.peak_freq_x10 = (uint16_t)(f_scaled + 0.5f),
		.temp_c = (int8_t)((temp_c < -128.0f) ? -128 :
				   (temp_c > 127.0f) ? 127 : (int)temp_c),
		.state_flags = NANOVIB_SF_PACK(state, alert_flags,
					       (light_lux < 25U) ? 1U : 0U),
		.light_pct = (uint8_t)l_pct,
		.seq = ++g_seq,
	};

	uint16_t self_addr = self_unicast_addr();

	fleet_upsert(self_addr, 0, &h);

	if (!bt_mesh_is_provisioned()) {
		return;
	}

	uint16_t app_idx = resolve_app_idx();

	if (app_idx == BT_MESH_KEY_UNUSED) {
		LOG_INF("mtx skip: no appkey (a=0x%04x)", self_addr);
		return;
	}

	struct bt_mesh_model *vnd = &g_vnd_models[0];
	uint16_t dst = (vnd->pub != NULL && vnd->pub->addr != BT_MESH_ADDR_UNASSIGNED)
		? vnd->pub->addr : NANOVIB_DEFAULT_GROUP_ADDR;

	struct bt_mesh_msg_ctx ctx = {
		.net_idx = g_bound_net_idx,
		.app_idx = app_idx,
		.addr = dst,
		.send_ttl = BT_MESH_TTL_DEFAULT,
	};

	BT_MESH_MODEL_BUF_DEFINE(msg, OP_HEALTH_STATUS, sizeof(h));
	bt_mesh_model_msg_init(&msg, OP_HEALTH_STATUS);
	net_buf_simple_add_mem(&msg, &h, sizeof(h));

	int err = bt_mesh_model_send(vnd, &ctx, &msg, NULL, NULL);

	LOG_INF("mtx a=%x k=%x d=%x g=%x q=%u e=%d",
		self_addr, app_idx, dst, vnd->groups[0], h.seq, err);
}

uint16_t mesh_service_build_fleet_pkt(nanovib_fleet_pkt_t *out)
{
	uint32_t now_ms = k_uptime_get_32();
	uint32_t gaps_total = 0U;
	uint8_t n = 0U;

	memset(out, 0, sizeof(*out));
	k_spinlock_key_t key = k_spin_lock(&g_fleet_lock);

	for (int i = 0; i < (int)NANOVIB_FLEET_GATT_MAX_NODES; i++) {
		if (!g_fleet[i].used) {
			continue;
		}
		uint32_t age_s = (now_ms - g_fleet[i].last_seen_ms) / 1000U;

		if (age_s > 255U) {
			age_s = 255U;
		}
		gaps_total += g_fleet[i].seq_gaps;

		nanovib_fleet_entry_t *e = &out->entries[n++];

		e->addr = g_fleet[i].addr;
		e->rms_vel_x100 = g_fleet[i].health.rms_vel_x100;
		e->peak_freq_x10 = g_fleet[i].health.peak_freq_x10;
		e->temp_c = g_fleet[i].health.temp_c;
		e->state = NANOVIB_SF_STATE(g_fleet[i].health.state_flags);
		e->alert_flags = NANOVIB_SF_FLAGS(g_fleet[i].health.state_flags);
		e->light_pct = g_fleet[i].health.light_pct;
		e->rssi = g_fleet[i].rssi;
		e->age_s = (uint8_t)age_s;
		e->seq = g_fleet[i].last_seq;
		e->rx_count = (g_fleet[i].rx_count > 65535U)
			? 65535U : (uint16_t)g_fleet[i].rx_count;
	}

	k_spin_unlock(&g_fleet_lock, key);
	out->count = n;
	out->seq_gaps_total = (gaps_total > 255U) ? 255U : (uint8_t)gaps_total;
	return (uint16_t)(2U + (uint16_t)n * sizeof(nanovib_fleet_entry_t));
}

int mesh_service_send_health_get(uint16_t target_addr)
{
	uint16_t dst = (target_addr == 0U) ? NANOVIB_DEFAULT_GROUP_ADDR : target_addr;

	if (dst == NANOVIB_DEFAULT_GROUP_ADDR ||
	    (bt_mesh_is_provisioned() && dst == self_unicast_addr())) {
		if (g_cbs.on_health_get != NULL) {
			g_cbs.on_health_get();
		}
	}

	if (!bt_mesh_is_provisioned()) {
		return -ENOTCONN;
	}

	uint16_t app_idx = resolve_app_idx();

	if (app_idx == BT_MESH_KEY_UNUSED) {
		return -EACCES;
	}

	struct bt_mesh_msg_ctx ctx = {
		.net_idx = g_bound_net_idx,
		.app_idx = app_idx,
		.addr = dst,
		.send_ttl = BT_MESH_TTL_DEFAULT,
	};

	BT_MESH_MODEL_BUF_DEFINE(msg, OP_HEALTH_GET, 0);
	bt_mesh_model_msg_init(&msg, OP_HEALTH_GET);
	return bt_mesh_model_send(&g_vnd_models[0], &ctx, &msg, NULL, NULL);
}

int mesh_service_send_set_thresh(uint16_t target_addr, uint16_t warn_x100,
				 uint16_t crit_x100)
{
	uint16_t dst = (target_addr == 0U) ? NANOVIB_DEFAULT_GROUP_ADDR : target_addr;

	if (dst == NANOVIB_DEFAULT_GROUP_ADDR ||
	    (bt_mesh_is_provisioned() && dst == self_unicast_addr())) {
		if (g_cbs.on_set_thresh != NULL) {
			g_cbs.on_set_thresh(warn_x100, crit_x100);
		}
	}

	if (!bt_mesh_is_provisioned()) {
		return -ENOTCONN;
	}

	uint16_t app_idx = resolve_app_idx();

	if (app_idx == BT_MESH_KEY_UNUSED) {
		return -EACCES;
	}

	nanovib_mesh_thresh_t t = {
		.warn_x100 = warn_x100,
		.crit_x100 = crit_x100,
	};

	struct bt_mesh_msg_ctx ctx = {
		.net_idx = g_bound_net_idx,
		.app_idx = app_idx,
		.addr = dst,
		.send_ttl = BT_MESH_TTL_DEFAULT,
	};

	BT_MESH_MODEL_BUF_DEFINE(msg, OP_SET_THRESH, sizeof(t));
	bt_mesh_model_msg_init(&msg, OP_SET_THRESH);
	net_buf_simple_add_mem(&msg, &t, sizeof(t));
	return bt_mesh_model_send(&g_vnd_models[0], &ctx, &msg, NULL, NULL);
}
