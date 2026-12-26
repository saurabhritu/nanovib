/*
 * Static lock-free SPSC (Single-Producer, Single-Consumer) ring buffer for
 * 3-axis accelerometer samples on ARM Cortex-M4F.
 *
 * Design notes:
 *  - Capacity is fixed at 128U (power of 2) with uint8_t free-running indices.
 *  - Occupancy is computed via unsigned modulo-256 subtraction:
 *      count = (uint8_t)(head - tail)
 *    which remains exact across uint8_t wraparound (0..255) for 0..128 items.
 *  - Slot indexing uses bitmasking (index & SPSC_RING_MASK).
 *  - k_spinlock + compiler_barrier() prevent reordering and guarantee clean
 *    producer/consumer handoff under Zephyr preemption.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANO_APP_SPSC_RING_H_
#define NANO_APP_SPSC_RING_H_

#include <stdbool.h>
#include <stdint.h>
#include <zephyr/kernel.h>
#include <zephyr/sys/barrier.h>

#define SPSC_RING_CAPACITY 128U
#define SPSC_RING_MASK     (SPSC_RING_CAPACITY - 1U)

BUILD_ASSERT((SPSC_RING_CAPACITY & SPSC_RING_MASK) == 0U,
	     "SPSC_RING_CAPACITY must be a power of 2");
BUILD_ASSERT(SPSC_RING_CAPACITY <= 128U,
	     "uint8_t wrap-safe occupancy supports capacity up to 128U");

struct imu_sample {
	uint32_t timestamp_us;
	float ax;
	float ay;
	float az;
};

struct spsc_ring {
	struct imu_sample buf[SPSC_RING_CAPACITY];
	struct k_spinlock lock;
	uint8_t head;
	uint8_t tail;
	uint8_t high_watermark;
	uint32_t dropped;
};

static inline void spsc_ring_init(struct spsc_ring *r)
{
	r->head = 0U;
	r->tail = 0U;
	r->high_watermark = 0U;
	r->dropped = 0U;
	r->lock = (struct k_spinlock){};
	compiler_barrier();
}

static inline uint8_t spsc_ring_count_locked(const struct spsc_ring *r)
{
	return (uint8_t)(r->head - r->tail);
}

static inline bool spsc_ring_push(struct spsc_ring *r,
				  const struct imu_sample *sample)
{
	k_spinlock_key_t key = k_spin_lock(&r->lock);
	uint8_t count = spsc_ring_count_locked(r);

	if (count >= SPSC_RING_CAPACITY) {
		r->dropped++;
		k_spin_unlock(&r->lock, key);
		return false;
	}

	r->buf[r->head & SPSC_RING_MASK] = *sample;
	compiler_barrier();
	r->head = (uint8_t)(r->head + 1U);

	count = (uint8_t)(count + 1U);
	if (count > r->high_watermark) {
		r->high_watermark = count;
	}

	k_spin_unlock(&r->lock, key);
	return true;
}

static inline bool spsc_ring_pop(struct spsc_ring *r, struct imu_sample *out)
{
	k_spinlock_key_t key = k_spin_lock(&r->lock);

	if (spsc_ring_count_locked(r) == 0U) {
		k_spin_unlock(&r->lock, key);
		return false;
	}

	*out = r->buf[r->tail & SPSC_RING_MASK];
	compiler_barrier();
	r->tail = (uint8_t)(r->tail + 1U);

	k_spin_unlock(&r->lock, key);
	return true;
}

static inline uint8_t spsc_ring_pop_batch(struct spsc_ring *r,
					  struct imu_sample *dst,
					  uint8_t max_items)
{
	k_spinlock_key_t key = k_spin_lock(&r->lock);
	uint8_t count = spsc_ring_count_locked(r);
	uint8_t to_read = (count < max_items) ? count : max_items;

	for (uint8_t i = 0U; i < to_read; i++) {
		dst[i] = r->buf[r->tail & SPSC_RING_MASK];
		r->tail = (uint8_t)(r->tail + 1U);
	}

	compiler_barrier();
	k_spin_unlock(&r->lock, key);
	return to_read;
}

static inline void spsc_ring_snapshot_stats(struct spsc_ring *r,
					    uint8_t *peak_out,
					    uint32_t *dropped_out,
					    bool reset_peak)
{
	k_spinlock_key_t key = k_spin_lock(&r->lock);

	if (peak_out != NULL) {
		*peak_out = r->high_watermark;
	}
	if (dropped_out != NULL) {
		*dropped_out = r->dropped;
	}
	if (reset_peak) {
		r->high_watermark = spsc_ring_count_locked(r);
	}

	k_spin_unlock(&r->lock, key);
}

#endif /* NANO_APP_SPSC_RING_H_ */
