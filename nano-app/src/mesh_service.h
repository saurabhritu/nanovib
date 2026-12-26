/*
 * Phase 7/8: Zephyr BLE Mesh Vendor Model Service + Fleet Cache for GATT 000A/000B
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_MESH_SERVICE_H_
#define NANO_APP_MESH_SERVICE_H_

#include <stdbool.h>
#include <stdint.h>
#include "mesh_protocol.h"

struct mesh_app_cbs {
	void (*on_health_get)(void);
	void (*on_set_thresh)(uint16_t warn_x100, uint16_t crit_x100);
	void (*on_fleet_updated)(void);
};

int mesh_service_init(const struct mesh_app_cbs *cbs);
int mesh_service_start(void);
void mesh_service_reset(void);
bool mesh_service_is_provisioned(void);
void mesh_service_publish_health(float rms_vel_mms, float peak_freq_hz,
				 float temp_c, uint8_t state,
				 uint8_t alert_flags, uint16_t light_lux);
uint16_t mesh_service_build_fleet_pkt(nanovib_fleet_pkt_t *out);
int mesh_service_send_health_get(uint16_t target_addr);
int mesh_service_send_set_thresh(uint16_t target_addr, uint16_t warn_x100,
				 uint16_t crit_x100);

#endif /* NANO_APP_MESH_SERVICE_H_ */
