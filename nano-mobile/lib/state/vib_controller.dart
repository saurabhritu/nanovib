import 'dart:async';
import 'dart:math' as math;

import 'package:flutter/foundation.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';

import '../models/gatt_schema.dart';
import '../services/ble_service.dart';
import '../services/mqtt_service.dart';

enum AppConnectionMode {
  disconnected,
  bleConnecting,
  bleConnected,
  mqttConnecting,
  mqttConnected,
}

/// Coordinates live BLE GATT state, Cloud MQTT fleet monitoring,
/// rolling RMS history, live FFT spectrum bins, and configurator writes.
class VibController extends ChangeNotifier {
  VibController()
      : _ble = NanoBleService(),
        _mqtt = NanoMqttService() {
    _loadSavedMqttConfig();
  }

  final NanoBleService _ble;
  final NanoMqttService _mqtt;
  static const int historyLen = 60;
  Timer? _fleetPollTimer;
  Timer? _fleetAgeTimer;
  DateTime? _lastFleetNotifyAt;
  bool _fleetPollBusy = false;

  MqttBrokerConfig mqttConfig = const MqttBrokerConfig();
  MqttGatewayStatus? gatewayStatus;
  final Map<int, FleetNodeEntry> _mqttNodes = {};
  final Map<int, DateTime> _mqttLastSeen = {};
  final Map<int, int> _mqttGaps = {};
  final Map<int, List<double>> fleetRmsHistory = {};

  AppConnectionMode mode = AppConnectionMode.disconnected;
  bool isScanning = false;
  String? statusMessage;
  String? connectedDeviceId;
  String? connectedDeviceName;
  final Map<String, DiscoveredNode> discoveredNodes = {};

  MachinePreset preset = MachinePreset.pump;
  bool isAcquiring = true;
  bool simFault = false;
  bool hasSensors = true;
  bool hasFleetService = true;

  FleetSnapshot fleet = const FleetSnapshot(
    seqGapsTotal: 0,
    entries: [],
  );

  ProvisioningConfig provisioning = const ProvisioningConfig(
    nodeId: '—',
    zone: '—',
    locked: false,
  );
  SamplingConfig sampling = const SamplingConfig(
    odrHz: 400,
    fftSize: 128,
    accelRangeG: 4,
  );
  AlertThresholds thresholds = const AlertThresholds(
    velWarnMms: 2.8,
    velCritMms: 7.1,
    peakFreqMinHz: 10,
    peakFreqMaxHz: 200,
  );
  SensorConfig sensorConfig = const SensorConfig(
    sensorMask: SensorMaskBits.all,
    flags: SensorConfigFlags.defaults,
    auxPollMs: 1000,
    proxThreshold: 120,
    lightNightLux: 25,
    tempWarnC: 60,
  );
  AuxTelemetry aux = const AuxTelemetry(
    gyroRmsDps: 0.0,
    tempC: 0.0,
    humidityPct: 0.0,
    dieTempC: 0.0,
    pressureHpa: 0.0,
    magTotalUt: 0.0,
    lightLux: 0,
    proxRaw: 0,
    auxFlags: 0,
  );

  TelemetryPacket telemetry = const TelemetryPacket(
    timestampMs: 0,
    rmsVelMms: 0.0,
    peakFreqHz: 0.0,
    peakAmpMms: 0.0,
    crestFactor: 0.0,
    bandLowMms: 0.0,
    bandMidMms: 0.0,
    bandHighMms: 0.0,
    alertFlags: 0,
    state: VibState.nominal,
  );

  final List<double> rmsHistory = List<double>.filled(historyLen, 0.0, growable: true);
  List<double> spectrumBins = List<double>.filled(63, 0.0, growable: false);

  bool get isBleConnected => mode == AppConnectionMode.bleConnected;
  bool get isMqttConnected => mode == AppConnectionMode.mqttConnected;
  bool get isMqttConnecting => mode == AppConnectionMode.mqttConnecting;
  bool get isConnecting =>
      mode == AppConnectionMode.bleConnecting ||
      mode == AppConnectionMode.mqttConnecting;
  bool get isAnyConnected => isBleConnected || isMqttConnected;
  bool get isGatewayConnected => isBleConnected && !hasSensors;

  Future<void> _loadSavedMqttConfig() async {
    final loaded = await MqttBrokerConfig.load();
    mqttConfig = loaded;
    notifyListeners();
  }

  void _recordFleetHistory(FleetSnapshot snap) {
    for (final e in snap.entries) {
      if (e.isGatewayLike) continue;
      final hist = fleetRmsHistory.putIfAbsent(e.addr, () => <double>[]);
      hist.add(e.rmsVelMms);
      if (hist.length > historyLen) {
        hist.removeRange(0, hist.length - historyLen);
      }
    }
  }

  void _rebuildMqttSnapshot() {
    final now = DateTime.now();
    final entries = <FleetNodeEntry>[];
    var totalGaps = 0;

    final addrs = _mqttNodes.keys.toList()..sort();
    for (final addr in addrs) {
      final raw = _mqttNodes[addr]!;
      final seen = _mqttLastSeen[addr];
      final ageS = seen == null
          ? raw.ageS
          : now.difference(seen).inSeconds.clamp(0, 9999);
      totalGaps += _mqttGaps[addr] ?? 0;
      entries.add(
        FleetNodeEntry(
          addr: raw.addr,
          rmsVelMms: raw.rmsVelMms,
          peakFreqHz: raw.peakFreqHz,
          tempC: raw.tempC,
          state: raw.state,
          alertFlags: raw.alertFlags,
          lightPct: raw.lightPct,
          rssi: raw.rssi,
          ageS: ageS,
          seq: raw.seq,
          rxCount: raw.rxCount,
        ),
      );
    }

    fleet = FleetSnapshot(seqGapsTotal: totalGaps, entries: entries);
  }

  void _startMqttAgeTimer() {
    _fleetAgeTimer?.cancel();
    _fleetAgeTimer = Timer.periodic(const Duration(seconds: 1), (_) {
      if (!isMqttConnected || _mqttNodes.isEmpty) return;
      _rebuildMqttSnapshot();
      notifyListeners();
    });
  }

  void _stopMqttAgeTimer() {
    _fleetAgeTimer?.cancel();
    _fleetAgeTimer = null;
  }

  /// Removes stale nodes (e.g. old unicast IDs replaced after re-provisioning).
  void clearStaleFleetNodes({int staleAfterS = 30}) {
    final staleAddrs = fleet.entries
        .where((e) => e.ageS > staleAfterS)
        .map((e) => e.addr)
        .toList();
    for (final addr in staleAddrs) {
      _mqttNodes.remove(addr);
      _mqttLastSeen.remove(addr);
      _mqttGaps.remove(addr);
      fleetRmsHistory.remove(addr);
    }
    if (isMqttConnected) {
      _rebuildMqttSnapshot();
    } else {
      fleet = FleetSnapshot(
        seqGapsTotal: fleet.seqGapsTotal,
        entries: fleet.entries
            .where((e) => !staleAddrs.contains(e.addr))
            .toList(growable: false),
      );
    }
    statusMessage = staleAddrs.isEmpty
        ? 'No stale nodes (> ${staleAfterS}s)'
        : 'Cleared ${staleAddrs.length} stale node(s)';
    notifyListeners();
  }

  Future<bool> connectMqtt([MqttBrokerConfig? nextConfig]) async {
    if (nextConfig != null) {
      mqttConfig = nextConfig;
    }
    final cfg = mqttConfig;
    if (cfg.host.trim().isEmpty || cfg.port <= 0 || cfg.port > 65535) {
      statusMessage = 'Enter a valid MQTT host and port';
      notifyListeners();
      return false;
    }

    if (isBleConnected || mode == AppConnectionMode.bleConnecting) {
      _ble.disconnect();
    }
    _stopFleetPoll();
    _mqttNodes.clear();
    _mqttLastSeen.clear();
    _mqttGaps.clear();
    fleetRmsHistory.clear();
    gatewayStatus = null;
    fleet = const FleetSnapshot(seqGapsTotal: 0, entries: []);

    mode = AppConnectionMode.mqttConnecting;
    hasSensors = false;
    hasFleetService = true;
    statusMessage = 'Connecting MQTT ${cfg.host}:${cfg.port}…';
    notifyListeners();

    await cfg.save();

    try {
      await _mqtt.connect(
        config: cfg,
        onHealth: (update) {
          final addr = update.entry.addr;
          _mqttNodes[addr] = update.entry;
          _mqttLastSeen[addr] = DateTime.now();
          _mqttGaps[addr] = update.gaps;
          if (!update.entry.isGatewayLike) {
            final hist = fleetRmsHistory.putIfAbsent(addr, () => <double>[]);
            hist.add(update.entry.rmsVelMms);
            if (hist.length > historyLen) {
              hist.removeRange(0, hist.length - historyLen);
            }
          }
          _rebuildMqttSnapshot();
          notifyListeners();
        },
        onGatewayStatus: (st) {
          gatewayStatus = st;
          notifyListeners();
        },
        onConnectionChanged: (connected, reason) {
          if (mode == AppConnectionMode.disconnected) return;
          if (connected) {
            mode = AppConnectionMode.mqttConnected;
            statusMessage =
                'MQTT live · ${cfg.fleetWildcardTopic} (${cfg.host})';
          } else {
            statusMessage = 'MQTT: ${reason ?? "disconnected"}';
          }
          notifyListeners();
        },
      );
      mode = AppConnectionMode.mqttConnected;
      statusMessage = 'MQTT live · ${cfg.fleetWildcardTopic} (${cfg.host})';
      _startMqttAgeTimer();
      notifyListeners();
      return true;
    } catch (e) {
      _stopMqttAgeTimer();
      mode = AppConnectionMode.disconnected;
      hasSensors = true;
      statusMessage = 'MQTT failed: $e';
      notifyListeners();
      return false;
    }
  }

  /// Generates a static ISO reference spectrum curve for Diagnostic comparisons.
  List<double> referenceCurve(String kind, {int points = 101}) {
    final floor = switch (kind) {
      'bearing' => 0.20,
      'imbalance' => 0.06,
      _ => 0.04,
    };
    final peaks = switch (kind) {
      'bearing' => const <(double, double, double)>[
          (24.2, 1.5, 2.4),
          (48.3, 0.45, 2.6),
          (62.8, 1.2, 2.2),
          (87.0, 2.4, 2.4),
          (111.2, 1.35, 2.4),
          (174.0, 0.9, 3.0),
        ],
      'imbalance' => const <(double, double, double)>[
          (24.2, 7.0, 3.1),
          (48.3, 0.55, 2.8),
          (72.5, 0.16, 3.0),
        ],
      _ => const <(double, double, double)>[
          (24.2, 1.6, 2.4),
          (48.3, 0.34, 2.8),
          (72.5, 0.12, 3.0),
        ],
    };

    return List<double>.generate(points, (i) {
      final f = (i / (points - 1)) * 200.0;
      var v = floor;
      for (final p in peaks) {
        final d = (f - p.$1) / p.$3;
        v += p.$2 * math.exp(-d * d);
      }
      return v;
    }, growable: false);
  }

  // --- BLE Discovery & Connection ---

  Future<void> startScan() async {
    final granted = await _ble.ensurePermissions();
    if (!granted) {
      statusMessage = 'Bluetooth permission denied';
      notifyListeners();
      return;
    }
    discoveredNodes.clear();
    isScanning = true;
    statusMessage = 'Scanning for NanoVib / NanoVib-GW…';
    notifyListeners();

    _ble.startScan(
      onDevice: (node) {
        discoveredNodes[node.id] = node;
        notifyListeners();
      },
      onError: (err) {
        isScanning = false;
        statusMessage = 'Scan error: $err';
        notifyListeners();
      },
    );
  }

  void stopScan() {
    _ble.stopScan();
    isScanning = false;
    notifyListeners();
  }

  void _stopFleetPoll() {
    _fleetPollTimer?.cancel();
    _fleetPollTimer = null;
    _lastFleetNotifyAt = null;
    _fleetPollBusy = false;
  }

  void _startFleetPollFallback() {
    _stopFleetPoll();
    _fleetPollTimer = Timer.periodic(const Duration(seconds: 3), (_) async {
      if (!isBleConnected || !hasFleetService || _fleetPollBusy) return;
      final last = _lastFleetNotifyAt;
      // Skip polling whenever live 000A notifications are flowing.
      if (last != null &&
          DateTime.now().difference(last) < const Duration(seconds: 4)) {
        return;
      }
      _fleetPollBusy = true;
      try {
        final next = await _ble.readFleet();
        fleet = next;
        _recordFleetHistory(next);
        notifyListeners();
      } catch (_) {
        // Ignore transient GATT read contention; next tick will retry.
      } finally {
        _fleetPollBusy = false;
      }
    });
  }

  void _resetConnectionState(String msg) {
    _stopFleetPoll();
    _stopMqttAgeTimer();
    mode = AppConnectionMode.disconnected;
    connectedDeviceId = null;
    connectedDeviceName = null;
    gatewayStatus = null;
    hasSensors = true;
    hasFleetService = true;
    statusMessage = msg;
    notifyListeners();
  }

  void connectToNode(DiscoveredNode node) {
    stopScan();
    if (isMqttConnected || isMqttConnecting) {
      unawaited(_mqtt.disconnect());
      _stopMqttAgeTimer();
      gatewayStatus = null;
    }
    fleetRmsHistory.clear();
    mode = AppConnectionMode.bleConnecting;
    connectedDeviceId = node.id;
    connectedDeviceName = node.name;
    statusMessage = 'Connecting to ${node.name}…';
    notifyListeners();

    _ble.connect(
      deviceId: node.id,
      onState: (st) {
        if (st == DeviceConnectionState.disconnected &&
            mode != AppConnectionMode.disconnected) {
          _resetConnectionState('Disconnected from ${node.name}');
        }
      },
      onReady: (caps) async {
        mode = AppConnectionMode.bleConnected;
        hasSensors = caps.hasSensorStreams;
        hasFleetService = caps.hasFleetService;
        statusMessage = hasSensors
            ? 'Connected to ${node.name} · 2M PHY'
            : 'Connected to ${node.name} (Fleet · MTU ${caps.negotiatedMtu}'
                '${caps.negotiatedMtu <= 23 ? " · polling" : ""})';
        notifyListeners();

        // Always subscribe to Fleet Snapshot if the node exposes 000A.
        if (hasFleetService) {
          _ble.subscribeFleet(
            onPacket: (snap) {
              _lastFleetNotifyAt = DateTime.now();
              fleet = snap;
              _recordFleetHistory(snap);
              notifyListeners();
            },
            onError: (e) {
              statusMessage = 'Fleet err: $e';
              notifyListeners();
            },
          );
          try {
            final initial = await _ble.readFleet();
            fleet = initial;
            _recordFleetHistory(initial);
            notifyListeners();
          } catch (_) {
            // Live notifies or fallback poll will populate fleet entries.
          }
          _startFleetPollFallback();
        }

        // Gateway-only nodes (ESP32-S3) have no onboard IMU/env sensors.
        if (!hasSensors) {
          return;
        }

        // Reset chart buffers when attaching to a fresh sensor node.
        rmsHistory
          ..clear()
          ..addAll(List<double>.filled(historyLen, 0.0));
        spectrumBins = List<double>.filled(63, 0.0, growable: false);

        // Subscribe to telemetry immediately (unencrypted notify).
        _ble.subscribeTelemetry(
          onPacket: _onBleTelemetry,
          onError: (e) {
            statusMessage = 'Telemetry err: $e';
            notifyListeners();
          },
        );
        // Subscribe to live 63-bin spectrum stream.
        _ble.subscribeSpectrum(
          onPacket: (pkt) {
            spectrumBins = pkt.binsMms;
            notifyListeners();
          },
          onError: (e) {
            statusMessage = 'Spectrum err: $e';
            notifyListeners();
          },
        );
        // Subscribe to multi-sensor aux telemetry stream.
        _ble.subscribeAux(
          onPacket: (pkt) {
            aux = pkt;
            notifyListeners();
          },
          onError: (e) {
            statusMessage = 'Aux err: $e';
            notifyListeners();
          },
        );

        // Reading encrypted characteristics triggers implicit SMP bonding.
        try {
          sampling = await _ble.readSamplingConfig();
          thresholds = await _ble.readAlertThresholds();
          provisioning = await _ble.readProvisioning();
          sensorConfig = await _ble.readSensorConfig();
          statusMessage = 'Connected to ${node.name} · Bonded · 2M PHY';
          notifyListeners();
        } catch (e) {
          statusMessage = 'Config read pending pairing ($e)';
          notifyListeners();
        }
      },
      onError: (err) {
        _resetConnectionState('Connection failed: $err');
      },
    );
  }

  void _onBleTelemetry(TelemetryPacket pkt) {
    telemetry = pkt;
    simFault = pkt.simFaultActive;
    rmsHistory.removeAt(0);
    rmsHistory.add(pkt.rmsVelMms.clamp(0.0, 20.0));
    notifyListeners();
  }

  void disconnect() {
    if (isMqttConnected || isMqttConnecting) {
      unawaited(_mqtt.disconnect());
      _resetConnectionState('MQTT disconnected');
      return;
    }
    _ble.disconnect();
    _resetConnectionState('Disconnected');
  }

  // --- Fleet Commands (000B over BLE or cmd/* over MQTT) ---

  Future<void> pingFleet(int targetAddr) async {
    final hex = '0x${targetAddr.toRadixString(16).padLeft(4, '0').toUpperCase()}';
    if (isMqttConnected) {
      try {
        _mqtt.publishPing(targetAddr);
        statusMessage = 'MQTT ping → $hex (${mqttConfig.pingTopic})';
      } catch (e) {
        statusMessage = 'MQTT ping failed: $e';
      }
      notifyListeners();
      return;
    }
    if (!isBleConnected || !hasFleetService) {
      statusMessage = 'Connect via BLE or Cloud MQTT first';
      notifyListeners();
      return;
    }
    try {
      await _ble.sendFleetCommand(
        FleetCommand(targetAddr: targetAddr, cmd: FleetCommand.cmdHealthGet),
      );
      statusMessage = 'Sent Mesh HEALTH_GET → $hex';
      // Also pull a fresh snapshot via GATT Read in case MTU stayed at 23.
      try {
        final next = await _ble.readFleet();
        fleet = next;
        _recordFleetHistory(next);
      } catch (_) {}
    } catch (e) {
      statusMessage = 'Fleet ping failed: $e';
    }
    notifyListeners();
  }

  Future<void> setFleetThresholds(int targetAddr, double warn, double crit) async {
    final hex = '0x${targetAddr.toRadixString(16).padLeft(4, '0').toUpperCase()}';
    if (isMqttConnected) {
      try {
        _mqtt.publishThresholds(targetAddr, warn, crit);
        statusMessage =
            'MQTT thresh → $hex (${warn.toStringAsFixed(1)}/${crit.toStringAsFixed(1)} mm/s)';
      } catch (e) {
        statusMessage = 'MQTT threshold failed: $e';
      }
      notifyListeners();
      return;
    }
    if (!isBleConnected || !hasFleetService) {
      statusMessage = 'Connect via BLE or Cloud MQTT first';
      notifyListeners();
      return;
    }
    try {
      await _ble.sendFleetCommand(
        FleetCommand(
          targetAddr: targetAddr,
          cmd: FleetCommand.cmdSetThresh,
          warnMms: warn,
          critMms: crit,
        ),
      );
      statusMessage =
          'Sent Mesh SET_THRESH → $hex (${warn.toStringAsFixed(1)}/${crit.toStringAsFixed(1)} mm/s)';
    } catch (e) {
      statusMessage = 'Fleet threshold failed: $e';
    }
    notifyListeners();
  }

  // --- Configurator Actions ---

  void selectPreset(MachinePreset next) {
    preset = next;
    notifyListeners();
  }

  Future<void> updateSampling(SamplingConfig next) async {
    sampling = next;
    if (!isBleConnected) {
      statusMessage = 'Connect to NanoVib first';
      notifyListeners();
      return;
    }
    try {
      await _ble.writeSamplingConfig(next);
      statusMessage = 'Saved ${next.odrHz} Hz · ${next.fftSize} pt · ±${next.accelRangeG} g';
    } catch (e) {
      statusMessage = 'Sampling write failed: $e';
    }
    notifyListeners();
  }

  Future<void> updateThresholds({double? warn, double? crit}) async {
    var w = warn ?? thresholds.velWarnMms;
    var c = crit ?? thresholds.velCritMms;

    if (warn != null && w > c - 0.2) {
      c = (w + 0.2).clamp(3.0, 10.0);
      w = math.min(w, c - 0.2);
    }
    if (crit != null && c < w + 0.2) {
      w = (c - 0.2).clamp(1.0, 6.0);
      c = math.max(c, w + 0.2);
    }

    thresholds = thresholds.copyWith(velWarnMms: w, velCritMms: c);
    notifyListeners();
  }

  Future<void> commitThresholds() async {
    if (!isBleConnected) return;
    try {
      await _ble.writeAlertThresholds(thresholds);
      statusMessage =
          'Thresholds saved (${thresholds.velWarnMms.toStringAsFixed(1)} / ${thresholds.velCritMms.toStringAsFixed(1)} mm/s)';
    } catch (e) {
      statusMessage = 'Threshold write failed: $e';
    }
    notifyListeners();
  }

  Future<void> saveFreqBounds(int minHz, int maxHz) async {
    thresholds = thresholds.copyWith(peakFreqMinHz: minHz, peakFreqMaxHz: maxHz);
    if (isBleConnected) {
      await commitThresholds();
    } else {
      notifyListeners();
    }
  }

  Future<void> saveProvisioning(ProvisioningConfig next) async {
    provisioning = next;
    if (!isBleConnected) {
      statusMessage = 'Connect to NanoVib first';
      notifyListeners();
      return;
    }
    try {
      await _ble.writeProvisioning(next);
      statusMessage = next.locked
          ? 'Node provisioned & locked'
          : 'Provisioning updated';
    } catch (e) {
      statusMessage = 'Provisioning write failed: $e';
    }
    notifyListeners();
  }

  Future<void> updateSensorConfig(SensorConfig next) async {
    sensorConfig = next;
    if (!isBleConnected) {
      statusMessage = 'Connect to NanoVib first';
      notifyListeners();
      return;
    }
    try {
      await _ble.writeSensorConfig(next);
      statusMessage = 'Sensor config saved (poll ${next.auxPollMs} ms)';
    } catch (e) {
      statusMessage = 'Sensor config write failed: $e';
    }
    notifyListeners();
  }

  Future<void> sendCommand(ControlCommand cmd) async {
    if (!isBleConnected) {
      statusMessage = 'Connect to NanoVib first';
      notifyListeners();
      return;
    }
    try {
      await _ble.sendControlCommand(cmd);
      if (cmd == ControlCommand.stop) isAcquiring = false;
      if (cmd == ControlCommand.start) isAcquiring = true;
      if (cmd == ControlCommand.simToggle) simFault = !simFault;
      statusMessage = 'Sent command: ${cmd.name}';
    } catch (e) {
      statusMessage = 'Command failed: $e';
    }
    notifyListeners();
  }

  @override
  void dispose() {
    _stopFleetPoll();
    _stopMqttAgeTimer();
    unawaited(_mqtt.disconnect());
    _ble.dispose();
    super.dispose();
  }
}
