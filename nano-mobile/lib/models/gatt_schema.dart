import 'dart:convert';
import 'dart:typed_data';

/// Exact 1:1 mirror of Zephyr firmware BLE GATT UUIDs and `__packed` structs
/// in `nano-app/src/ble_service.h`.
class GattUuids {
  static const String service = '8a4f0001-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String provisioning = '8a4f0002-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String samplingConfig = '8a4f0003-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String alertThresholds = '8a4f0004-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String telemetry = '8a4f0005-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String controlCommand = '8a4f0006-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String spectrumBins = '8a4f0007-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String sensorConfig = '8a4f0008-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String auxTelemetry = '8a4f0009-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String fleetSnapshot = '8a4f000a-7c3d-4e92-b1a5-2f6e9d4c1b00';
  static const String fleetCommand = '8a4f000b-7c3d-4e92-b1a5-2f6e9d4c1b00';
}

class SensorMaskBits {
  static const int gyro = 1 << 0;
  static const int hs3003 = 1 << 1;
  static const int dieTemp = 1 << 2;
  static const int lps22hb = 1 << 3;
  static const int bmm150 = 1 << 4;
  static const int light = 1 << 5;
  static const int prox = 1 << 6;
  static const int all = 0x7F;
}

class SensorConfigFlags {
  static const int ledAutoDim = 1 << 0;
  static const int gestureBleTx = 1 << 1;
  static const int proxReset = 1 << 2;
  static const int defaults = 0x07;
}

class AuxFlags {
  static const int isDark = 1 << 0;
  static const int tempWarn = 1 << 1;
  static const int bleTxOn = 1 << 2;
  static const int bmmOk = 1 << 3;
  static const int hsOk = 1 << 4;
  static const int lpsOk = 1 << 5;
  static const int apdsOk = 1 << 6;
}

class AlertFlags {
  static const int warn = 1 << 0;
  static const int crit = 1 << 1;
  static const int freqOob = 1 << 2;
  static const int hwFault = 1 << 3;
  static const int simFault = 1 << 4;
}

enum VibState {
  nominal(0, 'Nominal'),
  warning(1, 'Warning'),
  critical(2, 'Critical');

  const VibState(this.code, this.label);
  final int code;
  final String label;

  static VibState fromCode(int code) {
    return switch (code) {
      2 => VibState.critical,
      1 => VibState.warning,
      _ => VibState.nominal,
    };
  }
}

enum ControlCommand {
  stop(0),
  start(1),
  zeroCal(2),
  factoryReset(3),
  simToggle(4);

  const ControlCommand(this.code);
  final int code;

  Uint8List encode() => Uint8List.fromList([code]);
}

/// Device Provisioning characteristic (`0002`, 33 bytes packed).
class ProvisioningConfig {
  const ProvisioningConfig({
    required this.nodeId,
    required this.zone,
    required this.locked,
  });

  static const int byteLength = 33;

  final String nodeId;
  final String zone;
  final bool locked;

  static String _decodeFixedAscii(Uint8List bytes, int start, int len) {
    final slice = bytes.sublist(start, start + len);
    final nul = slice.indexOf(0);
    final end = nul == -1 ? slice.length : nul;
    return ascii.decode(slice.sublist(0, end), allowInvalid: true).trim();
  }

  static void _writeFixedAscii(Uint8List dst, int start, int len, String value) {
    final encoded = ascii.encode(value.replaceAll(RegExp(r'[^\x20-\x7E]'), ''));
    final copyLen = encoded.length < (len - 1) ? encoded.length : (len - 1);
    dst.setRange(start, start + copyLen, encoded);
  }

  Uint8List encode() {
    final out = Uint8List(byteLength);
    _writeFixedAscii(out, 0, 16, nodeId);
    _writeFixedAscii(out, 16, 16, zone);
    out[32] = locked ? 1 : 0;
    return out;
  }

  factory ProvisioningConfig.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('ProvisioningConfig expects $byteLength B, got ${raw.length}');
    }
    return ProvisioningConfig(
      nodeId: _decodeFixedAscii(raw, 0, 16),
      zone: _decodeFixedAscii(raw, 16, 16),
      locked: raw[32] != 0,
    );
  }
}

/// Sampling Config characteristic (`0003`, 5 bytes packed, little-endian).
class SamplingConfig {
  const SamplingConfig({
    required this.odrHz,
    required this.fftSize,
    required this.accelRangeG,
  });

  static const int byteLength = 5;

  final int odrHz; // 200 or 400
  final int fftSize; // 128 or 256
  final int accelRangeG; // 2, 4, 8, or 16

  SamplingConfig copyWith({int? odrHz, int? fftSize, int? accelRangeG}) {
    return SamplingConfig(
      odrHz: odrHz ?? this.odrHz,
      fftSize: fftSize ?? this.fftSize,
      accelRangeG: accelRangeG ?? this.accelRangeG,
    );
  }

  Uint8List encode() {
    final bd = ByteData(byteLength);
    bd.setUint16(0, odrHz, Endian.little);
    bd.setUint16(2, fftSize, Endian.little);
    bd.setUint8(4, accelRangeG);
    return bd.buffer.asUint8List();
  }

  factory SamplingConfig.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('SamplingConfig expects $byteLength B, got ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    return SamplingConfig(
      odrHz: bd.getUint16(0, Endian.little),
      fftSize: bd.getUint16(2, Endian.little),
      accelRangeG: bd.getUint8(4),
    );
  }
}

/// Alert Thresholds characteristic (`0004`, 12 bytes packed, little-endian).
class AlertThresholds {
  const AlertThresholds({
    required this.velWarnMms,
    required this.velCritMms,
    required this.peakFreqMinHz,
    required this.peakFreqMaxHz,
  });

  static const int byteLength = 12;

  final double velWarnMms;
  final double velCritMms;
  final int peakFreqMinHz;
  final int peakFreqMaxHz;

  AlertThresholds copyWith({
    double? velWarnMms,
    double? velCritMms,
    int? peakFreqMinHz,
    int? peakFreqMaxHz,
  }) {
    return AlertThresholds(
      velWarnMms: velWarnMms ?? this.velWarnMms,
      velCritMms: velCritMms ?? this.velCritMms,
      peakFreqMinHz: peakFreqMinHz ?? this.peakFreqMinHz,
      peakFreqMaxHz: peakFreqMaxHz ?? this.peakFreqMaxHz,
    );
  }

  Uint8List encode() {
    final bd = ByteData(byteLength);
    bd.setFloat32(0, velWarnMms, Endian.little);
    bd.setFloat32(4, velCritMms, Endian.little);
    bd.setUint16(8, peakFreqMinHz, Endian.little);
    bd.setUint16(10, peakFreqMaxHz, Endian.little);
    return bd.buffer.asUint8List();
  }

  factory AlertThresholds.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('AlertThresholds expects $byteLength B, got ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    return AlertThresholds(
      velWarnMms: bd.getFloat32(0, Endian.little),
      velCritMms: bd.getFloat32(4, Endian.little),
      peakFreqMinHz: bd.getUint16(8, Endian.little),
      peakFreqMaxHz: bd.getUint16(10, Endian.little),
    );
  }
}

/// Telemetry Stream characteristic (`0005`, 34 bytes packed, little-endian).
class TelemetryPacket {
  const TelemetryPacket({
    required this.timestampMs,
    required this.rmsVelMms,
    required this.peakFreqHz,
    required this.peakAmpMms,
    required this.crestFactor,
    required this.bandLowMms,
    required this.bandMidMms,
    required this.bandHighMms,
    required this.alertFlags,
    required this.state,
  });

  static const int byteLength = 34;

  final int timestampMs;
  final double rmsVelMms;
  final double peakFreqHz;
  final double peakAmpMms;
  final double crestFactor;
  final double bandLowMms;
  final double bandMidMms;
  final double bandHighMms;
  final int alertFlags;
  final VibState state;

  bool get simFaultActive => (alertFlags & AlertFlags.simFault) != 0;

  factory TelemetryPacket.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('TelemetryPacket expects $byteLength B, got ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    return TelemetryPacket(
      timestampMs: bd.getUint32(0, Endian.little),
      rmsVelMms: bd.getFloat32(4, Endian.little),
      peakFreqHz: bd.getFloat32(8, Endian.little),
      peakAmpMms: bd.getFloat32(12, Endian.little),
      crestFactor: bd.getFloat32(16, Endian.little),
      bandLowMms: bd.getFloat32(20, Endian.little),
      bandMidMms: bd.getFloat32(24, Endian.little),
      bandHighMms: bd.getFloat32(28, Endian.little),
      alertFlags: bd.getUint8(32),
      state: VibState.fromCode(bd.getUint8(33)),
    );
  }
}

/// Spectrum Bins characteristic (`0007`, 6 + 2*N bytes, little-endian uint16).
class SpectrumPacket {
  const SpectrumPacket({
    required this.seq,
    required this.odrHz,
    required this.binsMms,
  });

  final int seq;
  final int odrHz;
  final List<double> binsMms;

  double get maxFreqHz => odrHz / 2.0;

  factory SpectrumPacket.decode(Uint8List raw) {
    if (raw.length < 6) {
      throw FormatException('SpectrumPacket header too short: ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    final seq = bd.getUint16(0, Endian.little);
    final odrHz = bd.getUint16(2, Endian.little);
    final numBins = bd.getUint8(4);
    final scaleCode = bd.getUint8(5);
    final divisor = scaleCode == 1 ? 100.0 : 100.0;

    final expected = 6 + numBins * 2;
    if (raw.length < expected) {
      throw FormatException('SpectrumPacket expects $expected B, got ${raw.length}');
    }

    final bins = List<double>.generate(
      numBins,
      (i) => bd.getUint16(6 + i * 2, Endian.little) / divisor,
      growable: false,
    );
    return SpectrumPacket(seq: seq, odrHz: odrHz, binsMms: bins);
  }
}

/// Sensor Config characteristic (`0008`, 8 bytes packed, little-endian).
class SensorConfig {
  const SensorConfig({
    required this.sensorMask,
    required this.flags,
    required this.auxPollMs,
    required this.proxThreshold,
    required this.lightNightLux,
    required this.tempWarnC,
  });

  static const int byteLength = 8;

  final int sensorMask;
  final int flags;
  final int auxPollMs;
  final int proxThreshold;
  final int lightNightLux;
  final int tempWarnC;

  SensorConfig copyWith({
    int? sensorMask,
    int? flags,
    int? auxPollMs,
    int? proxThreshold,
    int? lightNightLux,
    int? tempWarnC,
  }) {
    return SensorConfig(
      sensorMask: sensorMask ?? this.sensorMask,
      flags: flags ?? this.flags,
      auxPollMs: auxPollMs ?? this.auxPollMs,
      proxThreshold: proxThreshold ?? this.proxThreshold,
      lightNightLux: lightNightLux ?? this.lightNightLux,
      tempWarnC: tempWarnC ?? this.tempWarnC,
    );
  }

  Uint8List encode() {
    final bd = ByteData(byteLength);
    bd.setUint8(0, sensorMask);
    bd.setUint8(1, flags);
    bd.setUint16(2, auxPollMs, Endian.little);
    bd.setUint8(4, proxThreshold);
    bd.setUint16(5, lightNightLux, Endian.little);
    bd.setUint8(7, tempWarnC);
    return bd.buffer.asUint8List();
  }

  factory SensorConfig.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('SensorConfig expects $byteLength B, got ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    return SensorConfig(
      sensorMask: bd.getUint8(0),
      flags: bd.getUint8(1),
      auxPollMs: bd.getUint16(2, Endian.little),
      proxThreshold: bd.getUint8(4),
      lightNightLux: bd.getUint16(5, Endian.little),
      tempWarnC: bd.getUint8(7),
    );
  }
}

/// Aux Telemetry characteristic (`0009`, 28 bytes packed, little-endian).
class AuxTelemetry {
  const AuxTelemetry({
    required this.gyroRmsDps,
    required this.tempC,
    required this.humidityPct,
    required this.dieTempC,
    required this.pressureHpa,
    required this.magTotalUt,
    required this.lightLux,
    required this.proxRaw,
    required this.auxFlags,
  });

  static const int byteLength = 28;

  final double gyroRmsDps;
  final double tempC;
  final double humidityPct;
  final double dieTempC;
  final double pressureHpa;
  final double magTotalUt;
  final int lightLux;
  final int proxRaw;
  final int auxFlags;

  bool get isDark => (auxFlags & AuxFlags.isDark) != 0;
  bool get tempWarn => (auxFlags & AuxFlags.tempWarn) != 0;
  bool get bleTxOn => (auxFlags & AuxFlags.bleTxOn) != 0;

  factory AuxTelemetry.decode(Uint8List raw) {
    if (raw.length < byteLength) {
      throw FormatException('AuxTelemetry expects $byteLength B, got ${raw.length}');
    }
    final bd = ByteData.sublistView(raw);
    return AuxTelemetry(
      gyroRmsDps: bd.getFloat32(0, Endian.little),
      tempC: bd.getFloat32(4, Endian.little),
      humidityPct: bd.getFloat32(8, Endian.little),
      dieTempC: bd.getFloat32(12, Endian.little),
      pressureHpa: bd.getFloat32(16, Endian.little),
      magTotalUt: bd.getFloat32(20, Endian.little),
      lightLux: bd.getUint16(24, Endian.little),
      proxRaw: bd.getUint8(26),
      auxFlags: bd.getUint8(27),
    );
  }
}

/// 16-byte compact Mesh node entry inside GATT `000A` Fleet Snapshot.
class FleetNodeEntry {
  const FleetNodeEntry({
    required this.addr,
    required this.rmsVelMms,
    required this.peakFreqHz,
    required this.tempC,
    required this.state,
    required this.alertFlags,
    required this.lightPct,
    required this.rssi,
    required this.ageS,
    required this.seq,
    required this.rxCount,
  });

  static const int byteLength = 16;

  final int addr;
  final double rmsVelMms;
  final double peakFreqHz;
  final int tempC;
  final VibState state;
  final int alertFlags;
  final int lightPct;
  final int rssi;
  final int ageS;
  final int seq;
  final int rxCount;

  String get addrHex => '0x${addr.toRadixString(16).padLeft(4, '0').toUpperCase()}';

  bool get isGatewayLike => rmsVelMms == 0.0 && peakFreqHz == 0.0 && tempC == 0;

  factory FleetNodeEntry.decode(Uint8List raw, int offset) {
    final bd = ByteData.sublistView(raw, offset, offset + byteLength);
    return FleetNodeEntry(
      addr: bd.getUint16(0, Endian.little),
      rmsVelMms: bd.getUint16(2, Endian.little) / 100.0,
      peakFreqHz: bd.getUint16(4, Endian.little) / 10.0,
      tempC: bd.getInt8(6),
      state: VibState.fromCode(bd.getUint8(7)),
      alertFlags: bd.getUint8(8),
      lightPct: bd.getUint8(9),
      rssi: bd.getInt8(10),
      ageS: bd.getUint8(11),
      seq: bd.getUint16(12, Endian.little),
      rxCount: bd.getUint16(14, Endian.little),
    );
  }
}

/// Fleet Snapshot characteristic (`000A`, 2 + count * 16 bytes packed).
class FleetSnapshot {
  const FleetSnapshot({
    required this.seqGapsTotal,
    required this.entries,
  });

  static const int defaultGroupAddr = 0xC001;

  final int seqGapsTotal;
  final List<FleetNodeEntry> entries;

  factory FleetSnapshot.decode(Uint8List raw) {
    if (raw.length < 2) {
      throw FormatException('FleetSnapshot too short: ${raw.length}');
    }
    final count = raw[0];
    final gaps = raw[1];
    final expected = 2 + count * FleetNodeEntry.byteLength;
    if (raw.length < expected) {
      throw FormatException('FleetSnapshot expects $expected B, got ${raw.length}');
    }
    final list = List<FleetNodeEntry>.generate(
      count,
      (i) => FleetNodeEntry.decode(raw, 2 + i * FleetNodeEntry.byteLength),
      growable: false,
    );
    return FleetSnapshot(seqGapsTotal: gaps, entries: list);
  }
}

/// Fleet Command characteristic (`000B`, 7 bytes packed, little-endian).
class FleetCommand {
  const FleetCommand({
    required this.targetAddr,
    required this.cmd,
    this.warnMms = 0,
    this.critMms = 0,
  });

  static const int byteLength = 7;
  static const int cmdHealthGet = 0x01;
  static const int cmdSetThresh = 0x02;

  final int targetAddr;
  final int cmd;
  final double warnMms;
  final double critMms;

  Uint8List encode() {
    final bd = ByteData(byteLength);
    bd.setUint16(0, targetAddr, Endian.little);
    bd.setUint8(2, cmd);
    bd.setUint16(3, (warnMms * 100.0).round().clamp(0, 65535), Endian.little);
    bd.setUint16(5, (critMms * 100.0).round().clamp(0, 65535), Endian.little);
    return bd.buffer.asUint8List();
  }
}

/// Machine presets matching the Ostinato VX-01 reference UI.
enum MachinePreset {
  pump(
    label: 'Pump · 1,450 rpm',
    machineName: 'Pump P-204',
    f1Hz: 24.2,
    baseRms: 1.8,
    oneX: 1.6,
    baseCrest: 2.9,
    baseHf: 0.08,
    faultRms: 4.6,
    faultCrest: 4.8,
    faultHf: 0.42,
    faultFreqHz: 87.0,
    faultAmp: 2.40,
  ),
  fan(
    label: 'Fan · 980 rpm',
    machineName: 'Fan F-118',
    f1Hz: 16.3,
    baseRms: 1.4,
    oneX: 1.2,
    baseCrest: 2.6,
    baseHf: 0.06,
    faultRms: 3.9,
    faultCrest: 4.4,
    faultHf: 0.36,
    faultFreqHz: 58.7,
    faultAmp: 1.95,
  ),
  motor(
    label: 'Motor · 2,950 rpm',
    machineName: 'Motor M-301',
    f1Hz: 49.2,
    baseRms: 2.2,
    oneX: 2.0,
    baseCrest: 3.2,
    baseHf: 0.10,
    faultRms: 5.4,
    faultCrest: 5.2,
    faultHf: 0.48,
    faultFreqHz: 177.1,
    faultAmp: 2.85,
  );

  const MachinePreset({
    required this.label,
    required this.machineName,
    required this.f1Hz,
    required this.baseRms,
    required this.oneX,
    required this.baseCrest,
    required this.baseHf,
    required this.faultRms,
    required this.faultCrest,
    required this.faultHf,
    required this.faultFreqHz,
    required this.faultAmp,
  });

  final String label;
  final String machineName;
  final double f1Hz;
  final double baseRms;
  final double oneX;
  final double baseCrest;
  final double baseHf;
  final double faultRms;
  final double faultCrest;
  final double faultHf;
  final double faultFreqHz;
  final double faultAmp;
}
