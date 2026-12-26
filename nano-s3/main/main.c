/*
 * NanoVib Phase 8: XIAO ESP32S3 BLE Mesh + Wi-Fi STA/MQTT + On-Demand GATT
 *
 * Architecture:
 *   - BLE Mesh Node/Relay (CID 0xFFFF, Model 0x0001, Group 0xC001, 11 B HEALTH_STATUS)
 *   - Wi-Fi STA mode (credentials in main/wifi_config.h) with WIFI_PS_MIN_MODEM
 *   - Mosquitto MQTT bridge (publishes nanovib/fleet/<addr>/health, sub nanovib/cmd/#)
 *   - On-demand custom BLE GATT Fleet service (`NanoVib-GW`, chars 000A & 000B)
 *     toggled ON/OFF by pressing the onboard BOOT button (GPIO0).
 *
 * Note: ESP32-S3 has no onboard vibration/env sensors, so it exposes Fleet Health
 * (all Mesh nodes including itself as a gateway heartbeat). Nano 33 BLE Sense Rev 2
 * exposes both full sensor/FFT streams AND fleet health.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include <inttypes.h>
#include <stdio.h>
#include <string.h>

#include "driver/gpio.h"
#include "esp_bt.h"
#include "esp_bt_main.h"
#include "esp_coexist.h"
#include "esp_event.h"
#include "esp_log.h"
#include "esp_mac.h"
#include "esp_netif.h"
#include "esp_timer.h"
#include "esp_wifi.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"
#include "freertos/task.h"
#include "nvs_flash.h"

#include "esp_ble_mesh_common_api.h"
#include "esp_ble_mesh_config_model_api.h"
#include "esp_ble_mesh_defs.h"
#include "esp_ble_mesh_local_data_operation_api.h"
#include "esp_ble_mesh_networking_api.h"
#include "esp_ble_mesh_provisioning_api.h"

#include "fleet_store.h"
#include "gatt_fleet.h"
#include "mesh_protocol.h"
#include "mqtt_bridge.h"
#include "wifi_config.h"

static const char *TAG = "nano_s3_gw";

#define BOOT_BUTTON_GPIO GPIO_NUM_0
#define USER_LED_GPIO    GPIO_NUM_21  /* XIAO ESP32S3 yellow LED (active-LOW) */
#define WIFI_GOT_IP_BIT  BIT0

#define OP_HEALTH_STATUS ESP_BLE_MESH_MODEL_OP_3(NANOVIB_OP_ID_HEALTH_STATUS, NANOVIB_MESH_CID)
#define OP_HEALTH_GET    ESP_BLE_MESH_MODEL_OP_3(NANOVIB_OP_ID_HEALTH_GET,    NANOVIB_MESH_CID)
#define OP_SET_THRESH    ESP_BLE_MESH_MODEL_OP_3(NANOVIB_OP_ID_SET_THRESH,    NANOVIB_MESH_CID)

static uint8_t g_dev_uuid[ESP_BLE_MESH_OCTET16_LEN];
static bool g_provisioned;
static uint16_t g_primary_addr;
static uint16_t g_app_idx = ESP_BLE_MESH_KEY_UNUSED;
static uint16_t g_net_idx = ESP_BLE_MESH_KEY_PRIMARY;
static uint8_t g_self_seq;
static EventGroupHandle_t g_wifi_events;
static bool g_wifi_creds_placeholder;
static uint32_t g_wifi_retry_count;

/* --- BLE Mesh Models --- */

static esp_ble_mesh_cfg_srv_t g_config_server = {
    .net_transmit = ESP_BLE_MESH_TRANSMIT(2, 20),
    .relay = ESP_BLE_MESH_RELAY_ENABLED,
    .relay_retransmit = ESP_BLE_MESH_TRANSMIT(2, 20),
    .beacon = ESP_BLE_MESH_BEACON_ENABLED,
    .gatt_proxy = ESP_BLE_MESH_GATT_PROXY_ENABLED,
    .default_ttl = 7,
};

static esp_ble_mesh_model_t g_root_models[] = {
    ESP_BLE_MESH_MODEL_CFG_SRV(&g_config_server),
};

static esp_ble_mesh_model_op_t g_vnd_op[] = {
    ESP_BLE_MESH_MODEL_OP(OP_HEALTH_STATUS, sizeof(nanovib_mesh_health_t)),
    ESP_BLE_MESH_MODEL_OP(OP_HEALTH_GET,    0),
    ESP_BLE_MESH_MODEL_OP(OP_SET_THRESH,    sizeof(nanovib_mesh_thresh_t)),
    ESP_BLE_MESH_MODEL_OP_END,
};

static esp_ble_mesh_model_t g_vnd_models[] = {
    ESP_BLE_MESH_VENDOR_MODEL(NANOVIB_MESH_CID, NANOVIB_VND_MODEL_ID_SERVER,
                              g_vnd_op, NULL, NULL),
};

static esp_ble_mesh_elem_t g_elements[] = {
    ESP_BLE_MESH_ELEMENT(0, g_root_models, g_vnd_models),
};

static esp_ble_mesh_comp_t g_composition = {
    .cid = NANOVIB_MESH_CID,
    .element_count = ARRAY_SIZE(g_elements),
    .elements = g_elements,
};

static esp_ble_mesh_prov_t g_provision = {
    .uuid = g_dev_uuid,
};

/* --- Mesh Helpers --- */

static void ensure_group_sub(void);

static void send_mesh_msg(uint16_t dst, uint32_t opcode, uint8_t *data, uint16_t len)
{
    if (!g_provisioned || g_app_idx == ESP_BLE_MESH_KEY_UNUSED) {
        ESP_LOGW(TAG, "Cannot send Mesh op=0x%06" PRIx32 " (not provisioned/bound)", opcode);
        return;
    }

    esp_ble_mesh_msg_ctx_t ctx = {
        .net_idx = g_net_idx,
        .app_idx = g_app_idx,
        .addr = dst,
        .send_ttl = 7,
    };

    esp_err_t err = esp_ble_mesh_server_model_send_msg(
        &g_vnd_models[0], &ctx, opcode, len, data);

    ESP_LOGI(TAG, "MESH tx dst=0x%04x op=0x%06" PRIx32 " app=0x%04x g=0x%04x len=%u err=%d",
             dst, opcode, g_app_idx, g_vnd_models[0].groups[0], len, err);
}

static void publish_self_health(void)
{
    if (!g_provisioned) {
        return;
    }

    /* Gateway heartbeat (no onboard IMU/temp sensor: 0 values, state=0) */
    nanovib_mesh_health_t h = {
        .rms_vel_x100 = 0,
        .peak_freq_x10 = 0,
        .temp_c = 0,
        .state_flags = NANOVIB_SF_PACK(0, 0, 0),
        .light_pct = 0,
        .seq = ++g_self_seq,
    };

    fleet_store_upsert(g_primary_addr, 0, &h);

    uint32_t rx = 0, gaps = 0;

    fleet_store_get_stats(g_primary_addr, &rx, &gaps);
    mqtt_bridge_publish_health(g_primary_addr, 0, rx, gaps, &h);
    mqtt_bridge_publish_gateway_status("balance",
                                       (uint32_t)(esp_timer_get_time() / 1000000LL));
    gatt_fleet_notify_snapshot();

    if (g_app_idx != ESP_BLE_MESH_KEY_UNUSED) {
        ensure_group_sub();
        send_mesh_msg(CONFIG_NANOVIB_MESH_GROUP_ADDR,
                      OP_HEALTH_STATUS, (uint8_t *)&h, sizeof(h));
        vTaskDelay(pdMS_TO_TICKS(150));
        gatt_fleet_refresh_adv();
    }
}

static void on_remote_health_get(uint16_t target_addr)
{
    if (target_addr == 0U) {
        target_addr = CONFIG_NANOVIB_MESH_GROUP_ADDR;
    }
    if (target_addr == g_primary_addr || target_addr == CONFIG_NANOVIB_MESH_GROUP_ADDR) {
        publish_self_health();
    }
    send_mesh_msg(target_addr, OP_HEALTH_GET, NULL, 0);
}

static void on_remote_set_thresh(uint16_t target_addr, uint16_t warn_x100, uint16_t crit_x100)
{
    if (target_addr == 0U) {
        target_addr = CONFIG_NANOVIB_MESH_GROUP_ADDR;
    }
    nanovib_mesh_thresh_t t = {
        .warn_x100 = warn_x100,
        .crit_x100 = crit_x100,
    };
    send_mesh_msg(target_addr, OP_SET_THRESH, (uint8_t *)&t, sizeof(t));
}

static uint16_t get_primary_addr_cb(void)
{
    return g_primary_addr;
}

/* --- BLE Mesh Callbacks --- */

static void ensure_group_sub(void)
{
    if (!g_provisioned || g_primary_addr == 0U) {
        return;
    }
    for (int i = 0; i < ARRAY_SIZE(g_vnd_models[0].groups); i++) {
        if (g_vnd_models[0].groups[i] == CONFIG_NANOVIB_MESH_GROUP_ADDR) {
            return;
        }
    }
    /*
     * Note: ESP-IDF v6.0 local.c:find_model() treats CID 0xFFFF as BLE_MESH_CID_NVAL
     * (SIG model lookup), causing esp_ble_mesh_model_subscribe_group_addr() to fail
     * with ModelNotFound for R&D test CID 0xFFFF. Since g_vnd_models[0] is passed
     * zero-copy into bt_mesh_init() and access.c matches mod->groups[] directly,
     * populate the first unassigned slot in RAM on boot/prov.
     */
    for (int i = 0; i < ARRAY_SIZE(g_vnd_models[0].groups); i++) {
        if (g_vnd_models[0].groups[i] == ESP_BLE_MESH_ADDR_UNASSIGNED) {
            g_vnd_models[0].groups[i] = CONFIG_NANOVIB_MESH_GROUP_ADDR;
            ESP_LOGI(TAG, "Auto-sub 0x%04x slot=%d (direct CID 0xFFFF workaround)",
                     CONFIG_NANOVIB_MESH_GROUP_ADDR, i);
            return;
        }
    }
    ESP_LOGW(TAG, "Auto-sub 0x%04x failed: group list full",
             CONFIG_NANOVIB_MESH_GROUP_ADDR);
}

static void prov_cb(esp_ble_mesh_prov_cb_event_t event,
                    esp_ble_mesh_prov_cb_param_t *param)
{
    switch (event) {
    case ESP_BLE_MESH_PROV_REGISTER_COMP_EVT:
        ESP_LOGI(TAG, "Mesh prov register err=%d", param->prov_register_comp.err_code);
        ensure_group_sub();
        break;
    case ESP_BLE_MESH_NODE_PROV_COMPLETE_EVT:
        g_provisioned = true;
        g_net_idx = param->node_prov_complete.net_idx;
        g_primary_addr = param->node_prov_complete.addr;
        ensure_group_sub();
        ESP_LOGI(TAG, "PROVISIONED! addr=0x%04x net_idx=0x%04x",
                 g_primary_addr, g_net_idx);
        break;
    case ESP_BLE_MESH_NODE_PROV_RESET_EVT:
        g_provisioned = false;
        g_primary_addr = 0;
        g_app_idx = ESP_BLE_MESH_KEY_UNUSED;
        ESP_LOGW(TAG, "Mesh node reset");
        break;
    default:
        break;
    }
}

static void cfg_cb(esp_ble_mesh_cfg_server_cb_event_t event,
                   esp_ble_mesh_cfg_server_cb_param_t *param)
{
    if (event == ESP_BLE_MESH_CFG_SERVER_STATE_CHANGE_EVT &&
        param->ctx.recv_op == ESP_BLE_MESH_MODEL_OP_MODEL_APP_BIND) {
        if (param->value.state_change.mod_app_bind.model_id ==
            NANOVIB_VND_MODEL_ID_SERVER) {
            g_app_idx = param->value.state_change.mod_app_bind.app_idx;
            ESP_LOGI(TAG, "Vendor model bound to app_idx=0x%04x", g_app_idx);
        }
    }
}

static void custom_model_cb(esp_ble_mesh_model_cb_event_t event,
                            esp_ble_mesh_model_cb_param_t *param)
{
    if (event != ESP_BLE_MESH_MODEL_OPERATION_EVT) {
        return;
    }

    uint32_t op = param->model_operation.opcode;
    uint16_t src = param->model_operation.ctx->addr;

    /* Ignore local group-address loopback (self health is already published directly) */
    if (src == g_primary_addr) {
        return;
    }

    int8_t rssi = param->model_operation.ctx->recv_rssi;
    uint16_t len = param->model_operation.length;
    uint8_t *msg = param->model_operation.msg;

    if (op == OP_HEALTH_STATUS && len >= sizeof(nanovib_mesh_health_t)) {
        nanovib_mesh_health_t h;
        uint32_t rx = 0, gaps = 0;

        memcpy(&h, msg, sizeof(h));
        fleet_store_upsert(src, rssi, &h);
        fleet_store_get_stats(src, &rx, &gaps);
        mqtt_bridge_publish_health(src, rssi, rx, gaps, &h);
        gatt_fleet_notify_snapshot();

        ESP_LOGI(TAG, "MESH rx 0x%04x v=%.2f pk=%.1f T=%dC s=%u rssi=%d seq=%u",
                 src, h.rms_vel_x100 / 100.0, h.peak_freq_x10 / 10.0,
                 h.temp_c, NANOVIB_SF_STATE(h.state_flags), rssi, h.seq);
    } else if (op == OP_HEALTH_GET) {
        ESP_LOGI(TAG, "MESH HEALTH_GET from 0x%04x", src);
        publish_self_health();
    } else if (op == OP_SET_THRESH && len >= sizeof(nanovib_mesh_thresh_t)) {
        nanovib_mesh_thresh_t t;

        memcpy(&t, msg, sizeof(t));
        ESP_LOGI(TAG, "MESH SET_THRESH from 0x%04x w=%.2f c=%.2f",
                 src, t.warn_x100 / 100.0, t.crit_x100 / 100.0);
    } else {
        ESP_LOGW(TAG, "MESH other op=0x%06" PRIx32 " src=0x%04x len=%u", op, src, len);
    }
}

/* --- Wi-Fi STA Mode (credentials in main/wifi_config.h) --- */

static void wifi_event_handler(void *arg, esp_event_base_t base,
                               int32_t id, void *data)
{
    (void)arg;
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        if (!g_wifi_creds_placeholder) {
            ESP_LOGI(TAG, "Connecting Wi-Fi STA to '%s'...", NANOVIB_STA_SSID);
            esp_wifi_connect();
        }
    } else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        wifi_event_sta_disconnected_t *ev = (wifi_event_sta_disconnected_t *)data;

        xEventGroupClearBits(g_wifi_events, WIFI_GOT_IP_BIT);
        g_wifi_retry_count++;
        ESP_LOGW(TAG, "Wi-Fi STA disconnected reason=%d (retry #%" PRIu32 ")",
                 ev->reason, g_wifi_retry_count);
        if (!g_wifi_creds_placeholder) {
            esp_wifi_connect();
        }
    } else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;

        g_wifi_retry_count = 0;
        ESP_LOGI(TAG, "Wi-Fi STA GOT IP: " IPSTR, IP2STR(&ev->ip_info.ip));
        xEventGroupSetBits(g_wifi_events, WIFI_GOT_IP_BIT);
    }
}

static void wifi_sta_init(void)
{
    g_wifi_events = xEventGroupCreate();
    g_wifi_creds_placeholder = (strcmp(NANOVIB_STA_SSID, "YOUR_WIFI_SSID") == 0);

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    esp_netif_create_default_wifi_sta();

    ESP_ERROR_CHECK(esp_event_handler_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, NULL));
    ESP_ERROR_CHECK(esp_event_handler_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, NULL));

    wifi_init_config_t init_cfg = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&init_cfg));

    if (g_wifi_creds_placeholder) {
        ESP_LOGW(TAG, "Wi-Fi STA placeholder creds in main/wifi_config.h — update SSID/PASS & MQTT URI");
        return;
    }

    wifi_config_t sta_cfg = { 0 };
    strncpy((char *)sta_cfg.sta.ssid, NANOVIB_STA_SSID,
            sizeof(sta_cfg.sta.ssid) - 1);
    strncpy((char *)sta_cfg.sta.password, NANOVIB_STA_PASS,
            sizeof(sta_cfg.sta.password) - 1);
    sta_cfg.sta.threshold.authmode = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &sta_cfg));
    ESP_ERROR_CHECK(esp_wifi_set_bandwidth(WIFI_IF_STA, WIFI_BW20));
    ESP_ERROR_CHECK(esp_wifi_start());
    ESP_ERROR_CHECK(esp_wifi_set_max_tx_power(52)); /* 13 dBm: avoid hub sag */
    /* STA + BLE coexistence requires modem sleep so Wi-Fi yields between DTIMs */
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MIN_MODEM));

    /* Wait up to 15s for initial Wi-Fi connect BEFORE BLE Mesh starts scanning */
    EventBits_t bits = xEventGroupWaitBits(g_wifi_events, WIFI_GOT_IP_BIT,
                                           pdFALSE, pdFALSE, pdMS_TO_TICKS(15000));
    if (bits & WIFI_GOT_IP_BIT) {
        ESP_LOGI(TAG, "Wi-Fi STA ready before BLE Mesh start");
    } else {
        ESP_LOGW(TAG, "Wi-Fi STA timeout (continuing offline with BLE Mesh + GATT)");
    }
}

/* --- BLE Mesh + Custom GATT Fleet Service --- */

static esp_err_t ble_stack_init(void)
{
    uint8_t mac[6] = { 0 };
    esp_read_mac(mac, ESP_MAC_BT);
    g_dev_uuid[0] = 'N';
    g_dev_uuid[1] = 'V';
    memcpy(&g_dev_uuid[2], mac, 6);

    ESP_ERROR_CHECK(esp_bt_controller_mem_release(ESP_BT_MODE_CLASSIC_BT));
    esp_bt_controller_config_t bt_cfg = BT_CONTROLLER_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_bt_controller_init(&bt_cfg));
    ESP_ERROR_CHECK(esp_bt_controller_enable(ESP_BT_MODE_BLE));
    ESP_ERROR_CHECK(esp_bluedroid_init());
    ESP_ERROR_CHECK(esp_bluedroid_enable());

    /* Register custom GATT Fleet service (NanoVib-GW, chars 000A & 000B) */
    static const gatt_fleet_cbs_t gatt_cbs = {
        .on_health_get = on_remote_health_get,
        .on_set_thresh = on_remote_set_thresh,
    };
    gatt_fleet_init(&gatt_cbs);

    esp_ble_mesh_register_prov_callback(prov_cb);
    esp_ble_mesh_register_config_server_callback(cfg_cb);
    esp_ble_mesh_register_custom_model_callback(custom_model_cb);

    esp_err_t err = esp_ble_mesh_init(&g_provision, &g_composition);

    if (err != ESP_OK) {
        return err;
    }

    if (esp_ble_mesh_node_is_provisioned()) {
        g_provisioned = true;
        g_primary_addr = esp_ble_mesh_get_primary_element_address();
        if (g_vnd_models[0].keys[0] != ESP_BLE_MESH_KEY_UNUSED) {
            g_app_idx = g_vnd_models[0].keys[0];
        }
        ESP_LOGI(TAG, "Mesh restored from NVS addr=0x%04x app_idx=0x%04x",
                 g_primary_addr, g_app_idx);
        ensure_group_sub();
        return ESP_OK;
    }

    return esp_ble_mesh_node_prov_enable(
        (esp_ble_mesh_prov_bearer_t)(ESP_BLE_MESH_PROV_ADV |
                                     ESP_BLE_MESH_PROV_GATT));
}

/* --- User LED (GPIO21, active-LOW) Status State Machine ---
 *   Solid ON          : Phone connected to NanoVib-GW GATT
 *   Fast blink (200ms): NanoVib-GW GATT advertising ON (press BOOT to toggle)
 *   1 blip / 2 s      : Normal Mesh + MQTT connected
 *   2 blips / 2 s     : Normal Mesh + MQTT reconnecting / offline
 */
static volatile int g_led_flash_ticks;

static inline void user_led_set(bool on)
{
    gpio_set_level(USER_LED_GPIO, on ? 0 : 1);
}

static void led_status_task(void *arg)
{
    (void)arg;
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << USER_LED_GPIO),
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);
    user_led_set(false);

    uint32_t tick = 0;

    while (1) {
        if (g_led_flash_ticks > 0) {
            /* Brief alternating feedback burst immediately on BOOT press */
            user_led_set((g_led_flash_ticks & 1) != 0);
            g_led_flash_ticks--;
            vTaskDelay(pdMS_TO_TICKS(60));
            continue;
        }

        bool on = false;

        if (gatt_fleet_is_connected()) {
            on = true;
        } else if (gatt_fleet_is_adv_on()) {
            on = ((tick / 2U) & 1U) == 0U; /* 200 ms ON / 200 ms OFF */
            /* Re-assert ADV every 1.5 s so Mesh beacons can't overwrite it */
            if ((tick % 15U) == 0U && tick > 0U) {
                gatt_fleet_refresh_adv();
            }
        } else {
            uint32_t phase = tick % 20U;   /* 2.0 s cycle (100 ms ticks) */

            if (mqtt_bridge_is_connected()) {
                on = (phase == 0U);        /* 1 short heartbeat blip */
            } else {
                on = (phase == 0U || phase == 2U); /* 2 blips: MQTT offline */
            }
        }

        user_led_set(on);
        tick++;
        vTaskDelay(pdMS_TO_TICKS(100));
    }
}

/* --- BOOT button (GPIO0) task: press to toggle NanoVib-GW GATT advertising --- */

static void boot_button_task(void *arg)
{
    (void)arg;
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << BOOT_BUTTON_GPIO),
        .mode = GPIO_MODE_INPUT,
        .pull_up_en = GPIO_PULLUP_ENABLE,
        .pull_down_en = GPIO_PULLDOWN_DISABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    gpio_config(&io);

    int last = 1;

    while (1) {
        int lvl = gpio_get_level(BOOT_BUTTON_GPIO);

        if (last == 1 && lvl == 0) {
            vTaskDelay(pdMS_TO_TICKS(50)); /* debounce */
            if (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
                gatt_fleet_toggle_adv();
                g_led_flash_ticks = gatt_fleet_is_adv_on() ? 6 : 2;
                ESP_LOGI(TAG, "BOOT pressed -> NanoVib-GW GATT adv=%s",
                         gatt_fleet_is_adv_on() ? "ON" : "OFF");
                while (gpio_get_level(BOOT_BUTTON_GPIO) == 0) {
                    vTaskDelay(pdMS_TO_TICKS(30));
                }
            }
        }
        last = lvl;
        vTaskDelay(pdMS_TO_TICKS(40));
    }
}

static void heartbeat_task(void *arg)
{
    (void)arg;
    while (1) {
        vTaskDelay(pdMS_TO_TICKS(CONFIG_NANOVIB_SELF_PUBLISH_SEC * 1000));
        publish_self_health();
    }
}

void app_main(void)
{
    esp_err_t err = nvs_flash_init();

    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    ESP_ERROR_CHECK(err);

    fleet_store_init();

    /* Step 1: Connect Wi-Fi STA first so WPA2 handshake succeeds cleanly */
    wifi_sta_init();

    /* Step 2: Start Mosquitto MQTT bridge */
    if (!g_wifi_creds_placeholder) {
        static const mqtt_bridge_cbs_t mqtt_cbs = {
            .on_ping = on_remote_health_get,
            .on_set_thresh = on_remote_set_thresh,
            .get_primary_addr = get_primary_addr_cb,
        };
        mqtt_bridge_start(&mqtt_cbs);
    }

    /* Step 3: Balanced STA + BLE coexistence once connected */
    ESP_ERROR_CHECK(esp_coex_preference_set(ESP_COEX_PREFER_BALANCE));

    /* Step 4: Start BLE Mesh + custom GATT Fleet service */
    err = ble_stack_init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "BLE stack init failed: %d", err);
    } else {
        ESP_LOGI(TAG, "Ready! Press BOOT (GPIO0) to toggle NanoVib-GW GATT advertising");
    }

    xTaskCreate(led_status_task, "led_stat", 2048, NULL, 3, NULL);
    xTaskCreate(boot_button_task, "boot_btn", 2560, NULL, 4, NULL);
#if CONFIG_NANOVIB_SELF_PUBLISH_SEC > 0
    xTaskCreate(heartbeat_task, "mesh_hb", 3072, NULL, 5, NULL);
#endif
}
