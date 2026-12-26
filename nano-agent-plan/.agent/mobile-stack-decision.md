# Mobile Companion App Decision: Flutter vs Kotlin Multiplatform (KMP)

**Status:** Finalized — **Flutter + `flutter_reactive_ble`** (BSD-3-Clause, commercial-safe)  
**Target:** BLE GATT companion app in `~/Code/nano-mobile` for the Arduino Nano 33 BLE Sense Rev 2 (Zephyr RTOS peripheral)

## Context & Requirements

From [pdr.md](pdr.md), our mobile app needs to:

1. Scan and filter BLE peripherals by a custom 128-bit **Vibration Monitoring Service UUID** (with RSSI and provisioned/unprovisioned status).
2. Connect, handle SMP pairing/bonding, negotiate **MTU exchange**, and subscribe to **BLE GATT notifications** (Telemetry Stream) plus read/write config characteristics.
3. Serialize/deserialize compact **little-endian binary structs** (`__packed` C structs on nRF52840 ↔ mobile byte buffers).
4. Plot **real-time vibration telemetry** (RMS sparklines, peak frequency, alert badges) smoothly at live notification rates.
5. Support **OTA firmware updates** (MCUboot + MCUmgr over BLE) later in Phase 4/5.
6. Run on both **Android and iOS** from a single engineering effort.

## Head-to-Head Comparison

| Criterion | Flutter (Dart) | Kotlin Multiplatform (KMP + Compose Multiplatform) |
| --- | --- | --- |
| **BLE Stack Maturity & Licensing** | **Strong (with `flutter_reactive_ble`).** `flutter_reactive_ble` is **BSD-3-Clause** (free for commercial & closed-source use), actively maintained by Philips Hue (`meethue.com`), with mature stream-based APIs on Android & iOS. *(Avoid `flutter_blue_plus` 2.x for commercial use—it moved to a dual license requiring a paid commercial fee starting around \$999+; `1.36.8` was the last BSD-3-Clause release.)* | **Good, improving.** `Kable` (JuulLabs) or Nordic's `Kotlin-BLE-Library` (Android-first; iOS KMP support still less uniform for edge cases like bonding/MTU/MCUmgr). |
| **MCUmgr / Zephyr OTA** | **Strong.** `mcumgr_flutter` (wrapping Nordic's official Android/iOS MCUmgr SDKs) exists out of the box. | **Requires native interop.** You typically wrap `mcumgr-android` and `mcumgr-ios` yourself with `expect`/`actual` bindings. |
| **Binary Struct Serialization** | `dart:typed_data` (`ByteData`, `Uint8List`, `Endian.little`) is crisp, zero-dependency, and maps 1:1 to C `__packed` structs. | `kotlinx.io` / manual `ByteArray` bit-shifting works well, slightly more boilerplate for IEEE-754 floats across JVM/Native. |
| **Real-Time Charting** | `fl_chart` or `CustomPainter` renders 60 fps live sparklines effortlessly on both platforms. | Compose Multiplatform Canvas works well, fewer mature turnkey charting libraries than Flutter. |
| **iOS Tooling & Iteration** | Hot reload on both iOS/Android; single UI codebase. | Stronger if you already write native Android/Kotlin; iOS debugging & CoreBluetooth interop through Kotlin/Native takes more setup. |
| **Learning Curve / Ecosystem** | Dart is very easy to pick up for C/embedded engineers; huge pool of BLE + Zephyr reference apps. | Great if you want to stay strictly in Kotlin/Jetpack Compose and reuse Android code. |
| **Background / Platform-Specific BLE** | Handled via mature plugins (with platform manifest/Info.plist permissions). | Full native control when you write `expect`/`actual` per platform. |

## Decision: **Flutter + `flutter_reactive_ble`**

For a **hardware + Zephyr RTOS companion app**, **Flutter** paired with **`flutter_reactive_ble`** is the best fit:

1. **Permissive open-source licensing + enterprise backing:** `flutter_reactive_ble` is **BSD-3-Clause** (safe for commercial and personal apps) and maintained by Philips Hue (`meethue.com`). We intentionally **do not** use `flutter_blue_plus` due to its dual/commercial licensing change (free only for personal/nonprofit/edu; paid license for for-profit use).
2. **Clean OTA story (`mcumgr_flutter`):** `mcumgr_flutter` has no dependency on either `flutter_blue_plus` or `flutter_reactive_ble`—it wraps Nordic's official Android/iOS MCUmgr SDKs directly and only needs the connected device ID (MAC on Android, UUID on iOS).
3. **Reactive stream architecture & binary structs:** Continuous BLE telemetry notifications map naturally to Dart streams, and `ByteData` (`Endian.little`) matches Zephyr `__packed` C structs 1:1.
4. **Fast bench-test feedback loop:** Hot reload lets us tweak UUIDs, packet decoders, and live RMS threshold UI while shaking the Nano 33 BLE Sense Rev 2 on the desk.

### Key `flutter_reactive_ble` Trade-Offs & Design Workarounds

1. **No explicit bonding/pairing API (`createBond`):** Pairing/SMP triggers implicitly when reading or writing an encrypted characteristic (`BT_GATT_PERM_READ_ENCRYPT` / `BT_GATT_PERM_WRITE_ENCRYPT`). There is no programmatic control to inspect or clear stale bonds on Android.
2. **No 2M PHY API:** Dart cannot request a PHY switch. **Workaround:** Request 2M PHY from the **Zephyr nRF52840 peripheral** (`bt_conn_le_phy_update`) after connect and let the phone OS negotiate.
3. **Android & iOS only (no macOS/desktop/web):** Also call `requestMtu()` conditionally on **Android only** (iOS negotiates automatically) and **after** service discovery settles to avoid Android GATT race conditions.
4. **Desktop/web alternative (if ever needed):** `universal_ble` (BSD-3-Clause, Navideck) adds macOS/Windows/Linux/Web support.

### When to Choose KMP Instead

Choose **Kotlin Multiplatform** only if:
- You already have strong Kotlin/Jetpack Compose experience and want zero Dart in your stack, **or**
- Android is your primary target and iOS support is strictly secondary/later.

## Status

- **Confirmed:** Flutter + `flutter_reactive_ble` (BSD-3-Clause) — note that [pdr.md](pdr.md) still mentions `flutter_blue_plus` in Phase 5; this document supersedes that plugin choice.
- No mobile code is needed yet—keep `~/Code/nano-mobile` clean until the Zephyr BLE GATT contract (Phase 4) is defined and tested with **nRF Connect for Mobile**.
