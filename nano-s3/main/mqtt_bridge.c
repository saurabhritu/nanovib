/*
 * Mosquitto MQTT Bridge for NanoVib BLE Mesh Gateway (nano-s3)
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "mqtt_bridge.h"

#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "mqtt_client.h"
#include "wifi_config.h"

static const char *TAG = "mqtt_gw";

static esp_mqtt_client_handle_t g_client;
static mqtt_bridge_cbs_t g_cbs;
static bool g_connected;

static uint16_t parse_addr_str(const char *s, uint16_t fallback)
{
    if (s == NULL) {
        return fallback;
    }
    while (*s == ' ' || *s == '"' || *s == ':') {
        s++;
    }
    if (s[0] == '\0') {
        return fallback;
    }
    char *end = NULL;
    unsigned long val = strtoul(s, &end, 0);

    if (end == s || val == 0 || val > 0xFFFFUL) {
        return fallback;
    }
    return (uint16_t)val;
}

static bool extract_json_double(const char *json, const char *key, double *out)
{
    const char *p = strstr(json, key);

    if (p == NULL) {
        return false;
    }
    p = strchr(p, ':');
    if (p == NULL) {
        return false;
    }
    p++;
    char *end = NULL;
    double v = strtod(p, &end);

    if (end == p) {
        return false;
    }
    *out = v;
    return true;
}

static void handle_cmd_message(const char *topic, int topic_len,
                               const char *data, int data_len)
{
    char tbuf[96];
    char dbuf[160];

    int tl = (topic_len < (int)sizeof(tbuf) - 1) ? topic_len : (int)sizeof(tbuf) - 1;
    int dl = (data_len < (int)sizeof(dbuf) - 1) ? data_len : (int)sizeof(dbuf) - 1;

    memcpy(tbuf, topic, tl);
    tbuf[tl] = '\0';
    memcpy(dbuf, data, dl);
    dbuf[dl] = '\0';

    if (strcmp(tbuf, NANOVIB_MQTT_TOPIC_PREFIX "/cmd/ping") == 0) {
        uint16_t target = parse_addr_str(dbuf, NANOVIB_DEFAULT_GROUP_ADDR);

        ESP_LOGI(TAG, "MQTT ping target=0x%04x", target);
        if (g_cbs.on_ping != NULL) {
            g_cbs.on_ping(target);
        }
    } else if (strcmp(tbuf, NANOVIB_MQTT_TOPIC_PREFIX "/cmd/thresh") == 0) {
        uint16_t target = NANOVIB_DEFAULT_GROUP_ADDR;
        const char *addr_pos = strstr(dbuf, "addr");

        if (addr_pos != NULL) {
            const char *colon = strchr(addr_pos, ':');

            if (colon != NULL) {
                target = parse_addr_str(colon + 1, NANOVIB_DEFAULT_GROUP_ADDR);
            }
        }

        double warn = 0.0;
        double crit = 0.0;

        if (extract_json_double(dbuf, "warn", &warn) &&
            extract_json_double(dbuf, "crit", &crit) &&
            warn >= 0.2 && crit >= warn + 0.2 && crit <= 50.0) {
            uint16_t wx = (uint16_t)(warn * 100.0 + 0.5);
            uint16_t cx = (uint16_t)(crit * 100.0 + 0.5);

            ESP_LOGI(TAG, "MQTT thresh 0x%04x %.2f/%.2f", target, warn, crit);
            if (g_cbs.on_set_thresh != NULL) {
                g_cbs.on_set_thresh(target, wx, cx);
            }
        } else {
            ESP_LOGW(TAG, "Invalid MQTT thresh JSON: %s", dbuf);
        }
    }
}

static void mqtt_event_handler(void *handler_args, esp_event_base_t base,
                               int32_t event_id, void *event_data)
{
    (void)handler_args;
    (void)base;
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)event_data;

    switch ((esp_mqtt_event_id_t)event_id) {
    case MQTT_EVENT_CONNECTED:
        g_connected = true;
        ESP_LOGI(TAG, "MQTT connected to %s", NANOVIB_MQTT_URI);
        esp_mqtt_client_subscribe(g_client, NANOVIB_MQTT_TOPIC_PREFIX "/cmd/ping", 1);
        esp_mqtt_client_subscribe(g_client, NANOVIB_MQTT_TOPIC_PREFIX "/cmd/thresh", 1);
        mqtt_bridge_publish_gateway_status("balance", 0);
        break;
    case MQTT_EVENT_DISCONNECTED:
        g_connected = false;
        ESP_LOGW(TAG, "MQTT disconnected");
        break;
    case MQTT_EVENT_DATA:
        handle_cmd_message(ev->topic, ev->topic_len, ev->data, ev->data_len);
        break;
    case MQTT_EVENT_ERROR:
        ESP_LOGW(TAG, "MQTT error type=%d",
                 ev->error_handle ? ev->error_handle->error_type : -1);
        break;
    default:
        break;
    }
}

void mqtt_bridge_start(const mqtt_bridge_cbs_t *cbs)
{
    if (cbs != NULL) {
        g_cbs = *cbs;
    }

    if (strcmp(NANOVIB_MQTT_URI, "mqtt://192.168.1.100:1883") == 0) {
        ESP_LOGW(TAG, "Using placeholder MQTT URI in wifi_config.h — update before real test");
    }

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri = NANOVIB_MQTT_URI,
        .credentials.username = (strlen(NANOVIB_MQTT_USER) > 0) ? NANOVIB_MQTT_USER : NULL,
        .credentials.authentication.password =
            (strlen(NANOVIB_MQTT_PASS) > 0) ? NANOVIB_MQTT_PASS : NULL,
        .session.last_will = {
            .topic = NANOVIB_MQTT_TOPIC_PREFIX "/fleet/gateway/status",
            .msg = "{\"online\":false}",
            .qos = 1,
            .retain = true,
        },
        .network.reconnect_timeout_ms = 5000,
    };

    g_client = esp_mqtt_client_init(&cfg);
    if (g_client == NULL) {
        ESP_LOGE(TAG, "esp_mqtt_client_init failed");
        return;
    }
    esp_mqtt_client_register_event(g_client, ESP_EVENT_ANY_ID, mqtt_event_handler, NULL);
    esp_mqtt_client_start(g_client);
}

bool mqtt_bridge_is_connected(void)
{
    return g_connected;
}

void mqtt_bridge_publish_health(uint16_t src_addr, int8_t rssi,
                                uint32_t rx_count, uint32_t seq_gaps,
                                const nanovib_mesh_health_t *h)
{
    if (g_client == NULL || !g_connected || h == NULL) {
        return;
    }

    char topic[64];
    char payload[192];

    snprintf(topic, sizeof(topic),
             NANOVIB_MQTT_TOPIC_PREFIX "/fleet/0x%04x/health", src_addr);
    snprintf(payload, sizeof(payload),
             "{\"addr\":\"0x%04x\",\"v\":%.2f,\"pk\":%.1f,\"T\":%d,"
             "\"s\":%u,\"flags\":%u,\"light\":%u,\"rssi\":%d,"
             "\"seq\":%u,\"rx\":%" PRIu32 ",\"gaps\":%" PRIu32 "}",
             src_addr,
             h->rms_vel_x100 / 100.0,
             h->peak_freq_x10 / 10.0,
             h->temp_c,
             NANOVIB_SF_STATE(h->state_flags),
             NANOVIB_SF_FLAGS(h->state_flags),
             h->light_pct,
             rssi,
             h->seq,
             rx_count,
             seq_gaps);

    esp_mqtt_client_publish(g_client, topic, payload, 0, 0, 0);
}

void mqtt_bridge_publish_gateway_status(const char *coex_mode, uint32_t uptime_s)
{
    if (g_client == NULL || !g_connected) {
        return;
    }

    uint16_t addr = (g_cbs.get_primary_addr != NULL) ? g_cbs.get_primary_addr() : 0U;
    char payload[128];

    snprintf(payload, sizeof(payload),
             "{\"online\":true,\"addr\":\"0x%04x\",\"coex\":\"%s\",\"uptime_s\":%" PRIu32 "}",
             addr, coex_mode ? coex_mode : "balance", uptime_s);

    esp_mqtt_client_publish(g_client,
                            NANOVIB_MQTT_TOPIC_PREFIX "/fleet/gateway/status",
                            payload, 0, 1, 1);
}
