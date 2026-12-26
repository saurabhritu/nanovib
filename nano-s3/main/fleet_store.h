/*
 * Thread-safe RAM Fleet Cache & Coexistence Packet-Loss Tracker
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_FLEET_STORE_H_
#define NANOVIB_FLEET_STORE_H_

#include <stdbool.h>
#include <stdint.h>
#include "mesh_protocol.h"

#define FLEET_MAX_NODES 16U

typedef struct {
    bool     used;
    uint16_t addr;
    uint8_t  last_seq;
    uint32_t rx_count;
    uint32_t seq_gaps;
    int8_t   rssi;
    int64_t  last_seen_ms;
    nanovib_mesh_health_t health;
} fleet_entry_t;

void fleet_store_init(void);
void fleet_store_upsert(uint16_t src_addr, int8_t rssi,
                        const nanovib_mesh_health_t *health);
int  fleet_store_snapshot(fleet_entry_t *out, int max_entries);
bool fleet_store_get_stats(uint16_t src_addr, uint32_t *rx_count,
                           uint32_t *seq_gaps);
uint32_t fleet_store_total_rx(void);
uint32_t fleet_store_total_gaps(void);

#endif /* NANOVIB_FLEET_STORE_H_ */
