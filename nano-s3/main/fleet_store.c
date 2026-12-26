/*
 * Thread-safe RAM Fleet Cache & Coexistence Packet-Loss Tracker
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "fleet_store.h"

#include <string.h>
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

static SemaphoreHandle_t g_mutex;
static fleet_entry_t g_entries[FLEET_MAX_NODES];
static uint32_t g_total_rx;
static uint32_t g_total_gaps;

void fleet_store_init(void)
{
    g_mutex = xSemaphoreCreateMutex();
    memset(g_entries, 0, sizeof(g_entries));
    g_total_rx = 0;
    g_total_gaps = 0;
}

void fleet_store_upsert(uint16_t src_addr, int8_t rssi,
                        const nanovib_mesh_health_t *health)
{
    if (g_mutex == NULL || health == NULL) {
        return;
    }

    int64_t now_ms = esp_timer_get_time() / 1000LL;

    xSemaphoreTake(g_mutex, portMAX_DELAY);

    int slot = -1;
    int free_slot = -1;

    for (int i = 0; i < (int)FLEET_MAX_NODES; i++) {
        if (g_entries[i].used && g_entries[i].addr == src_addr) {
            slot = i;
            break;
        }
        if (!g_entries[i].used && free_slot < 0) {
            free_slot = i;
        }
    }

    if (slot < 0) {
        slot = (free_slot >= 0) ? free_slot : 0;
        memset(&g_entries[slot], 0, sizeof(g_entries[slot]));
        g_entries[slot].used = true;
        g_entries[slot].addr = src_addr;
    } else {
        uint8_t delta = (uint8_t)(health->seq - g_entries[slot].last_seq);

        if (delta > 1U && delta < 128U) {
            uint32_t gap = (uint32_t)(delta - 1U);

            g_entries[slot].seq_gaps += gap;
            g_total_gaps += gap;
        }
    }

    g_entries[slot].last_seq = health->seq;
    g_entries[slot].rx_count++;
    g_entries[slot].rssi = rssi;
    g_entries[slot].last_seen_ms = now_ms;
    g_entries[slot].health = *health;
    g_total_rx++;

    xSemaphoreGive(g_mutex);
}

int fleet_store_snapshot(fleet_entry_t *out, int max_entries)
{
    int count = 0;

    if (g_mutex == NULL || out == NULL || max_entries <= 0) {
        return 0;
    }

    xSemaphoreTake(g_mutex, portMAX_DELAY);
    for (int i = 0; i < (int)FLEET_MAX_NODES && count < max_entries; i++) {
        if (g_entries[i].used) {
            out[count++] = g_entries[i];
        }
    }
    xSemaphoreGive(g_mutex);
    return count;
}

bool fleet_store_get_stats(uint16_t src_addr, uint32_t *rx_count,
                           uint32_t *seq_gaps)
{
    bool found = false;

    if (g_mutex == NULL) {
        return false;
    }

    xSemaphoreTake(g_mutex, portMAX_DELAY);
    for (int i = 0; i < (int)FLEET_MAX_NODES; i++) {
        if (g_entries[i].used && g_entries[i].addr == src_addr) {
            if (rx_count != NULL) {
                *rx_count = g_entries[i].rx_count;
            }
            if (seq_gaps != NULL) {
                *seq_gaps = g_entries[i].seq_gaps;
            }
            found = true;
            break;
        }
    }
    xSemaphoreGive(g_mutex);
    return found;
}

uint32_t fleet_store_total_rx(void)
{
    return g_total_rx;
}

uint32_t fleet_store_total_gaps(void)
{
    return g_total_gaps;
}
