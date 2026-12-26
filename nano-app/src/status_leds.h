/*
 * Phase 6: Non-blocking Dual-LED Status State Machine
 *
 * RGB LED (led0=Red, led1=Green, led2=Blue) signals machine/vibration health.
 * Built-in Yellow LED (led3) signals BLE radio/TX state.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_STATUS_LEDS_H_
#define NANO_APP_STATUS_LEDS_H_

#include <stdbool.h>
#include <stdint.h>

enum led_vib_mode {
	LED_VIB_NOMINAL = 0,
	LED_VIB_WARNING = 1,
	LED_VIB_CRITICAL = 2,
	LED_VIB_FAULT = 3,
};

enum led_ble_mode {
	LED_BLE_OFF = 0,
	LED_BLE_ADVERTISING = 1,
	LED_BLE_CONNECTED = 2,
};

int status_leds_init(void);
void status_leds_set_vib(enum led_vib_mode mode);
void status_leds_set_ble(enum led_ble_mode mode);
void status_leds_set_night_dim(bool enabled);
void status_leds_flash_confirm(void);

#endif /* NANO_APP_STATUS_LEDS_H_ */
