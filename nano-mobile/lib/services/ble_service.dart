import 'dart:async';
import 'dart:io' show Platform;

import 'package:flutter/foundation.dart';
import 'package:flutter_reactive_ble/flutter_reactive_ble.dart';
import 'package:permission_handler/permission_handler.dart';

import '../models/gatt_schema.dart';

class DiscoveredNode {
  const DiscoveredNode({
    required this.id,
    required this.name,
    required this.rssi,
  });

  final String id;
  final String name;
  final int rssi;

  bool get isGateway => name.toUpperCase().contains('GW');
}

class NodeCapabilities {
  const NodeCapabilities({
    required this.hasSensorStreams,
    required this.hasFleetService,
    this.negotiatedMtu = 23,
  });

  final bool hasSensorStreams;
  final bool hasFleetService;
  final int negotiatedMtu;
}

/// BLE GATT client using `flutter_reactive_ble` (BSD-3-Clause).
///
/// Key design notes matching `mobile-stack-decision.md`:
///  - Implicit SMP bonding triggers automatically on encrypted reads/writes.
///  - 2M PHY is requested by the Zephyr nRF52840 peripheral on connect.
///  - `requestMtu(247)` runs conditionally on Android only, after connect.
class NanoBleService {
  NanoBleService();

  FlutterReactiveBle? _bleInstance;
  FlutterReactiveBle get _ble => _bleInstance ??= FlutterReactiveBle();

  final Uuid _svcUuid = Uuid.parse(GattUuids.service);
  final Uuid _provUuid = Uuid.parse(GattUuids.provisioning);
  final Uuid _samplUuid = Uuid.parse(GattUuids.samplingConfig);
  final Uuid _threshUuid = Uuid.parse(GattUuids.alertThresholds);
  final Uuid _telemUuid = Uuid.parse(GattUuids.telemetry);
  final Uuid _ctrlUuid = Uuid.parse(GattUuids.controlCommand);
  final Uuid _specUuid = Uuid.parse(GattUuids.spectrumBins);
  final Uuid _scfgUuid = Uuid.parse(GattUuids.sensorConfig);
  final Uuid _auxUuid = Uuid.parse(GattUuids.auxTelemetry);
  final Uuid _fleetUuid = Uuid.parse(GattUuids.fleetSnapshot);
  final Uuid _fcmdUuid = Uuid.parse(GattUuids.fleetCommand);

  StreamSubscription<DiscoveredDevice>? _scanSub;
  StreamSubscription<ConnectionStateUpdate>? _connSub;
  StreamSubscription<List<int>>? _telemSub;
  StreamSubscription<List<int>>? _specSub;
  StreamSubscription<List<int>>? _auxSub;
  StreamSubscription<List<int>>? _fleetSub;

  String? _connectedId;
  String? get connectedId => _connectedId;

  Future<bool> ensurePermissions() async {
    if (kIsWeb) return false;
    if (Platform.isAndroid) {
      final statuses = await [
        Permission.bluetoothScan,
        Permission.bluetoothConnect,
        Permission.locationWhenInUse,
      ].request();
      return statuses[Permission.bluetoothScan]?.isGranted == true &&
          statuses[Permission.bluetoothConnect]?.isGranted == true;
    }
    return true; // iOS prompts automatically via Info.plist usage descriptions.
  }

  void startScan({
    required void Function(DiscoveredNode node) onDevice,
    required void Function(Object error) onError,
  }) {
    stopScan();
    _scanSub = _ble
        .scanForDevices(
          withServices: [_svcUuid],
          scanMode: ScanMode.lowLatency,
          requireLocationServicesEnabled: false,
        )
        .listen(
          (device) {
            onDevice(
              DiscoveredNode(
                id: device.id,
                name: device.name.isNotEmpty ? device.name : 'NanoVib',
                rssi: device.rssi,
              ),
            );
          },
          onError: onError,
        );
  }

  void stopScan() {
    _scanSub?.cancel();
    _scanSub = null;
  }

  QualifiedCharacteristic _char(String deviceId, Uuid uuid) {
    return QualifiedCharacteristic(
      serviceId: _svcUuid,
      characteristicId: uuid,
      deviceId: deviceId,
    );
  }

  void connect({
    required String deviceId,
    required void Function(DeviceConnectionState state) onState,
    required void Function(NodeCapabilities caps) onReady,
    required void Function(Object error) onError,
  }) {
    disconnect();
    _connSub = _ble
        .connectToDevice(
          id: deviceId,
          connectionTimeout: const Duration(seconds: 10),
        )
        .listen(
          (update) async {
            onState(update.connectionState);
            if (update.connectionState == DeviceConnectionState.connected) {
              _connectedId = deviceId;
              var caps = const NodeCapabilities(
                hasSensorStreams: true,
                hasFleetService: false,
              );
              var mtu = 23;
              try {
                // Allow link/PHY settle, then negotiate MTU BEFORE discovery
                // so Android Bluedroid + Zephyr both lock in MTU 247 cleanly.
                await Future<void>.delayed(const Duration(milliseconds: 200));
                if (!kIsWeb && Platform.isAndroid) {
                  try {
                    mtu = await _ble.requestMtu(deviceId: deviceId, mtu: 247);
                  } catch (e) {
                    debugPrint('Initial requestMtu(247) failed: $e');
                  }
                }
                await _ble.discoverAllServices(deviceId);
                // Retry once after service discovery if Bluedroid stayed at 23.
                if (!kIsWeb && Platform.isAndroid && mtu <= 23) {
                  await Future<void>.delayed(const Duration(milliseconds: 250));
                  try {
                    mtu = await _ble.requestMtu(deviceId: deviceId, mtu: 247);
                  } catch (e) {
                    debugPrint('Retry requestMtu(247) failed: $e');
                  }
                }
                final services = await _ble.getDiscoveredServices(deviceId);
                final nanoSvc = services
                    .where((s) => s.id == _svcUuid)
                    .toList(growable: false);
                if (nanoSvc.isNotEmpty) {
                  final charIds =
                      nanoSvc.first.characteristics.map((c) => c.id).toSet();
                  caps = NodeCapabilities(
                    hasSensorStreams: charIds.contains(_telemUuid),
                    hasFleetService: charIds.contains(_fleetUuid),
                    negotiatedMtu: mtu,
                  );
                }
              } catch (_) {
                // Continue with safe defaults if discovery metadata is sparse.
              }
              onReady(caps);
            } else if (update.connectionState ==
                DeviceConnectionState.disconnected) {
              _cleanupSubscriptions();
              _connectedId = null;
            }
          },
          onError: onError,
        );
  }

  void _cleanupSubscriptions() {
    _telemSub?.cancel();
    _telemSub = null;
    _specSub?.cancel();
    _specSub = null;
    _auxSub?.cancel();
    _auxSub = null;
    _fleetSub?.cancel();
    _fleetSub = null;
  }

  void disconnect() {
    _cleanupSubscriptions();
    _connSub?.cancel();
    _connSub = null;
    _connectedId = null;
  }

  void subscribeTelemetry({
    required void Function(TelemetryPacket packet) onPacket,
    required void Function(Object error) onError,
  }) {
    final id = _connectedId;
    if (id == null) return;
    _telemSub?.cancel();
    _telemSub = _ble.subscribeToCharacteristic(_char(id, _telemUuid)).listen(
      (bytes) {
        try {
          onPacket(TelemetryPacket.decode(Uint8List.fromList(bytes)));
        } catch (e) {
          onError(e);
        }
      },
      onError: onError,
    );
  }

  void subscribeSpectrum({
    required void Function(SpectrumPacket packet) onPacket,
    required void Function(Object error) onError,
  }) {
    final id = _connectedId;
    if (id == null) return;
    _specSub?.cancel();
    _specSub = _ble.subscribeToCharacteristic(_char(id, _specUuid)).listen(
      (bytes) {
        try {
          onPacket(SpectrumPacket.decode(Uint8List.fromList(bytes)));
        } catch (e) {
          onError(e);
        }
      },
      onError: onError,
    );
  }

  void unsubscribeSpectrum() {
    _specSub?.cancel();
    _specSub = null;
  }

  Future<ProvisioningConfig> readProvisioning() async {
    final id = _connectedId!;
    final bytes = await _ble.readCharacteristic(_char(id, _provUuid));
    return ProvisioningConfig.decode(Uint8List.fromList(bytes));
  }

  Future<void> writeProvisioning(ProvisioningConfig cfg) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _provUuid),
      value: cfg.encode(),
    );
  }

  Future<SamplingConfig> readSamplingConfig() async {
    final id = _connectedId!;
    final bytes = await _ble.readCharacteristic(_char(id, _samplUuid));
    return SamplingConfig.decode(Uint8List.fromList(bytes));
  }

  Future<void> writeSamplingConfig(SamplingConfig cfg) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _samplUuid),
      value: cfg.encode(),
    );
  }

  Future<AlertThresholds> readAlertThresholds() async {
    final id = _connectedId!;
    final bytes = await _ble.readCharacteristic(_char(id, _threshUuid));
    return AlertThresholds.decode(Uint8List.fromList(bytes));
  }

  Future<void> writeAlertThresholds(AlertThresholds thr) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _threshUuid),
      value: thr.encode(),
    );
  }

  Future<void> sendControlCommand(ControlCommand cmd) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _ctrlUuid),
      value: cmd.encode(),
    );
  }

  void subscribeAux({
    required void Function(AuxTelemetry packet) onPacket,
    required void Function(Object error) onError,
  }) {
    final id = _connectedId;
    if (id == null) return;
    _auxSub?.cancel();
    _auxSub = _ble.subscribeToCharacteristic(_char(id, _auxUuid)).listen(
      (bytes) {
        try {
          onPacket(AuxTelemetry.decode(Uint8List.fromList(bytes)));
        } catch (e) {
          onError(e);
        }
      },
      onError: onError,
    );
  }

  Future<SensorConfig> readSensorConfig() async {
    final id = _connectedId!;
    final bytes = await _ble.readCharacteristic(_char(id, _scfgUuid));
    return SensorConfig.decode(Uint8List.fromList(bytes));
  }

  Future<void> writeSensorConfig(SensorConfig cfg) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _scfgUuid),
      value: cfg.encode(),
    );
  }

  void subscribeFleet({
    required void Function(FleetSnapshot snapshot) onPacket,
    required void Function(Object error) onError,
  }) {
    final id = _connectedId;
    if (id == null) return;
    _fleetSub?.cancel();
    _fleetSub = _ble.subscribeToCharacteristic(_char(id, _fleetUuid)).listen(
      (bytes) {
        try {
          onPacket(FleetSnapshot.decode(Uint8List.fromList(bytes)));
        } catch (e) {
          onError(e);
        }
      },
      onError: onError,
    );
  }

  Future<FleetSnapshot> readFleet() async {
    final id = _connectedId!;
    final bytes = await _ble.readCharacteristic(_char(id, _fleetUuid));
    return FleetSnapshot.decode(Uint8List.fromList(bytes));
  }

  Future<void> sendFleetCommand(FleetCommand cmd) async {
    final id = _connectedId!;
    await _ble.writeCharacteristicWithResponse(
      _char(id, _fcmdUuid),
      value: cmd.encode(),
    );
  }

  void dispose() {
    stopScan();
    disconnect();
  }
}
