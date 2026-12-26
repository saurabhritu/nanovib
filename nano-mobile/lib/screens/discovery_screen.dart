import 'package:flutter/material.dart';

import '../models/gatt_schema.dart';
import '../services/ble_service.dart';
import '../services/mqtt_service.dart';
import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';

class DiscoveryScreen extends StatefulWidget {
  const DiscoveryScreen({
    super.key,
    required this.controller,
    required this.onConnected,
    required this.onMqttConnected,
  });

  final VibController controller;
  final VoidCallback onConnected;
  final VoidCallback onMqttConnected;

  @override
  State<DiscoveryScreen> createState() => _DiscoveryScreenState();
}

class _DiscoveryScreenState extends State<DiscoveryScreen> {
  late final TextEditingController _hostCtrl;
  late final TextEditingController _portCtrl;
  late final TextEditingController _prefixCtrl;
  late final TextEditingController _userCtrl;
  late final TextEditingController _passCtrl;
  bool _useTls = false;
  bool _showAuth = false;
  String _lastLoadedHost = '';
  int _lastLoadedPort = 0;
  String _lastLoadedPrefix = '';

  @override
  void initState() {
    super.initState();
    final cfg = widget.controller.mqttConfig;
    _hostCtrl = TextEditingController(text: cfg.host);
    _portCtrl = TextEditingController(text: '${cfg.port}');
    _prefixCtrl = TextEditingController(text: cfg.topicPrefix);
    _userCtrl = TextEditingController(text: cfg.username);
    _passCtrl = TextEditingController(text: cfg.password);
    _useTls = cfg.useTls;
    _showAuth = cfg.username.isNotEmpty;
    _lastLoadedHost = cfg.host;
    _lastLoadedPort = cfg.port;
    _lastLoadedPrefix = cfg.topicPrefix;
  }

  @override
  void dispose() {
    _hostCtrl.dispose();
    _portCtrl.dispose();
    _prefixCtrl.dispose();
    _userCtrl.dispose();
    _passCtrl.dispose();
    super.dispose();
  }

  void _syncSavedConfigIfChanged(MqttBrokerConfig cfg) {
    if (cfg.host != _lastLoadedHost ||
        cfg.port != _lastLoadedPort ||
        cfg.topicPrefix != _lastLoadedPrefix) {
      _lastLoadedHost = cfg.host;
      _lastLoadedPort = cfg.port;
      _lastLoadedPrefix = cfg.topicPrefix;
      _hostCtrl.text = cfg.host;
      _portCtrl.text = '${cfg.port}';
      _prefixCtrl.text = cfg.topicPrefix;
      _userCtrl.text = cfg.username;
      _passCtrl.text = cfg.password;
      _useTls = cfg.useTls;
    }
  }

  Future<void> _connectMqtt() async {
    final port = int.tryParse(_portCtrl.text.trim()) ?? (_useTls ? 8883 : 1883);
    final cfg = MqttBrokerConfig(
      host: _hostCtrl.text.trim(),
      port: port,
      topicPrefix: _prefixCtrl.text.trim(),
      useTls: _useTls,
      username: _userCtrl.text.trim(),
      password: _passCtrl.text,
    );
    FocusScope.of(context).unfocus();
    final ok = await widget.controller.connectMqtt(cfg);
    if (ok && mounted) {
      widget.onMqttConnected();
    }
  }

  @override
  Widget build(BuildContext context) {
    final c = widget.controller;
    _syncSavedConfigIfChanged(c.mqttConfig);
    final nodes = c.discoveredNodes.values.toList()
      ..sort((a, b) => b.rssi.compareTo(a.rssi));
    final previewPrefix = MqttBrokerConfig(topicPrefix: _prefixCtrl.text)
        .fleetWildcardTopic;

    return ListView(
      padding: const EdgeInsets.all(14),
      children: [
        _buildMqttCard(c, previewPrefix),
        const SizedBox(height: 12),
        _buildBleCard(c, nodes),
      ],
    );
  }

  Widget _buildMqttCard(VibController c, String previewTopic) {
    final isPublic = MqttBrokerConfig(
      host: _hostCtrl.text,
      useTls: _useTls,
    ).isPublicUnencrypted;

    return Container(
      padding: const EdgeInsets.all(16),
      decoration: BoxDecoration(
        color: NanoTheme.bg,
        border: Border.all(
          color: c.isMqttConnected ? NanoTheme.ok : NanoTheme.lineStrong,
        ),
      ),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Row(
            children: [
              Expanded(
                child: Text(
                  'CLOUD MQTT · GLOBAL FLEET',
                  style: NanoTheme.mono(
                    size: 11,
                    weight: FontWeight.w700,
                    color: NanoTheme.muted,
                    letterSpacing: 1.0,
                  ),
                ),
              ),
              Text(
                c.isMqttConnected ? 'LIVE' : 'REMOTE',
                style: NanoTheme.mono(
                  size: 9.5,
                  weight: FontWeight.w700,
                  color: c.isMqttConnected ? NanoTheme.ok : NanoTheme.muted,
                ),
              ),
            ],
          ),
          const SizedBox(height: 6),
          Text(
            'Subscribes dynamically: $previewTopic (auto-discovers new IDs after re-provisioning)',
            style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
          ),
          const SizedBox(height: 12),
          Row(
            children: [
              Expanded(
                flex: 3,
                child: TextField(
                  controller: _hostCtrl,
                  style: NanoTheme.mono(size: 11.5),
                  decoration: const InputDecoration(
                    labelText: 'Broker Host',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                  onChanged: (_) => setState(() {}),
                ),
              ),
              const SizedBox(width: 8),
              Expanded(
                flex: 1,
                child: TextField(
                  controller: _portCtrl,
                  keyboardType: TextInputType.number,
                  style: NanoTheme.mono(size: 11.5),
                  decoration: const InputDecoration(
                    labelText: 'Port',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                ),
              ),
            ],
          ),
          const SizedBox(height: 10),
          Row(
            children: [
              Expanded(
                child: TextField(
                  controller: _prefixCtrl,
                  style: NanoTheme.mono(size: 11.5),
                  decoration: const InputDecoration(
                    labelText: 'Topic Prefix',
                    hintText: 'nanovib',
                    isDense: true,
                    border: OutlineInputBorder(),
                  ),
                  onChanged: (_) => setState(() {}),
                ),
              ),
              const SizedBox(width: 8),
              Row(
                mainAxisSize: MainAxisSize.min,
                children: [
                  Text('TLS', style: NanoTheme.mono(size: 10.5, color: NanoTheme.muted)),
                  Switch(
                    value: _useTls,
                    activeThumbColor: NanoTheme.ok,
                    onChanged: (v) {
                      setState(() {
                        _useTls = v;
                        if (v && _portCtrl.text.trim() == '1883') {
                          _portCtrl.text = '8883';
                        } else if (!v && _portCtrl.text.trim() == '8883') {
                          _portCtrl.text = '1883';
                        }
                      });
                    },
                  ),
                ],
              ),
            ],
          ),
          const SizedBox(height: 4),
          Align(
            alignment: Alignment.centerLeft,
            child: TextButton(
              style: TextButton.styleFrom(
                padding: EdgeInsets.zero,
                minimumSize: const Size(0, 28),
              ),
              onPressed: () => setState(() => _showAuth = !_showAuth),
              child: Text(
                _showAuth ? 'HIDE AUTHENTICATION' : 'ADD USERNAME / PASSWORD',
                style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
              ),
            ),
          ),
          if (_showAuth) ...[
            const SizedBox(height: 6),
            Row(
              children: [
                Expanded(
                  child: TextField(
                    controller: _userCtrl,
                    style: NanoTheme.mono(size: 11.5),
                    decoration: const InputDecoration(
                      labelText: 'Username',
                      isDense: true,
                      border: OutlineInputBorder(),
                    ),
                  ),
                ),
                const SizedBox(width: 8),
                Expanded(
                  child: TextField(
                    controller: _passCtrl,
                    obscureText: true,
                    style: NanoTheme.mono(size: 11.5),
                    decoration: const InputDecoration(
                      labelText: 'Password',
                      isDense: true,
                      border: OutlineInputBorder(),
                    ),
                  ),
                ),
              ],
            ),
            const SizedBox(height: 8),
          ],
          if (isPublic)
            Padding(
              padding: const EdgeInsets.only(bottom: 8),
              child: Text(
                'Public R&D broker (unencrypted). Use TLS + auth (e.g. HiveMQ Cloud) for production.',
                style: NanoTheme.mono(size: 9.5, color: NanoTheme.warn),
              ),
            ),
          if (c.statusMessage != null &&
              (c.isMqttConnecting ||
                  c.isMqttConnected ||
                  c.statusMessage!.toUpperCase().contains('MQTT')))
            Padding(
              padding: const EdgeInsets.only(bottom: 8),
              child: Text(
                c.statusMessage!,
                style: NanoTheme.mono(
                  size: 10,
                  color: c.statusMessage!.toLowerCase().contains('fail')
                      ? NanoTheme.signal
                      : (c.isMqttConnected ? NanoTheme.ok : NanoTheme.muted),
                ),
              ),
            ),
          Row(
            children: [
              Expanded(
                child: SizedBox(
                  height: 42,
                  child: FilledButton(
                    style: FilledButton.styleFrom(
                      backgroundColor: (c.isMqttConnected || c.isMqttConnecting)
                          ? NanoTheme.signal
                          : NanoTheme.ok,
                      shape: const RoundedRectangleBorder(),
                    ),
                    onPressed: (c.isMqttConnected || c.isMqttConnecting)
                        ? c.disconnect
                        : _connectMqtt,
                    child: Text(
                      c.isMqttConnecting
                          ? 'CANCEL CONNECT'
                          : (c.isMqttConnected
                              ? 'DISCONNECT MQTT'
                              : 'CONNECT MQTT'),
                      style: NanoTheme.mono(
                        size: 11,
                        weight: FontWeight.w700,
                        color: Colors.white,
                      ),
                    ),
                  ),
                ),
              ),
            ],
          ),
        ],
      ),
    );
  }

  Widget _buildBleCard(VibController c, List<DiscoveredNode> nodes) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.stretch,
      children: [
        Container(
          padding: const EdgeInsets.all(16),
          decoration: BoxDecoration(
            color: NanoTheme.bg,
            border: Border.all(color: NanoTheme.lineStrong),
          ),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                'BLE NODE DISCOVERY',
                style: NanoTheme.mono(
                  size: 11,
                  weight: FontWeight.w700,
                  color: NanoTheme.muted,
                  letterSpacing: 1.0,
                ),
              ),
              const SizedBox(height: 6),
              Text(
                'Service filter: ${GattUuids.service}',
                style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
              ),
              const SizedBox(height: 14),
              Row(
                children: [
                  Expanded(
                    child: SizedBox(
                      height: 44,
                      child: FilledButton(
                        style: FilledButton.styleFrom(
                          backgroundColor:
                              c.isScanning ? NanoTheme.signal : NanoTheme.ink,
                          shape: const RoundedRectangleBorder(),
                        ),
                        onPressed: c.isScanning ? c.stopScan : c.startScan,
                        child: Text(
                          c.isScanning ? 'STOP SCAN' : 'SCAN FOR NANOVIB',
                          style: NanoTheme.mono(
                            size: 11,
                            weight: FontWeight.w600,
                            color: Colors.white,
                          ),
                        ),
                      ),
                    ),
                  ),
                  if (c.isBleConnected ||
                      c.mode == AppConnectionMode.bleConnecting) ...[
                    const SizedBox(width: 8),
                    SizedBox(
                      height: 44,
                      child: OutlinedButton(
                        style: OutlinedButton.styleFrom(
                          side: const BorderSide(color: NanoTheme.signal),
                          shape: const RoundedRectangleBorder(),
                        ),
                        onPressed: c.disconnect,
                        child: Text(
                          'DISCONNECT',
                          style: NanoTheme.mono(
                            size: 11,
                            weight: FontWeight.w600,
                            color: NanoTheme.signal,
                          ),
                        ),
                      ),
                    ),
                  ],
                ],
              ),
              if (c.statusMessage != null) ...[
                const SizedBox(height: 10),
                Text(
                  c.statusMessage!,
                  style: const TextStyle(fontSize: 12, color: NanoTheme.ink2),
                ),
              ],
            ],
          ),
        ),
        const SizedBox(height: 10),
        if (nodes.isEmpty)
          Container(
            alignment: Alignment.center,
            decoration: BoxDecoration(
              color: NanoTheme.bg,
              border: Border.all(color: NanoTheme.line),
            ),
            padding: const EdgeInsets.all(20),
            child: Text(
              c.isScanning
                  ? 'Listening for NanoVib advertising packets…'
                  : 'Tap SCAN FOR NANOVIB to find your Nano 33 BLE Sense Rev 2 or XIAO ESP32S3 (NanoVib-GW).',
              textAlign: TextAlign.center,
              style: const TextStyle(
                color: NanoTheme.muted,
                fontSize: 12.5,
                height: 1.45,
              ),
            ),
          )
        else
          for (final node in nodes)
            Padding(
              padding: const EdgeInsets.only(bottom: 8),
              child: InkWell(
                onTap: () {
                  c.connectToNode(node);
                  widget.onConnected();
                },
                child: Container(
                  padding: const EdgeInsets.all(14),
                  decoration: BoxDecoration(
                    color: (c.connectedDeviceId == node.id && c.isBleConnected)
                        ? NanoTheme.surface
                        : NanoTheme.bg,
                    border: Border.all(
                      color: (c.connectedDeviceId == node.id && c.isBleConnected)
                          ? NanoTheme.ok
                          : NanoTheme.lineStrong,
                    ),
                  ),
                  child: Row(
                    children: [
                      Container(
                        width: 8,
                        height: 8,
                        decoration: BoxDecoration(
                          color: node.isGateway ? NanoTheme.warn : NanoTheme.ok,
                          shape: BoxShape.circle,
                        ),
                      ),
                      const SizedBox(width: 10),
                      Expanded(
                        child: Column(
                          crossAxisAlignment: CrossAxisAlignment.start,
                          children: [
                            Text(
                              (c.connectedDeviceId == node.id && c.isBleConnected)
                                  ? '${node.name}  ·  CONNECTED'
                                  : node.name,
                              style: NanoTheme.mono(
                                size: 13,
                                weight: FontWeight.w700,
                              ),
                            ),
                            const SizedBox(height: 2),
                            Text(
                              node.id,
                              style: NanoTheme.mono(
                                size: 10,
                                color: NanoTheme.muted,
                              ),
                            ),
                          ],
                        ),
                      ),
                      Text(
                        '${node.rssi} dBm',
                        style: NanoTheme.mono(size: 11, color: NanoTheme.ink2),
                      ),
                    ],
                  ),
                ),
              ),
            ),
      ],
    );
  }
}
