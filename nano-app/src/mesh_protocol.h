/*
 * Shared NanoVib BLE Mesh Vendor Model Protocol & GATT Fleet Bridge Contract
 *
 * Byte-for-byte identical between:
 *   - Zephyr RTOS (Arduino Nano 33 BLE Sense Rev 2: nano-app)
 *   - ESP-IDF v6.0 (ESP32-S3 / ESP32: nano-s3)
 *
 * Note: CID 0xFFFF is the Bluetooth SIG unassigned test Company ID for R&D.
 * Replace with your assigned SIG Company ID before commercial production.
 *
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef NANOVIB_MESH_PROTOCOL_H_
#define NANOVIB_MESH_PROTOCOL_H_

#include <stdint.h>

#define NANOVIB_MESH_CID            0xFFFFU
#define NANOVIB_VND_MODEL_ID_SERVER 0x0001U
#define NANOVIB_DEFAULT_GROUP_ADDR  0xC001U

/* 3-byte vendor opcode IDs (0xC0..0xFF) */
#define NANOVIB_OP_ID_HEALTH_STATUS 0xC0U
#define NANOVIB_OP_ID_HEALTH_GET    0xC1U
#define NANOVIB_OP_ID_SET_THRESH    0xC2U

/* Bit layout of nanovib_mesh_health_t.state_flags:
 *   bits 0..1: ISO state (0=Nominal, 1=Warning, 2=Critical)
 *   bits 2..6: alert_flags (BIT0=warn, BIT1=crit, BIT2=freq_oob, BIT3=fault, BIT4=sim)
 *   bit  7:    is_dark ambient light indicator
 */
#define NANOVIB_SF_STATE(sf)      ((uint8_t)((sf) & 0x03U))
#define NANOVIB_SF_FLAGS(sf)      ((uint8_t)(((sf) >> 2) & 0x1FU))
#define NANOVIB_SF_IS_DARK(sf)    ((uint8_t)(((sf) >> 7) & 0x01U))
#define NANOVIB_SF_PACK(st, fl, dk) \
    ((uint8_t)(((st) & 0x03U) | (((fl) & 0x1FU) << 2) | (((dk) & 0x01U) << 7)))

/*
 * Truly unsegmented 8-byte health & vibration summary:
 *   3-byte vendor opcode + 8-byte payload = 11 bytes exact Access PDU!
 * Zero segmentation, zero -EBUSY on single-radio Mesh nodes.
 */
typedef struct __attribute__((packed)) {
    uint16_t rms_vel_x100;  /* ISO 10816 RMS velocity in 0.01 mm/s */
    uint16_t peak_freq_x10; /* Dominant peak frequency in 0.1 Hz */
    int8_t   temp_c;        /* Ambient/bearing temp in deg C */
    uint8_t  state_flags;   /* Packed state(2b) | alert_flags(5b) | is_dark(1b) */
    uint8_t  light_pct;     /* Scaled ambient light 0..100% */
    uint8_t  seq;           /* Rolling 0..255 sequence counter (wrap-safe gap check) */
} nanovib_mesh_health_t;

/* 4-byte one-to-many threshold update payload (3 + 4 = 7 B unsegmented) */
typedef struct __attribute__((packed)) {
    uint16_t warn_x100;     /* Warning threshold in 0.01 mm/s */
    uint16_t crit_x100;     /* Critical threshold in 0.01 mm/s */
} nanovib_mesh_thresh_t;

/* --- Shared GATT Fleet Bridge Contract (Chars 000A & 000B) --- */

#define NANOVIB_FLEET_GATT_MAX_NODES 12U

#define NANOVIB_FLEET_CMD_HEALTH_GET 0x01U
#define NANOVIB_FLEET_CMD_SET_THRESH 0x02U

/* 16-byte compact fleet entry exposed over GATT 000A (unchanged for nano-mobile) */
typedef struct __attribute__((packed)) {
    uint16_t addr;          /* Mesh unicast address (LE) */
    uint16_t rms_vel_x100;  /* ISO 10816 RMS velocity in 0.01 mm/s */
    uint16_t peak_freq_x10; /* Dominant peak frequency in 0.1 Hz */
    int8_t   temp_c;        /* deg C */
    uint8_t  state;         /* 0=Nominal, 1=Warning, 2=Critical */
    uint8_t  alert_flags;   /* ALERT_FLAG_* */
    uint8_t  light_pct;     /* 0..100 */
    int8_t   rssi;          /* dBm (0 for self) */
    uint8_t  age_s;         /* Seconds since last rx (clamped 0..255) */
    uint16_t seq;           /* Last received sequence counter */
    uint16_t rx_count;      /* Received packet count (saturating 0..65535) */
} nanovib_fleet_entry_t;

/* Variable-length GATT 000A payload: 2 B header + count * 16 B (max 194 B) */
typedef struct __attribute__((packed)) {
    uint8_t count;          /* Valid entries in entries[] */
    uint8_t seq_gaps_total; /* Total seq gaps across cached nodes (0..255) */
    nanovib_fleet_entry_t entries[NANOVIB_FLEET_GATT_MAX_NODES];
} nanovib_fleet_pkt_t;

/* 7-byte GATT 000B Fleet Command payload (Write) */
typedef struct __attribute__((packed)) {
    uint16_t target_addr;   /* 0xC001 = fleet broadcast, or unicast e.g. 0x0004 */
    uint8_t  cmd;           /* NANOVIB_FLEET_CMD_* */
    uint16_t warn_x100;     /* Used by SET_THRESH */
    uint16_t crit_x100;     /* Used by SET_THRESH */
} nanovib_fleet_cmd_t;

_Static_assert(sizeof(nanovib_mesh_health_t) == 8,
               "nanovib_mesh_health_t must be exactly 8 B (3+8=11 B unsegmented)");
_Static_assert(sizeof(nanovib_mesh_thresh_t) == 4,
               "nanovib_mesh_thresh_t must be exactly 4 B");
_Static_assert(sizeof(nanovib_fleet_entry_t) == 16,
               "nanovib_fleet_entry_t must be exactly 16 B");
_Static_assert(sizeof(nanovib_fleet_pkt_t) == 194,
               "nanovib_fleet_pkt_t must be exactly 194 B");
_Static_assert(sizeof(nanovib_fleet_cmd_t) == 7,
               "nanovib_fleet_cmd_t must be exactly 7 B");

#endif /* NANOVIB_MESH_PROTOCOL_H_ */
