/*
 * Wi-Fi SoftAP/STA + Coexistence Experiment HTTP Dashboard & JSON API
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_WEB_GATEWAY_H_
#define NANOVIB_WEB_GATEWAY_H_

#include <stdbool.h>
#include <stdint.h>

typedef struct {
    void (*on_ping_fleet)(void);
    void (*on_set_thresh)(uint16_t warn_x100, uint16_t crit_x100);
    void (*on_set_coex)(const char *mode);
    const char *(*get_coex_mode)(void);
    bool (*is_provisioned)(void);
    uint16_t (*get_primary_addr)(void);
} web_gateway_cbs_t;

int web_gateway_start(const web_gateway_cbs_t *cbs);
void web_gateway_inc_tx(void);

#endif /* NANOVIB_WEB_GATEWAY_H_ */
