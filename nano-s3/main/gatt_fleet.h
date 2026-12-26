/*
 * Custom BLE GATT Fleet Bridge for XIAO ESP32S3 (`NanoVib-GW`)
 *
 * Runs alongside ESP-BLE-MESH on Bluedroid. Exposes:
 *   - Primary Service: 8a4f0001-7c3d-4e92-b1a5-2f6e9d4c1b00
 *   - 000A Fleet Snapshot (Read, Notify) - nanovib_fleet_pkt_t
 *   - 000B Fleet Command  (Write)        - nanovib_fleet_cmd_t (7 B)
 *
 * Advertising is toggled ON/OFF by pressing the onboard BOOT button (GPIO0).
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_GATT_FLEET_H_
#define NANOVIB_GATT_FLEET_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*on_health_get)(uint16_t target_addr);
    void (*on_set_thresh)(uint16_t target_addr, uint16_t warn_x100, uint16_t crit_x100);
} gatt_fleet_cbs_t;

void gatt_fleet_init(const gatt_fleet_cbs_t *cbs);
void gatt_fleet_set_adv(bool enabled);
void gatt_fleet_toggle_adv(void);
void gatt_fleet_refresh_adv(void);
bool gatt_fleet_is_adv_on(void);
bool gatt_fleet_is_connected(void);
void gatt_fleet_notify_snapshot(void);

#endif /* NANOVIB_GATT_FLEET_H_ */
