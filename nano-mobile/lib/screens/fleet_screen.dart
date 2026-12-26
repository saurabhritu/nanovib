import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../models/gatt_schema.dart';
import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';

/// Live BLE Mesh Fleet Health view backed by GATT `000A`/`000B` OR Cloud MQTT
/// dynamic wildcard (`<prefix>/fleet/#`) so re-provisioned IDs appear automatically.
class FleetScreen extends StatelessWidget {
  const FleetScreen({super.key, required this.controller});

  final VibController controller;

  Color _stateColor(VibState s) => switch (s) {
        VibState.critical => NanoTheme.signal,
        VibState.warning => NanoTheme.warn,
        VibState.nominal => NanoTheme.ok,
      };

  String _formatUptime(int seconds) {
    final h = seconds ~/ 3600;
    final m = (seconds % 3600) ~/ 60;
    final s = seconds % 60;
    if (h > 0) return '${h}h ${m}m';
    if (m > 0) return '${m}m ${s}s';
    return '${s}s';
  }

  Future<void> _showThreshDialog(
    BuildContext context,
    FleetNodeEntry node,
  ) async {
    var warn = controller.thresholds.velWarnMms;
    var crit = controller.thresholds.velCritMms;

    await showDialog<void>(
      context: context,
      builder: (ctx) => StatefulBuilder(
        builder: (ctx, setState) => AlertDialog(
          backgroundColor: NanoTheme.surface,
          title: Text(
            'SET THRESHOLDS · ${node.addrHex}',
            style: NanoTheme.mono(size: 13, color: NanoTheme.ink, weight: FontWeight.w700),
          ),
          content: Column(
            mainAxisSize: MainAxisSize.min,
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Text(
                'Warn: ${warn.toStringAsFixed(1)} mm/s',
                style: NanoTheme.mono(size: 12, color: NanoTheme.warn),
              ),
              Slider(
                value: warn,
                min: 0.5,
                max: 6.0,
                activeColor: NanoTheme.warn,
                onChanged: (v) => setState(() {
                  warn = v;
                  if (crit < warn + 0.2) crit = warn + 0.2;
                }),
              ),
              Text(
                'Crit: ${crit.toStringAsFixed(1)} mm/s',
                style: NanoTheme.mono(size: 12, color: NanoTheme.signal),
              ),
              Slider(
                value: crit,
                min: 1.0,
                max: 12.0,
                activeColor: NanoTheme.signal,
                onChanged: (v) => setState(() {
                  crit = v;
                  if (warn > crit - 0.2) warn = crit - 0.2;
                }),
              ),
            ],
          ),
          actions: [
            TextButton(
              onPressed: () => Navigator.pop(ctx),
              child: const Text('CANCEL'),
            ),
            FilledButton(
              onPressed: () {
                controller.setFleetThresholds(node.addr, warn, crit);
                Navigator.pop(ctx);
              },
              child: Text(controller.isMqttConnected ? 'SEND MQTT' : 'SEND MESH'),
            ),
          ],
        ),
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    final fleet = controller.fleet;
    final gw = controller.gatewayStatus;
    final hasStale = fleet.entries.any((e) => e.ageS > 30);
    final modeTag = controller.isMqttConnected
        ? 'CLOUD · MQTT'
        : (controller.isBleConnected
            ? (controller.hasSensors ? 'NANO + MESH' : 'GATEWAY ONLY')
            : 'OFFLINE');

    return ListView(
      padding: const EdgeInsets.all(14),
      children: [
        Container(
          padding: const EdgeInsets.all(14),
          decoration: BoxDecoration(
            color: NanoTheme.surface,
            borderRadius: BorderRadius.circular(12),
            border: Border.all(color: NanoTheme.line),
          ),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Row(
                children: [
                  Expanded(
                    child: Column(
                      crossAxisAlignment: CrossAxisAlignment.start,
                      children: [
                        Text(
                          controller.isMqttConnected
                              ? 'GLOBAL FLEET · DYNAMIC DISCOVERY'
                              : 'BLE MESH FLEET',
                          style: NanoTheme.mono(
                            size: 10.5,
                            color: NanoTheme.muted,
                            weight: FontWeight.w700,
                          ),
                        ),
                        const SizedBox(height: 4),
                        Text(
                          '${fleet.entries.length} nodes  ·  ${fleet.seqGapsTotal} seq gaps',
                          style: NanoTheme.mono(
                            size: 16,
                            color: NanoTheme.ink,
                            weight: FontWeight.w700,
                          ),
                        ),
                        const SizedBox(height: 2),
                        Text(
                          controller.isMqttConnected
                              ? '$modeTag  ·  ${controller.mqttConfig.fleetWildcardTopic}'
                              : '$modeTag  ·  Group 0xC001',
                          style: NanoTheme.mono(size: 10.5, color: NanoTheme.signal),
                        ),
                      ],
                    ),
                  ),
                  FilledButton.tonalIcon(
                    onPressed: () =>
                        controller.pingFleet(FleetSnapshot.defaultGroupAddr),
                    icon: const Icon(Icons.radar, size: 16),
                    label: const Text('PING'),
                  ),
                ],
              ),
              if (gw != null || hasStale) ...[
                const SizedBox(height: 10),
                Row(
                  children: [
                    if (gw != null)
                      Container(
                        padding: const EdgeInsets.symmetric(
                          horizontal: 8,
                          vertical: 4,
                        ),
                        decoration: BoxDecoration(
                          color: NanoTheme.surface2,
                          borderRadius: BorderRadius.circular(6),
                          border: Border.all(
                            color: gw.online ? NanoTheme.ok : NanoTheme.signal,
                          ),
                        ),
                        child: Text(
                          gw.online
                              ? 'GW ${gw.addr} · ONLINE · ${_formatUptime(gw.uptimeS)}'
                              : 'GW ${gw.addr} · OFFLINE',
                          style: NanoTheme.mono(
                            size: 9.5,
                            color: gw.online ? NanoTheme.ok : NanoTheme.signal,
                            weight: FontWeight.w700,
                          ),
                        ),
                      ),
                    const Spacer(),
                    if (hasStale)
                      TextButton.icon(
                        onPressed: () => controller.clearStaleFleetNodes(),
                        icon: const Icon(Icons.cleaning_services_outlined, size: 14),
                        label: Text(
                          'CLEAR STALE',
                          style: NanoTheme.mono(size: 10, color: NanoTheme.warn),
                        ),
                      ),
                  ],
                ),
              ],
            ],
          ),
        ),
        const SizedBox(height: 12),
        if (controller.statusMessage != null)
          Padding(
            padding: const EdgeInsets.only(bottom: 10),
            child: Text(
              controller.statusMessage!,
              style: NanoTheme.mono(size: 10.5, color: NanoTheme.muted),
            ),
          ),
        if (!controller.hasSensors && controller.isAnyConnected)
          Padding(
            padding: const EdgeInsets.only(bottom: 10),
            child: Container(
              padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 8),
              decoration: BoxDecoration(
                color: NanoTheme.surface2,
                borderRadius: BorderRadius.circular(8),
                border: Border.all(color: NanoTheme.line),
              ),
              child: Text(
                controller.isMqttConnected
                    ? 'Subscribing dynamically to ${controller.mqttConfig.fleetWildcardTopic}. '
                        'New node IDs after re-provisioning appear automatically.'
                    : 'Connected to NanoVib-GW (ESP32-S3): fleet health only. '
                        'Connect to a Nano 33 BLE Sense node for live FFT & onboard sensors.',
                style: NanoTheme.mono(size: 10.5, color: NanoTheme.muted),
              ),
            ),
          ),
        if (fleet.entries.isEmpty)
          Container(
            padding: const EdgeInsets.all(24),
            decoration: BoxDecoration(
              color: NanoTheme.surface,
              borderRadius: BorderRadius.circular(12),
              border: Border.all(color: NanoTheme.line),
            ),
            child: Center(
              child: Text(
                controller.isMqttConnected
                    ? 'Listening on ${controller.mqttConfig.fleetWildcardTopic} for health packets…'
                    : 'Waiting for Mesh HEALTH_STATUS packets on group 0xC001…',
                textAlign: TextAlign.center,
                style: NanoTheme.mono(size: 12, color: NanoTheme.muted),
              ),
            ),
          )
        else
          for (final n in fleet.entries) _nodeCard(context, n),
      ],
    );
  }

  Widget _nodeCard(BuildContext context, FleetNodeEntry n) {
    final isStale = n.ageS > 30;
    final history = controller.fleetRmsHistory[n.addr] ?? const <double>[];
    final borderColor = isStale
        ? NanoTheme.line
        : (n.state == VibState.nominal ? NanoTheme.line : _stateColor(n.state));

    return Padding(
      padding: const EdgeInsets.only(bottom: 10),
      child: Opacity(
        opacity: isStale ? 0.62 : 1.0,
        child: Container(
          padding: const EdgeInsets.all(14),
          decoration: BoxDecoration(
            color: NanoTheme.surface,
            borderRadius: BorderRadius.circular(12),
            border: Border.all(color: borderColor),
          ),
          child: Column(
            crossAxisAlignment: CrossAxisAlignment.start,
            children: [
              Row(
                children: [
                  Container(
                    width: 9,
                    height: 9,
                    decoration: BoxDecoration(
                      color: isStale ? NanoTheme.muted : _stateColor(n.state),
                      shape: BoxShape.circle,
                    ),
                  ),
                  const SizedBox(width: 8),
                  Text(
                    n.addrHex,
                    style: NanoTheme.mono(
                      size: 14,
                      color: NanoTheme.ink,
                      weight: FontWeight.w700,
                    ),
                  ),
                  const SizedBox(width: 8),
                  Text(
                    n.isGatewayLike ? 'GATEWAY' : n.state.label.toUpperCase(),
                    style: NanoTheme.mono(
                      size: 10.5,
                      color: n.isGatewayLike ? NanoTheme.muted : _stateColor(n.state),
                      weight: FontWeight.w700,
                    ),
                  ),
                  if (isStale) ...[
                    const SizedBox(width: 6),
                    Container(
                      padding: const EdgeInsets.symmetric(horizontal: 5, vertical: 1),
                      decoration: BoxDecoration(
                        border: Border.all(color: NanoTheme.warn),
                        borderRadius: BorderRadius.circular(4),
                      ),
                      child: Text(
                        'STALE',
                        style: NanoTheme.mono(size: 8.5, color: NanoTheme.warn),
                      ),
                    ),
                  ],
                  const Spacer(),
                  Text(
                    n.rssi == 0 ? 'SELF' : '${n.rssi} dBm',
                    style: NanoTheme.mono(size: 11, color: NanoTheme.muted),
                  ),
                ],
              ),
              const SizedBox(height: 10),
              Row(
                children: [
                  _metric(
                    'RMS',
                    n.isGatewayLike ? '—' : '${n.rmsVelMms.toStringAsFixed(2)} mm/s',
                  ),
                  _metric(
                    'PEAK',
                    n.isGatewayLike ? '—' : '${n.peakFreqHz.toStringAsFixed(1)} Hz',
                  ),
                  _metric('TEMP', n.isGatewayLike ? '—' : '${n.tempC} °C'),
                  _metric('SEQ / RX', '${n.seq} / ${n.rxCount}'),
                ],
              ),
              if (!n.isGatewayLike && history.length >= 2) ...[
                const SizedBox(height: 10),
                _buildTrendBar(history, _stateColor(n.state)),
              ],
              const SizedBox(height: 8),
              Row(
                children: [
                  Text(
                    'Age ${n.ageS}s  ·  Light ${n.lightPct}%',
                    style: NanoTheme.mono(size: 10.5, color: NanoTheme.muted),
                  ),
                  const Spacer(),
                  TextButton(
                    onPressed: () => controller.pingFleet(n.addr),
                    child: const Text('PING'),
                  ),
                  if (!n.isGatewayLike)
                    TextButton(
                      onPressed: () => _showThreshDialog(context, n),
                      child: const Text('THRESH'),
                    ),
                ],
              ),
            ],
          ),
        ),
      ),
    );
  }

  Widget _buildTrendBar(List<double> history, Color lineColor) {
    final minV = history.reduce(math.min);
    final maxV = history.reduce(math.max);
    final avgV = history.reduce((a, b) => a + b) / history.length;

    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 6),
      decoration: BoxDecoration(
        color: NanoTheme.surface2,
        borderRadius: BorderRadius.circular(6),
        border: Border.all(color: NanoTheme.line),
      ),
      child: Column(
        children: [
          SizedBox(
            height: 28,
            width: double.infinity,
            child: CustomPaint(
              painter: _SparklinePainter(values: history, color: lineColor),
            ),
          ),
          const SizedBox(height: 4),
          Row(
            mainAxisAlignment: MainAxisAlignment.spaceBetween,
            children: [
              Text(
                'MIN ${minV.toStringAsFixed(2)}',
                style: NanoTheme.mono(size: 9, color: NanoTheme.muted),
              ),
              Text(
                'AVG ${avgV.toStringAsFixed(2)} mm/s (${history.length} pts)',
                style: NanoTheme.mono(size: 9, color: NanoTheme.ink2),
              ),
              Text(
                'MAX ${maxV.toStringAsFixed(2)}',
                style: NanoTheme.mono(size: 9, color: NanoTheme.muted),
              ),
            ],
          ),
        ],
      ),
    );
  }

  Widget _metric(String label, String value) {
    return Expanded(
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(label, style: NanoTheme.mono(size: 9.5, color: NanoTheme.muted)),
          const SizedBox(height: 2),
          Text(
            value,
            style: NanoTheme.mono(
              size: 11.5,
              color: NanoTheme.ink,
              weight: FontWeight.w600,
            ),
          ),
        ],
      ),
    );
  }
}

class _SparklinePainter extends CustomPainter {
  const _SparklinePainter({required this.values, required this.color});

  final List<double> values;
  final Color color;

  @override
  void paint(Canvas canvas, Size size) {
    if (values.length < 2) return;
    final minV = values.reduce(math.min);
    final maxV = values.reduce(math.max);
    final span = math.max(maxV - minV, 0.05);

    final path = Path();
    for (var i = 0; i < values.length; i++) {
      final x = (i / (values.length - 1)) * size.width;
      final norm = (values[i] - minV) / span;
      final y = size.height - 2 - norm * (size.height - 4);
      if (i == 0) {
        path.moveTo(x, y);
      } else {
        path.lineTo(x, y);
      }
    }

    final paint = Paint()
      ..color = color
      ..style = PaintingStyle.stroke
      ..strokeWidth = 1.6
      ..strokeJoin = StrokeJoin.round;
    canvas.drawPath(path, paint);
  }

  @override
  bool shouldRepaint(covariant _SparklinePainter oldDelegate) =>
      oldDelegate.values != values || oldDelegate.color != color;
}
