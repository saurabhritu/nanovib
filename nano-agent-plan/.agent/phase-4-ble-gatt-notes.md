# Phase 4: BLE GATT Schema, NVS Persistence, SMP Security & 2M PHY

**Goal:** Turn the Phase 3 DSP firmware into a full **BLE 5 peripheral** exposing the 6-characteristic **Vibration Monitoring Service**, persisting configuration and calibration in **NVS flash (`settings`)**, enforcing **SMP encryption/bonding** (compatible with `flutter_reactive_ble`), initiating **2M PHY** from the nRF52840, and streaming live **ISO 10816 velocity (`mm/s`)** telemetry + **on-demand FFT spectrum bins**.

## Custom 128-bit UUIDs

Base UUID: `8a4f0000-7c3d-4e92-b1a5-2f6e9d4c1b00`

| Short ID | Name | Properties | Permissions | Size |
| --- | --- | --- | --- | --- |
| `0001` | **Vibration Monitoring Service** | Primary Service | — | — |
| `0002` | **Device Provisioning** | `Read`, `Write` | `READ_ENCRYPT`, `WRITE_ENCRYPT` | `33 B` |
| `0003` | **Sampling Config** | `Read`, `Write` | `READ_ENCRYPT`, `WRITE_ENCRYPT` | `5 B` |
| `0004` | **Alert Thresholds** | `Read`, `Write` | `READ_ENCRYPT`, `WRITE_ENCRYPT` | `12 B` |
| `0005` | **Telemetry Stream** | `Read`, `Notify` | `READ` | `34 B` |
| `0006` | **Control Command** | `Write` | `WRITE_ENCRYPT` | `1 B` |
| `0007` | **Spectrum Bins** | `Notify` | — | `6 + 2×N` B (up to `132 B`) |

## Packed Little-Endian Payloads (1:1 with Dart `ByteData` / `Endian.little`)

### 1. Device Provisioning (`0002`, 33 bytes)
```c
struct __packed ble_provisioning_cfg {
    char    node_id[16];  /* null-padded ASCII, default "VX-01-014" */
    char    zone[16];     /* null-padded ASCII, default "Zone B" */
    uint8_t locked;       /* 0 = unlocked, 1 = commissioned/locked */
};
```

### 2. Sampling Config (`0003`, 5 bytes)
```c
struct __packed ble_sampling_cfg {
    uint16_t odr_hz;         /* 200 or 400 (default 400) */
    uint16_t fft_size;       /* 128 or 256 (default 128) */
    uint8_t  accel_range_g;  /* 2, 4, 8, or 16 (default 4) */
};
```

### 3. Alert Thresholds (`0004`, 12 bytes)
```c
struct __packed ble_alert_thresholds {
    float    vel_warn_mms;     /* default 2.8 (ISO 10816 B/C) */
    float    vel_crit_mms;     /* default 7.1 (ISO 10816 C/D) */
    uint16_t peak_freq_min_hz; /* default 10 */
    uint16_t peak_freq_max_hz; /* default 200 */
};
```

### 4. Telemetry Stream (`0005`, 34 bytes)
```c
struct __packed ble_telemetry_pkt {
    uint32_t timestamp_ms;   /* k_uptime_get_32() */
    float    rms_vel_mms;    /* ISO 10816 RMS velocity (10 Hz .. Nyquist) */
    float    peak_freq_hz;   /* Dominant peak frequency */
    float    peak_amp_mms;   /* Window-corrected velocity peak */
    float    crest_factor;   /* Time-domain crest factor */
    float    band_low_mms;   /* 10 - 50 Hz band RMS */
    float    band_mid_mms;   /* 50 - 125 Hz band RMS */
    float    band_high_mms;  /* 125 - Nyquist band RMS */
    uint8_t  alert_flags;    /* BIT0=warn, BIT1=crit, BIT2=freq_oob, BIT3=fault, BIT4=sim */
    uint8_t  state;          /* 0=Nominal, 1=Warning, 2=Critical */
};
```

### 5. Control Command (`0006`, 1 byte)
- `0` = Stop acquisition
- `1` = Start acquisition
- `2` = Zero-calibrate current resting DC bias (saves `zero_ax/ay/az` to NVS)
- `3` = Factory reset all config & thresholds to defaults (saves to NVS)
- `4` = Toggle synthetic bearing-wear fault injection (for bench/mobile UI testing!)

### 6. Spectrum Bins (`0007`, variable up to 132 bytes)
```c
struct __packed ble_spectrum_pkt {
    uint16_t seq;            /* incrementing frame sequence number */
    uint16_t odr_hz;         /* active sample rate (Nyquist = odr_hz / 2) */
    uint8_t  num_bins;       /* 63 bins (capped to fit 1 BLE 2M PHY notify) */
    uint8_t  scale_x100_mms; /* 1 -> unit is 0.01 mm/s (range 0..655.35 mm/s) */
    uint16_t bins[63];       /* little-endian quantized velocity spectrum */
};
```
*Only computed and notified when a BLE client actually subscribes to CCCD `0007`!*

## Key Engineering Decisions
- **ISO 10816 10 Hz cutoff for velocity:** Converting acceleration $A_k$ to velocity $V_k = \frac{A_k}{2\pi f_k}\cdot 1000$ divides by frequency; starting velocity RMS/peak at **`10 Hz`** (`k_min = ceil(10 / bin_hz)`) avoids amplifying low-frequency DC/tilt noise.
- **`arm_cmplx_mag_squared_f32`:** Replaces 63 per-bin `VSQRT.F32` calls and the redundant `arm_scale_f32` + `arm_dot_prod_f32` round-trip with power-domain math (`P[k] = Re² + Im²`).
- **SMP + `flutter_reactive_ble` compatibility:** Encrypted read/write permissions trigger implicit OS pairing/bonding (Just Works for headless node).
- **2M PHY initiated from Zephyr:** `bt_conn_le_phy_update()` requests 2M PHY right on connect because `flutter_reactive_ble` has no Dart PHY API.
- **NVS storage:** Uses the existing 32 KB `storage_partition` at `0xf8000` (defined in `zephyr.dts`).
- **MCUboot / MCUmgr note:** Intentionally kept out of Phase 4's default `prj.conf` so standard USB `bossac` flashing (`code_partition` @ `0x10000`) continues working without requiring an SWD debugger to flash MCUboot first. We can add a dedicated `mcuboot.conf` + `sysbuild` overlay when preparing field OTA builds.
