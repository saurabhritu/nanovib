/*
 * Phase 6: Non-blocking Dual-LED Status State Machine
 *
 * Driven by a 100 ms delayable work item so sensor/DSP/BLE threads never block.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#include "status_leds.h"

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/atomic.h>

static const struct gpio_dt_spec g_red = GPIO_DT_SPEC_GET(DT_ALIAS(led0), gpios);
static const struct gpio_dt_spec g_grn = GPIO_DT_SPEC_GET(DT_ALIAS(led1), gpios);
static const struct gpio_dt_spec g_blu = GPIO_DT_SPEC_GET(DT_ALIAS(led2), gpios);
static const struct gpio_dt_spec g_yel = GPIO_DT_SPEC_GET(DT_ALIAS(led3), gpios);

static atomic_t g_vib_mode = ATOMIC_INIT(LED_VIB_NOMINAL);
static atomic_t g_ble_mode = ATOMIC_INIT(LED_BLE_OFF);
static atomic_t g_night_dim;
static atomic_t g_confirm_ticks;
static uint32_t g_tick; /* 100 ms per tick */

static void set_rgb(bool r, bool g, bool b)
{
	(void)gpio_pin_set_dt(&g_red, r ? 1 : 0);
	(void)gpio_pin_set_dt(&g_grn, g ? 1 : 0);
	(void)gpio_pin_set_dt(&g_blu, b ? 1 : 0);
}

static void led_tick_fn(struct k_work *work);
static K_WORK_DELAYABLE_DEFINE(g_led_work, led_tick_fn);

static void led_tick_fn(struct k_work *work)
{
	ARG_UNUSED(work);

	uint32_t t = g_tick++;
	bool dim = (atomic_get(&g_night_dim) != 0);

	/* Confirmation triple-flash overrides normal patterns briefly */
	atomic_val_t conf = atomic_get(&g_confirm_ticks);

	if (conf > 0) {
		atomic_dec(&g_confirm_ticks);
		bool on = ((conf & 1) != 0);

		set_rgb(false, on, on); /* Cyan */
		(void)gpio_pin_set_dt(&g_yel, on ? 1 : 0);
		k_work_schedule(&g_led_work, K_MSEC(100));
		return;
	}

	/* --- RGB LED: Vibration / System Health --- */
	enum led_vib_mode vm = (enum led_vib_mode)atomic_get(&g_vib_mode);

	switch (vm) {
	case LED_VIB_FAULT:
		/* Red / Blue alternating fault pattern */
		set_rgb((t & 2U) == 0U, false, (t & 2U) != 0U);
		break;
	case LED_VIB_CRITICAL:
		/* Red fast strobe (100 ms on / 100 ms off) */
		set_rgb((t & 1U) == 0U, false, false);
		break;
	case LED_VIB_WARNING: {
		/* Amber double-blink every 1 s */
		uint32_t ph = t % 10U;
		bool on = (ph == 0U || ph == 2U);

		set_rgb(on, on, false);
		break;
	}
	default:
		/* Nominal: Green heartbeat (100 ms pulse every 2 s; off if dark dim) */
		if (dim) {
			set_rgb(false, (t % 40U) == 0U, false);
		} else {
			set_rgb(false, (t % 20U) == 0U, false);
		}
		break;
	}

	/* --- Yellow LED: BLE Radio / Connection --- */
	enum led_ble_mode bm = (enum led_ble_mode)atomic_get(&g_ble_mode);

	switch (bm) {
	case LED_BLE_CONNECTED:
		(void)gpio_pin_set_dt(&g_yel, dim ? ((t % 10U) == 0U ? 1 : 0) : 1);
		break;
	case LED_BLE_ADVERTISING:
		/* Slow blink: 100 ms on every 1 s */
		(void)gpio_pin_set_dt(&g_yel, (t % 10U) == 0U ? 1 : 0);
		break;
	default:
		(void)gpio_pin_set_dt(&g_yel, 0);
		break;
	}

	k_work_schedule(&g_led_work, K_MSEC(100));
}

int status_leds_init(void)
{
	if (!gpio_is_ready_dt(&g_red) || !gpio_is_ready_dt(&g_grn) ||
	    !gpio_is_ready_dt(&g_blu) || !gpio_is_ready_dt(&g_yel)) {
		return -ENODEV;
	}

	(void)gpio_pin_configure_dt(&g_red, GPIO_OUTPUT_INACTIVE);
	(void)gpio_pin_configure_dt(&g_grn, GPIO_OUTPUT_INACTIVE);
	(void)gpio_pin_configure_dt(&g_blu, GPIO_OUTPUT_INACTIVE);
	(void)gpio_pin_configure_dt(&g_yel, GPIO_OUTPUT_INACTIVE);

	k_work_schedule(&g_led_work, K_MSEC(100));
	return 0;
}

void status_leds_set_vib(enum led_vib_mode mode)
{
	atomic_set(&g_vib_mode, (atomic_val_t)mode);
}

void status_leds_set_ble(enum led_ble_mode mode)
{
	atomic_set(&g_ble_mode, (atomic_val_t)mode);
}

void status_leds_set_night_dim(bool enabled)
{
	atomic_set(&g_night_dim, enabled ? 1 : 0);
}

void status_leds_flash_confirm(void)
{
	atomic_set(&g_confirm_ticks, 6); /* 3 fast cyan+yellow flashes */
}
