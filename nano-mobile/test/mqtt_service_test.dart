import 'package:flutter_test/flutter_test.dart';
import 'package:nano_mobile/models/gatt_schema.dart';
import 'package:nano_mobile/services/mqtt_service.dart';

void main() {
  test('MqttBrokerConfig normalizes prefix and builds dynamic wildcard', () {
    const cfg = MqttBrokerConfig(topicPrefix: ' /factory/line1/ ');
    expect(cfg.normalizedPrefix, 'factory/line1');
    expect(cfg.fleetWildcardTopic, 'factory/line1/fleet/#');
    expect(cfg.pingTopic, 'factory/line1/cmd/ping');
    expect(cfg.threshTopic, 'factory/line1/cmd/thresh');
  });

  test('parseMqttHealthMessage discovers arbitrary re-provisioned node IDs', () {
    final u1 = parseMqttHealthMessage(
      prefix: 'nanovib',
      topic: 'nanovib/fleet/0x0007/health',
      payload:
          '{"addr":"0x0007","v":0.12,"pk":26.2,"T":23,"s":1,"flags":3,"light":19,"rssi":-69,"seq":6,"rx":549,"gaps":2}',
    );
    expect(u1, isNotNull);
    expect(u1!.entry.addr, 0x0007);
    expect(u1.entry.addrHex, '0x0007');
    expect(u1.entry.rmsVelMms, closeTo(0.12, 0.001));
    expect(u1.entry.peakFreqHz, closeTo(26.2, 0.01));
    expect(u1.entry.tempC, 23);
    expect(u1.entry.state, VibState.warning);
    expect(u1.entry.rssi, -69);
    expect(u1.entry.seq, 6);
    expect(u1.entry.rxCount, 549);
    expect(u1.gaps, 2);

    // Falls back to topic address when JSON omits "addr".
    final u2 = parseMqttHealthMessage(
      prefix: 'nanovib',
      topic: 'nanovib/fleet/0x000b/health',
      payload: '{"v":1.45,"pk":50.0,"T":31,"s":0,"seq":1,"rx":1,"gaps":0}',
    );
    expect(u2, isNotNull);
    expect(u2!.entry.addr, 0x000B);
    expect(u2.entry.addrHex, '0x000B');
  });

  test('parseMqttGatewayStatus handles online and retained LWT offline JSON', () {
    final online = parseMqttGatewayStatus(
      prefix: 'nanovib',
      topic: 'nanovib/fleet/gateway/status',
      payload: '{"online":true,"addr":"0x0005","coex":"balance","uptime_s":16345}',
    );
    expect(online, isNotNull);
    expect(online!.online, isTrue);
    expect(online.addr, '0x0005');
    expect(online.uptimeS, 16345);

    final offline = parseMqttGatewayStatus(
      prefix: 'nanovib',
      topic: 'nanovib/fleet/gateway/status',
      payload: '{"online":false}',
    );
    expect(offline, isNotNull);
    expect(offline!.online, isFalse);
  });
}
