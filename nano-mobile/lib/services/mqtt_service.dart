import 'dart:async';
import 'dart:convert';
import 'dart:math';

import 'package:flutter/foundation.dart';
import 'package:mqtt_client/mqtt_client.dart';
import 'package:mqtt_client/mqtt_server_client.dart';
import 'package:shared_preferences/shared_preferences.dart';

import '../models/gatt_schema.dart';

/// User-configurable MQTT broker settings for global Fleet monitoring.
class MqttBrokerConfig {
  const MqttBrokerConfig({
    this.host = 'broker.hivemq.com',
    this.port = 1883,
    this.topicPrefix = 'nanovib',
    this.useTls = false,
    this.username = '',
    this.password = '',
  });

  final String host;
  final int port;
  final String topicPrefix;
  final bool useTls;
  final String username;
  final String password;

  /// Normalizes topic prefix by stripping whitespace and leading/trailing '/'.
  String get normalizedPrefix {
    var p = topicPrefix.trim();
    while (p.startsWith('/')) {
      p = p.substring(1);
    }
    while (p.endsWith('/')) {
      p = p.substring(0, p.length - 1);
    }
    return p.isEmpty ? 'nanovib' : p;
  }

  /// Dynamic wildcard subscription capturing all current and future node IDs
  /// (including new unicast addresses assigned after re-provisioning).
  String get fleetWildcardTopic => '$normalizedPrefix/fleet/#';
  String get pingTopic => '$normalizedPrefix/cmd/ping';
  String get threshTopic => '$normalizedPrefix/cmd/thresh';

  bool get isPublicUnencrypted {
    final h = host.trim().toLowerCase();
    return !useTls &&
        (h == 'test.mosquitto.org' ||
            h == 'broker.hivemq.com' ||
            h == 'broker.emqx.io');
  }

  MqttBrokerConfig copyWith({
    String? host,
    int? port,
    String? topicPrefix,
    bool? useTls,
    String? username,
    String? password,
  }) {
    return MqttBrokerConfig(
      host: host ?? this.host,
      port: port ?? this.port,
      topicPrefix: topicPrefix ?? this.topicPrefix,
      useTls: useTls ?? this.useTls,
      username: username ?? this.username,
      password: password ?? this.password,
    );
  }

  static const _kHost = 'nanovib_mqtt_host_v2';
  static const _kPort = 'nanovib_mqtt_port';
  static const _kPrefix = 'nanovib_mqtt_prefix';
  static const _kTls = 'nanovib_mqtt_tls';
  static const _kUser = 'nanovib_mqtt_user';
  static const _kPass = 'nanovib_mqtt_pass';

  static Future<MqttBrokerConfig> load() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      return MqttBrokerConfig(
        host: prefs.getString(_kHost) ?? 'broker.hivemq.com',
        port: prefs.getInt(_kPort) ?? 1883,
        topicPrefix: prefs.getString(_kPrefix) ?? 'nanovib',
        useTls: prefs.getBool(_kTls) ?? false,
        username: prefs.getString(_kUser) ?? '',
        password: prefs.getString(_kPass) ?? '',
      );
    } catch (_) {
      return const MqttBrokerConfig();
    }
  }

  Future<void> save() async {
    try {
      final prefs = await SharedPreferences.getInstance();
      await prefs.setString(_kHost, host.trim());
      await prefs.setInt(_kPort, port);
      await prefs.setString(_kPrefix, normalizedPrefix);
      await prefs.setBool(_kTls, useTls);
      await prefs.setString(_kUser, username.trim());
      await prefs.setString(_kPass, password);
    } catch (_) {
      // Ignore storage failures in restricted/test environments.
    }
  }
}

class MqttGatewayStatus {
  const MqttGatewayStatus({
    required this.online,
    required this.addr,
    required this.coex,
    required this.uptimeS,
    required this.updatedAt,
  });

  final bool online;
  final String addr;
  final String coex;
  final int uptimeS;
  final DateTime updatedAt;
}

class MqttHealthUpdate {
  const MqttHealthUpdate({
    required this.entry,
    required this.gaps,
  });

  final FleetNodeEntry entry;
  final int gaps;
}

/// Parses Mesh node address from JSON value or topic segment (e.g. "0x0007").
int? parseMeshAddr(Object? raw) {
  if (raw is int && raw > 0 && raw <= 0xFFFF) {
    return raw;
  }
  if (raw is String) {
    final s = raw.trim();
    if (s.isEmpty) return null;
    if (s.startsWith('0x') || s.startsWith('0X')) {
      final v = int.tryParse(s.substring(2), radix: 16);
      return (v != null && v > 0 && v <= 0xFFFF) ? v : null;
    }
    final v = int.tryParse(s);
    return (v != null && v > 0 && v <= 0xFFFF) ? v : null;
  }
  return null;
}

/// Dynamically parses `<prefix>/fleet/<addr>/health` payloads without
/// hardcoding any Mesh node unicast address.
MqttHealthUpdate? parseMqttHealthMessage({
  required String prefix,
  required String topic,
  required String payload,
}) {
  final fleetBase = '$prefix/fleet/';
  if (!topic.startsWith(fleetBase)) return null;

  final sub = topic.substring(fleetBase.length).split('/');
  if (sub.length != 2 || sub[1] != 'health') return null;

  final topicAddr = parseMeshAddr(sub[0]);
  final Object? decoded;
  try {
    decoded = jsonDecode(payload);
  } catch (_) {
    return null;
  }
  if (decoded is! Map<String, dynamic>) return null;

  final addr = parseMeshAddr(decoded['addr']) ?? topicAddr;
  if (addr == null) return null;

  final v = (decoded['v'] as num?)?.toDouble() ?? 0.0;
  final pk = (decoded['pk'] as num?)?.toDouble() ?? 0.0;
  final temp = (decoded['T'] as num?)?.toInt() ?? 0;
  final state = (decoded['s'] as num?)?.toInt() ?? 0;
  final flags = (decoded['flags'] as num?)?.toInt() ?? 0;
  final light = (decoded['light'] as num?)?.toInt() ?? 0;
  final rssi = (decoded['rssi'] as num?)?.toInt() ?? 0;
  final seq = (decoded['seq'] as num?)?.toInt() ?? 0;
  final rx = (decoded['rx'] as num?)?.toInt() ?? 0;
  final gaps = (decoded['gaps'] as num?)?.toInt() ?? 0;

  return MqttHealthUpdate(
    entry: FleetNodeEntry(
      addr: addr,
      rmsVelMms: v,
      peakFreqHz: pk,
      tempC: temp,
      state: VibState.fromCode(state),
      alertFlags: flags,
      lightPct: light,
      rssi: rssi,
      ageS: 0,
      seq: seq,
      rxCount: rx,
    ),
    gaps: gaps,
  );
}

/// Parses `<prefix>/fleet/gateway/status` (including retained LWT offline JSON).
MqttGatewayStatus? parseMqttGatewayStatus({
  required String prefix,
  required String topic,
  required String payload,
}) {
  if (topic != '$prefix/fleet/gateway/status') return null;

  final Object? decoded;
  try {
    decoded = jsonDecode(payload);
  } catch (_) {
    return null;
  }
  if (decoded is! Map<String, dynamic>) return null;

  return MqttGatewayStatus(
    online: decoded['online'] == true,
    addr: (decoded['addr'] as String?) ?? '—',
    coex: (decoded['coex'] as String?) ?? '—',
    uptimeS: (decoded['uptime_s'] as num?)?.toInt() ?? 0,
    updatedAt: DateTime.now(),
  );
}

/// Pure-Dart MQTT client wrapping `mqtt_client` (MIT license) for global
/// internet monitoring and remote Mesh commands (`ping` / `thresh`).
class NanoMqttService {
  MqttServerClient? _client;
  StreamSubscription<List<MqttReceivedMessage<MqttMessage>>>? _updatesSub;
  MqttBrokerConfig _config = const MqttBrokerConfig();
  bool _manualDisconnect = false;

  bool get isConnected =>
      _client?.connectionStatus?.state == MqttConnectionState.connected;

  Future<void> connect({
    required MqttBrokerConfig config,
    required void Function(MqttHealthUpdate update) onHealth,
    required void Function(MqttGatewayStatus status) onGatewayStatus,
    required void Function(bool connected, String? reason) onConnectionChanged,
  }) async {
    await disconnect();
    _manualDisconnect = false;
    _config = config;

    final host = config.host.trim();
    final rand = Random().nextInt(999999).toString().padLeft(6, '0');
    final clientId = 'nanovib-app-$rand';
    final client = MqttServerClient.withPort(host, clientId, config.port);

    client.keepAlivePeriod = 30;
    client.connectTimeoutPeriod = 10000;
    client.autoReconnect = true;
    client.resubscribeOnAutoReconnect = true;
    client.secure = config.useTls;
    client.logging(on: false);

    client.onConnected = () {
      onConnectionChanged(true, null);
    };
    client.onAutoReconnected = () {
      onConnectionChanged(true, 'Reconnected');
    };
    client.onAutoReconnect = () {
      onConnectionChanged(false, 'Reconnecting…');
    };
    client.onDisconnected = () {
      if (!_manualDisconnect) {
        onConnectionChanged(false, 'Disconnected');
      }
    };

    var msg = MqttConnectMessage()
        .withClientIdentifier(clientId)
        .startClean();
    if (config.username.trim().isNotEmpty) {
      msg = msg.authenticateAs(config.username.trim(), config.password);
    }
    client.connectionMessage = msg;

    _client = client;

    try {
      final status = await client
          .connect(
            config.username.trim().isNotEmpty ? config.username.trim() : null,
            config.username.trim().isNotEmpty ? config.password : null,
          )
          .timeout(
            const Duration(seconds: 12),
            onTimeout: () => throw TimeoutException(
              'No CONNACK from $host:${config.port} after 12s',
            ),
          );
      if (status?.state != MqttConnectionState.connected) {
        final code = status?.returnCode.toString() ?? 'unknown';
        client.disconnect();
        _client = null;
        throw Exception('Broker rejected connection ($code)');
      }

      final prefix = config.normalizedPrefix;
      client.subscribe(config.fleetWildcardTopic, MqttQos.atMostOnce);
      debugPrint('MQTT subscribed to ${config.fleetWildcardTopic}');

      _updatesSub = client.updates?.listen((events) {
        for (final ev in events) {
          final pub = ev.payload;
          if (pub is! MqttPublishMessage) continue;
          final payload = MqttPublishPayload.bytesToStringAsString(
            pub.payload.message,
          );
          final topic = ev.topic;

          final gw = parseMqttGatewayStatus(
            prefix: prefix,
            topic: topic,
            payload: payload,
          );
          if (gw != null) {
            onGatewayStatus(gw);
            continue;
          }

          final health = parseMqttHealthMessage(
            prefix: prefix,
            topic: topic,
            payload: payload,
          );
          if (health != null) {
            onHealth(health);
          }
        }
      });
    } catch (e) {
      _updatesSub?.cancel();
      _updatesSub = null;
      try {
        client.disconnect();
      } catch (_) {}
      _client = null;
      rethrow;
    }
  }

  void publishPing(int targetAddr) {
    final client = _client;
    if (client == null || !isConnected) {
      throw StateError('MQTT not connected');
    }
    final hex = '0x${targetAddr.toRadixString(16).padLeft(4, '0')}';
    final builder = MqttClientPayloadBuilder()..addString(hex);
    client.publishMessage(
      _config.pingTopic,
      MqttQos.atLeastOnce,
      builder.payload!,
    );
  }

  void publishThresholds(int targetAddr, double warn, double crit) {
    final client = _client;
    if (client == null || !isConnected) {
      throw StateError('MQTT not connected');
    }
    final hex = '0x${targetAddr.toRadixString(16).padLeft(4, '0')}';
    final body = jsonEncode({
      'addr': hex,
      'warn': double.parse(warn.toStringAsFixed(2)),
      'crit': double.parse(crit.toStringAsFixed(2)),
    });
    final builder = MqttClientPayloadBuilder()..addString(body);
    client.publishMessage(
      _config.threshTopic,
      MqttQos.atLeastOnce,
      builder.payload!,
    );
  }

  Future<void> disconnect() async {
    _manualDisconnect = true;
    await _updatesSub?.cancel();
    _updatesSub = null;
    final client = _client;
    _client = null;
    if (client != null) {
      try {
        client.disconnect();
      } catch (_) {}
    }
  }
}
