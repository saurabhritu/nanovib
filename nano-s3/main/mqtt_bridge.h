/*
 * Mosquitto MQTT Bridge for NanoVib BLE Mesh Gateway (nano-s3)
 *
 * Published topics:
 *   nanovib/fleet/<0xADDR>/health   JSON health payload (per node)
 *   nanovib/fleet/gateway/status    Gateway online/offline LWT status
 *
 * Subscribed command topics:
 *   nanovib/cmd/ping                Optional addr payload (e.g. "0x0004"), else 0xC001
 *   nanovib/cmd/thresh              JSON {"addr":"0xC001","warn":2.8,"crit":7.1}
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_MQTT_BRIDGE_H_
#define NANOVIB_MQTT_BRIDGE_H_

#include <stdbool.h>
#include <stdint.h>
#include "mesh_protocol.h"

typedef struct {
    void (*on_ping)(uint16_t target_addr);
    void (*on_set_thresh)(uint16_t target_addr, uint16_t warn_x100, uint16_t crit_x100);
    uint16_t (*get_primary_addr)(void);
} mqtt_bridge_cbs_t;

void mqtt_bridge_start(const mqtt_bridge_cbs_t *cbs);
bool mqtt_bridge_is_connected(void);
void mqtt_bridge_publish_health(uint16_t src_addr, int8_t rssi,
                                uint32_t rx_count, uint32_t seq_gaps,
                                const nanovib_mesh_health_t *h);
void mqtt_bridge_publish_gateway_status(const char *coex_mode, uint32_t uptime_s);

#endif /* NANOVIB_MQTT_BRIDGE_H_ */
