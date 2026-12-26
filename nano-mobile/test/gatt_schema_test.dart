import 'dart:typed_data';

import 'package:flutter_test/flutter_test.dart';
import 'package:nano_mobile/models/gatt_schema.dart';

void main() {
  test('ProvisioningConfig matches Zephyr 33 B packed layout', () {
    const cfg = ProvisioningConfig(
      nodeId: 'VX-01-014',
      zone: 'Zone B',
      locked: true,
    );
    final raw = cfg.encode();
    expect(raw.length, 33);
    final dec = ProvisioningConfig.decode(raw);
    expect(dec.nodeId, 'VX-01-014');
    expect(dec.zone, 'Zone B');
    expect(dec.locked, isTrue);
  });

  test('SamplingConfig matches Zephyr 5 B little-endian layout', () {
    const cfg = SamplingConfig(odrHz: 400, fftSize: 256, accelRangeG: 8);
    final raw = cfg.encode();
    expect(raw.length, 5);
    expect(raw, [0x90, 0x01, 0x00, 0x01, 0x08]);
    final dec = SamplingConfig.decode(raw);
    expect(dec.odrHz, 400);
    expect(dec.fftSize, 256);
    expect(dec.accelRangeG, 8);
  });

  test('AlertThresholds matches Zephyr 12 B little-endian layout', () {
    const thr = AlertThresholds(
      velWarnMms: 2.8,
      velCritMms: 7.1,
      peakFreqMinHz: 10,
      peakFreqMaxHz: 200,
    );
    final raw = thr.encode();
    expect(raw.length, 12);
    final dec = AlertThresholds.decode(raw);
    expect(dec.velWarnMms, closeTo(2.8, 1e-5));
    expect(dec.velCritMms, closeTo(7.1, 1e-5));
    expect(dec.peakFreqMinHz, 10);
    expect(dec.peakFreqMaxHz, 200);
  });

  test('TelemetryPacket decodes Zephyr 34 B struct', () {
    final bd = ByteData(34);
    bd.setUint32(0, 12345, Endian.little);
    bd.setFloat32(4, 4.6, Endian.little);
    bd.setFloat32(8, 87.0, Endian.little);
    bd.setFloat32(12, 2.4, Endian.little);
    bd.setFloat32(16, 4.8, Endian.little);
    bd.setFloat32(20, 1.7, Endian.little);
    bd.setFloat32(24, 1.9, Endian.little);
    bd.setFloat32(28, 1.0, Endian.little);
    bd.setUint8(32, AlertFlags.warn | AlertFlags.simFault);
    bd.setUint8(33, VibState.warning.code);

    final pkt = TelemetryPacket.decode(bd.buffer.asUint8List());
    expect(pkt.timestampMs, 12345);
    expect(pkt.rmsVelMms, closeTo(4.6, 1e-5));
    expect(pkt.peakFreqHz, closeTo(87.0, 1e-5));
    expect(pkt.peakAmpMms, closeTo(2.4, 1e-5));
    expect(pkt.crestFactor, closeTo(4.8, 1e-5));
    expect(pkt.bandHighMms, closeTo(1.0, 1e-5));
    expect(pkt.simFaultActive, isTrue);
    expect(pkt.state, VibState.warning);
  });

  test('SpectrumPacket decodes 63-bin 132 B uint16 LE payload', () {
    final bd = ByteData(6 + 63 * 2);
    bd.setUint16(0, 7, Endian.little);
    bd.setUint16(2, 400, Endian.little);
    bd.setUint8(4, 63);
    bd.setUint8(5, 1);
    bd.setUint16(6 + 15 * 2, 240, Endian.little); // 2.40 mm/s

    final pkt = SpectrumPacket.decode(bd.buffer.asUint8List());
    expect(pkt.seq, 7);
    expect(pkt.odrHz, 400);
    expect(pkt.binsMms.length, 63);
    expect(pkt.binsMms[15], closeTo(2.40, 1e-6));
  });

  test('SensorConfig matches Zephyr 8 B packed layout', () {
    const cfg = SensorConfig(
      sensorMask: SensorMaskBits.all,
      flags: SensorConfigFlags.defaults,
      auxPollMs: 5000,
      proxThreshold: 140,
      lightNightLux: 30,
      tempWarnC: 65,
    );
    final raw = cfg.encode();
    expect(raw.length, 8);
    final dec = SensorConfig.decode(raw);
    expect(dec.sensorMask, 0x7F);
    expect(dec.flags, 0x07);
    expect(dec.auxPollMs, 5000);
    expect(dec.proxThreshold, 140);
    expect(dec.lightNightLux, 30);
    expect(dec.tempWarnC, 65);
  });

  test('AuxTelemetry decodes Zephyr 28 B struct', () {
    final bd = ByteData(28);
    bd.setFloat32(0, 1.5, Endian.little);
    bd.setFloat32(4, 28.5, Endian.little);
    bd.setFloat32(8, 52.0, Endian.little);
    bd.setFloat32(12, 33.2, Endian.little);
    bd.setFloat32(16, 1013.25, Endian.little);
    bd.setFloat32(20, 44.0, Endian.little);
    bd.setUint16(24, 18, Endian.little);
    bd.setUint8(26, 200);
    bd.setUint8(27, AuxFlags.isDark | AuxFlags.bleTxOn);

    final aux = AuxTelemetry.decode(bd.buffer.asUint8List());
    expect(aux.gyroRmsDps, closeTo(1.5, 1e-5));
    expect(aux.tempC, closeTo(28.5, 1e-5));
    expect(aux.humidityPct, closeTo(52.0, 1e-5));
    expect(aux.pressureHpa, closeTo(1013.25, 1e-4));
    expect(aux.magTotalUt, closeTo(44.0, 1e-5));
    expect(aux.lightLux, 18);
    expect(aux.proxRaw, 200);
    expect(aux.isDark, isTrue);
    expect(aux.bleTxOn, isTrue);
  });

  test('FleetSnapshot decodes 2 + 2*16 B GATT 000A payload', () {
    final bd = ByteData(2 + 2 * 16);
    bd.setUint8(0, 2); // count
    bd.setUint8(1, 3); // seq_gaps_total

    // Entry 0: Nano 0x0004
    bd.setUint16(2 + 0, 0x0004, Endian.little);
    bd.setUint16(2 + 2, 185, Endian.little); // 1.85 mm/s
    bd.setUint16(2 + 4, 823, Endian.little); // 82.3 Hz
    bd.setInt8(2 + 6, 25);
    bd.setUint8(2 + 7, VibState.warning.code);
    bd.setUint8(2 + 8, AlertFlags.warn);
    bd.setUint8(2 + 9, 40);
    bd.setInt8(2 + 10, -58);
    bd.setUint8(2 + 11, 2);
    bd.setUint16(2 + 12, 100, Endian.little);
    bd.setUint16(2 + 14, 97, Endian.little);

    // Entry 1: Gateway 0x0005
    bd.setUint16(18 + 0, 0x0005, Endian.little);
    bd.setInt8(18 + 10, 0);

    final snap = FleetSnapshot.decode(bd.buffer.asUint8List());
    expect(snap.seqGapsTotal, 3);
    expect(snap.entries.length, 2);
    expect(snap.entries[0].addrHex, '0x0004');
    expect(snap.entries[0].rmsVelMms, closeTo(1.85, 1e-6));
    expect(snap.entries[0].peakFreqHz, closeTo(82.3, 1e-6));
    expect(snap.entries[0].tempC, 25);
    expect(snap.entries[0].rssi, -58);
    expect(snap.entries[0].isGatewayLike, isFalse);
    expect(snap.entries[1].addrHex, '0x0005');
    expect(snap.entries[1].isGatewayLike, isTrue);
  });

  test('FleetCommand encodes 7 B GATT 000B payload', () {
    const cmd = FleetCommand(
      targetAddr: 0x0004,
      cmd: FleetCommand.cmdSetThresh,
      warnMms: 2.8,
      critMms: 7.1,
    );
    final raw = cmd.encode();
    expect(raw.length, 7);
    final bd = ByteData.sublistView(raw);
    expect(bd.getUint16(0, Endian.little), 0x0004);
    expect(bd.getUint8(2), FleetCommand.cmdSetThresh);
    expect(bd.getUint16(3, Endian.little), 280);
    expect(bd.getUint16(5, Endian.little), 710);
  });
}
