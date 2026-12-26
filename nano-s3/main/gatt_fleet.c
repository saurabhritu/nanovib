/*
 * Custom BLE GATT Fleet Bridge for XIAO ESP32S3 (`NanoVib-GW`)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "gatt_fleet.h"

#include <string.h>

#include "esp_ble_mesh_proxy_api.h"
#include "esp_bt_defs.h"
#include "esp_gap_ble_api.h"
#include "esp_gatt_common_api.h"
#include "esp_gatts_api.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "fleet_store.h"
#include "mesh_protocol.h"

static const char *TAG = "gatt_fleet";

#define GATTS_APP_ID      0x55
#define GATTS_NUM_HANDLES 7
#define DEV_NAME_GW       "NanoVib-GW"

/* Base UUID (little-endian): 8a4f0000-7c3d-4e92-b1a5-2f6e9d4c1b00 */
static const uint8_t SVC_UUID128[16] = {
    0x00, 0x1b, 0x4c, 0x9d, 0x6e, 0x2f, 0xa5, 0xb1,
    0x92, 0x4e, 0x3d, 0x7c, 0x01, 0x00, 0x4f, 0x8a
};
static const uint8_t CHR_FLEET_UUID128[16] = {
    0x00, 0x1b, 0x4c, 0x9d, 0x6e, 0x2f, 0xa5, 0xb1,
    0x92, 0x4e, 0x3d, 0x7c, 0x0a, 0x00, 0x4f, 0x8a
};
static const uint8_t CHR_FCMD_UUID128[16] = {
    0x00, 0x1b, 0x4c, 0x9d, 0x6e, 0x2f, 0xa5, 0xb1,
    0x92, 0x4e, 0x3d, 0x7c, 0x0b, 0x00, 0x4f, 0x8a
};

static const uint16_t PRI_SVC_UUID = ESP_GATT_UUID_PRI_SERVICE;
static const uint16_t CHAR_DECL_UUID = ESP_GATT_UUID_CHAR_DECLARE;
static const uint16_t CCCD_UUID = ESP_GATT_UUID_CHAR_CLIENT_CONFIG;
static const uint8_t PROP_READ_NOTIFY = ESP_GATT_CHAR_PROP_BIT_READ | ESP_GATT_CHAR_PROP_BIT_NOTIFY;
static const uint8_t PROP_WRITE = ESP_GATT_CHAR_PROP_BIT_WRITE;

static uint8_t g_cccd_val[2] = { 0x00, 0x00 };

enum {
    IDX_SVC,
    IDX_CHAR_FLEET,
    IDX_CHAR_FLEET_VAL,
    IDX_CHAR_FLEET_CCCD,
    IDX_CHAR_FCMD,
    IDX_CHAR_FCMD_VAL,
    IDX_NB,
};

static uint16_t g_handles[IDX_NB];
static esp_gatt_if_t g_gatts_if = ESP_GATT_IF_NONE;
static uint16_t g_conn_id = 0xFFFF;
static uint16_t g_mtu = 23;
static bool g_notify_enabled;
static bool g_adv_on;
static bool g_adv_data_ready;
static bool g_scan_rsp_ready;
static bool g_pending_adv;
static bool g_quiet_refresh;
static gatt_fleet_cbs_t g_cbs;

static uint8_t g_adv_svc_uuid[16] = {
    0x00, 0x1b, 0x4c, 0x9d, 0x6e, 0x2f, 0xa5, 0xb1,
    0x92, 0x4e, 0x3d, 0x7c, 0x01, 0x00, 0x4f, 0x8a
};

/* Primary ADV packet (21 B <= 31 B): Flags + 128-bit NanoVib service UUID
 * so filtered scanners (`withServices: [8a4f0001-...]`) always match immediately. */
static esp_ble_adv_data_t g_adv_data = {
    .set_scan_rsp = false,
    .include_name = false,
    .include_txpower = false,
    .service_uuid_len = sizeof(g_adv_svc_uuid),
    .p_service_uuid = g_adv_svc_uuid,
    .flag = (ESP_BLE_ADV_FLAG_GEN_DISC | ESP_BLE_ADV_FLAG_BREDR_NOT_SPT),
};

/* Scan response carries the human-readable name ("NanoVib-GW"). */
static esp_ble_adv_data_t g_scan_rsp_data = {
    .set_scan_rsp = true,
    .include_name = true,
};

static esp_ble_adv_params_t g_adv_params = {
    .adv_int_min = 0x0040,
    .adv_int_max = 0x0080,
    .adv_type = ADV_TYPE_IND,
    .own_addr_type = BLE_ADDR_TYPE_PUBLIC,
    .channel_map = ADV_CHNL_ALL,
    .adv_filter_policy = ADV_FILTER_ALLOW_SCAN_ANY_CON_ANY,
};

static const esp_gatts_attr_db_t g_gatt_db[IDX_NB] = {
    [IDX_SVC] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&PRI_SVC_UUID, ESP_GATT_PERM_READ,
          sizeof(SVC_UUID128), sizeof(SVC_UUID128), (uint8_t *)SVC_UUID128 },
    },
    [IDX_CHAR_FLEET] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&CHAR_DECL_UUID, ESP_GATT_PERM_READ,
          sizeof(uint8_t), sizeof(uint8_t), (uint8_t *)&PROP_READ_NOTIFY },
    },
    [IDX_CHAR_FLEET_VAL] = {
        { ESP_GATT_RSP_BY_APP },
        { ESP_UUID_LEN_128, (uint8_t *)CHR_FLEET_UUID128, ESP_GATT_PERM_READ,
          sizeof(nanovib_fleet_pkt_t), 0, NULL },
    },
    [IDX_CHAR_FLEET_CCCD] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&CCCD_UUID,
          ESP_GATT_PERM_READ | ESP_GATT_PERM_WRITE,
          sizeof(g_cccd_val), sizeof(g_cccd_val), g_cccd_val },
    },
    [IDX_CHAR_FCMD] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_16, (uint8_t *)&CHAR_DECL_UUID, ESP_GATT_PERM_READ,
          sizeof(uint8_t), sizeof(uint8_t), (uint8_t *)&PROP_WRITE },
    },
    [IDX_CHAR_FCMD_VAL] = {
        { ESP_GATT_AUTO_RSP },
        { ESP_UUID_LEN_128, (uint8_t *)CHR_FCMD_UUID128, ESP_GATT_PERM_WRITE,
          sizeof(nanovib_fleet_cmd_t), 0, NULL },
    },
};

static uint16_t build_fleet_pkt(nanovib_fleet_pkt_t *pkt)
{
    fleet_entry_t raw[NANOVIB_FLEET_GATT_MAX_NODES];
    int n = fleet_store_snapshot(raw, (int)NANOVIB_FLEET_GATT_MAX_NODES);
    int64_t now_ms = esp_timer_get_time() / 1000LL;
    uint32_t gaps_total = 0;

    memset(pkt, 0, sizeof(*pkt));
    pkt->count = (uint8_t)n;

    for (int i = 0; i < n; i++) {
        int64_t age_s = (now_ms - raw[i].last_seen_ms) / 1000LL;

        if (age_s < 0) {
            age_s = 0;
        }
        if (age_s > 255) {
            age_s = 255;
        }
        gaps_total += raw[i].seq_gaps;

        nanovib_fleet_entry_t *e = &pkt->entries[i];

        e->addr = raw[i].addr;
        e->rms_vel_x100 = raw[i].health.rms_vel_x100;
        e->peak_freq_x10 = raw[i].health.peak_freq_x10;
        e->temp_c = raw[i].health.temp_c;
        e->state = NANOVIB_SF_STATE(raw[i].health.state_flags);
        e->alert_flags = NANOVIB_SF_FLAGS(raw[i].health.state_flags);
        e->light_pct = raw[i].health.light_pct;
        e->rssi = raw[i].rssi;
        e->age_s = (uint8_t)age_s;
        e->seq = raw[i].last_seq;
        e->rx_count = (raw[i].rx_count > 65535U) ? 65535U : (uint16_t)raw[i].rx_count;
    }

    pkt->seq_gaps_total = (gaps_total > 255U) ? 255U : (uint8_t)gaps_total;
    return (uint16_t)(2U + (uint16_t)n * sizeof(nanovib_fleet_entry_t));
}

static void maybe_start_adv(void)
{
    if (g_adv_on && g_adv_data_ready && g_scan_rsp_ready && g_conn_id == 0xFFFF) {
        g_pending_adv = false;
        esp_ble_gap_start_advertising(&g_adv_params);
        if (!g_quiet_refresh) {
            ESP_LOGI(TAG, "GATT advertising ON ('%s')", DEV_NAME_GW);
        }
    }
}

static void gap_cb(esp_gap_ble_cb_event_t event, esp_ble_gap_cb_param_t *param)
{
    switch (event) {
    case ESP_GAP_BLE_ADV_DATA_SET_COMPLETE_EVT:
        g_adv_data_ready = true;
        if (g_pending_adv) {
            maybe_start_adv();
        }
        break;
    case ESP_GAP_BLE_SCAN_RSP_DATA_SET_COMPLETE_EVT:
        g_scan_rsp_ready = true;
        if (g_pending_adv) {
            maybe_start_adv();
        }
        break;
    case ESP_GAP_BLE_ADV_START_COMPLETE_EVT:
        if (param->adv_start_cmpl.status != ESP_BT_STATUS_SUCCESS) {
            ESP_LOGW(TAG, "adv start FAILED status=%d", param->adv_start_cmpl.status);
        } else if (!g_quiet_refresh) {
            ESP_LOGI(TAG, "adv start OK");
        }
        g_quiet_refresh = false;
        break;
    default:
        break;
    }
}

static void gatts_cb(esp_gatts_cb_event_t event, esp_gatt_if_t gatts_if,
                     esp_ble_gatts_cb_param_t *param)
{
    switch (event) {
    case ESP_GATTS_REG_EVT:
        if (param->reg.app_id == GATTS_APP_ID && param->reg.status == ESP_GATT_OK) {
            g_gatts_if = gatts_if;
            esp_ble_gatts_create_attr_tab(g_gatt_db, gatts_if, IDX_NB, 0);
            esp_ble_gap_set_device_name(DEV_NAME_GW);
            esp_ble_gap_config_adv_data(&g_adv_data);
            esp_ble_gap_config_adv_data(&g_scan_rsp_data);
            ESP_LOGI(TAG, "GATTS Fleet service registered");
        }
        break;
    case ESP_GATTS_CREAT_ATTR_TAB_EVT:
        if (param->add_attr_tab.status == ESP_GATT_OK &&
            param->add_attr_tab.num_handle == IDX_NB) {
            memcpy(g_handles, param->add_attr_tab.handles, sizeof(g_handles));
            esp_ble_gatts_start_service(g_handles[IDX_SVC]);
        } else {
            ESP_LOGE(TAG, "create_attr_tab failed status=%d", param->add_attr_tab.status);
        }
        break;
    case ESP_GATTS_CONNECT_EVT:
        if (g_conn_id == 0xFFFF) {
            g_conn_id = param->connect.conn_id;
            g_mtu = 23;
            g_notify_enabled = false;
            ESP_LOGI(TAG, "GATT client connected id=%u", g_conn_id);
        }
        break;
    case ESP_GATTS_DISCONNECT_EVT:
        if (param->disconnect.conn_id == g_conn_id) {
            g_conn_id = 0xFFFF;
            g_notify_enabled = false;
            g_mtu = 23;
            ESP_LOGI(TAG, "GATT client disconnected reason=0x%x",
                     param->disconnect.reason);
            if (g_adv_on) {
                g_adv_data_ready = false;
                g_scan_rsp_ready = false;
                g_pending_adv = true;
                esp_ble_gap_set_device_name(DEV_NAME_GW);
                esp_ble_gap_config_adv_data(&g_adv_data);
                esp_ble_gap_config_adv_data(&g_scan_rsp_data);
            }
        }
        break;
    case ESP_GATTS_MTU_EVT:
        if (param->mtu.conn_id == g_conn_id) {
            g_mtu = param->mtu.mtu;
            ESP_LOGI(TAG, "GATT MTU=%u", g_mtu);
        }
        break;
    case ESP_GATTS_READ_EVT:
        if (param->read.handle == g_handles[IDX_CHAR_FLEET_VAL]) {
            nanovib_fleet_pkt_t pkt;
            uint16_t len = build_fleet_pkt(&pkt);
            esp_gatt_rsp_t rsp;

            memset(&rsp, 0, sizeof(rsp));
            rsp.attr_value.handle = param->read.handle;
            rsp.attr_value.offset = param->read.offset;
            if (param->read.offset < len) {
                uint16_t rem = (uint16_t)(len - param->read.offset);
                uint16_t max_chunk = (g_mtu > 1U) ? (uint16_t)(g_mtu - 1U) : 22U;
                uint16_t send_len = (rem < max_chunk) ? rem : max_chunk;

                rsp.attr_value.len = send_len;
                memcpy(rsp.attr_value.value, ((uint8_t *)&pkt) + param->read.offset, send_len);
            }
            esp_ble_gatts_send_response(gatts_if, param->read.conn_id,
                                        param->read.trans_id, ESP_GATT_OK, &rsp);
        }
        break;
    case ESP_GATTS_WRITE_EVT:
        if (param->write.handle == g_handles[IDX_CHAR_FLEET_CCCD] &&
            param->write.len == 2) {
            uint16_t val = (uint16_t)(param->write.value[0] | (param->write.value[1] << 8));

            g_notify_enabled = (val & 0x0001U) != 0U;
            ESP_LOGI(TAG, "Fleet notify=%d", g_notify_enabled ? 1 : 0);
            if (g_notify_enabled) {
                gatt_fleet_notify_snapshot();
            }
        } else if (param->write.handle == g_handles[IDX_CHAR_FCMD_VAL] &&
                   param->write.len >= sizeof(nanovib_fleet_cmd_t)) {
            nanovib_fleet_cmd_t cmd;

            memcpy(&cmd, param->write.value, sizeof(cmd));
            ESP_LOGI(TAG, "GATT cmd=%u target=0x%04x", cmd.cmd, cmd.target_addr);
            if (cmd.cmd == NANOVIB_FLEET_CMD_HEALTH_GET && g_cbs.on_health_get != NULL) {
                g_cbs.on_health_get(cmd.target_addr);
            } else if (cmd.cmd == NANOVIB_FLEET_CMD_SET_THRESH &&
                       g_cbs.on_set_thresh != NULL) {
                g_cbs.on_set_thresh(cmd.target_addr, cmd.warn_x100, cmd.crit_x100);
            }
        }
        break;
    default:
        break;
    }
}

void gatt_fleet_init(const gatt_fleet_cbs_t *cbs)
{
    if (cbs != NULL) {
        g_cbs = *cbs;
    }

    esp_ble_gap_register_callback(gap_cb);
    esp_ble_gatts_register_callback(gatts_cb);
    esp_ble_gatts_app_register(GATTS_APP_ID);
    esp_ble_gatt_set_local_mtu(247);
}

void gatt_fleet_set_adv(bool enabled)
{
    g_adv_on = enabled;
    if (enabled) {
        /* Pause Mesh GATT Proxy adv so it doesn't overwrite our legacy adv
         * buffer; Mesh ADV bearer (0xC001 health/cmd) keeps running normally. */
        (void)esp_ble_mesh_proxy_gatt_disable();
        vTaskDelay(pdMS_TO_TICKS(60));
        g_adv_data_ready = false;
        g_scan_rsp_ready = false;
        g_pending_adv = true;
        esp_ble_gap_set_device_name(DEV_NAME_GW);
        esp_ble_gap_config_adv_data(&g_adv_data);
        esp_ble_gap_config_adv_data(&g_scan_rsp_data);
    } else {
        g_pending_adv = false;
        esp_ble_gap_stop_advertising();
        vTaskDelay(pdMS_TO_TICKS(40));
        (void)esp_ble_mesh_proxy_gatt_enable();
        ESP_LOGI(TAG, "GATT advertising OFF (Mesh Proxy resumed)");
    }
}

void gatt_fleet_toggle_adv(void)
{
    gatt_fleet_set_adv(!g_adv_on);
}

void gatt_fleet_refresh_adv(void)
{
    /* Quietly reclaim Bluedroid's shared legacy advertiser in case BLE Mesh
     * Secure Network Beacons / HEALTH_STATUS TX overwrote it. */
    if (!g_adv_on || g_conn_id != 0xFFFF) {
        return;
    }
    g_quiet_refresh = true;
    g_adv_data_ready = false;
    g_scan_rsp_ready = false;
    g_pending_adv = true;
    esp_ble_gap_config_adv_data(&g_adv_data);
    esp_ble_gap_config_adv_data(&g_scan_rsp_data);
}

bool gatt_fleet_is_adv_on(void)
{
    return g_adv_on;
}

bool gatt_fleet_is_connected(void)
{
    return g_conn_id != 0xFFFF;
}

void gatt_fleet_notify_snapshot(void)
{
    static int64_t last_mtu_warn_ms;

    if (g_gatts_if == ESP_GATT_IF_NONE || g_conn_id == 0xFFFF || !g_notify_enabled) {
        return;
    }

    nanovib_fleet_pkt_t pkt;
    uint16_t len = build_fleet_pkt(&pkt);

    if ((uint16_t)(len + 3U) > g_mtu) {
        int64_t now_ms = esp_timer_get_time() / 1000LL;

        if (now_ms - last_mtu_warn_ms >= 15000LL) {
            last_mtu_warn_ms = now_ms;
            ESP_LOGW(TAG, "Fleet notify skipped: need %u B > MTU %u (rely on Read Blob poll)",
                     (unsigned)(len + 3U), g_mtu);
        }
        return;
    }

    esp_ble_gatts_send_indicate(g_gatts_if, g_conn_id,
                                g_handles[IDX_CHAR_FLEET_VAL],
                                len, (uint8_t *)&pkt, false);
}
