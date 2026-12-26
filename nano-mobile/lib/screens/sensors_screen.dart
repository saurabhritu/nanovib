import 'package:flutter/material.dart';

import '../models/gatt_schema.dart';
import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';

/// Phase 6 Multi-Sensor Hub, Hands-Free Controls & LED Pattern Legend.
class SensorsScreen extends StatelessWidget {
  const SensorsScreen({super.key, required this.controller});

  final VibController controller;

  @override
  Widget build(BuildContext context) {
    final c = controller;
    final a = c.aux;
    final sc = c.sensorConfig;

    bool hasBit(int bit) => (sc.sensorMask & bit) != 0;
    bool hasFlag(int bit) => (sc.flags & bit) != 0;

    void toggleBit(int bit) {
      c.updateSensorConfig(sc.copyWith(sensorMask: sc.sensorMask ^ bit));
    }

    void toggleFlag(int bit) {
      c.updateSensorConfig(sc.copyWith(flags: sc.flags ^ bit));
    }

    return SingleChildScrollView(
      padding: const EdgeInsets.all(14),
      child: Column(
        crossAxisAlignment: CrossAxisAlignment.stretch,
        children: [
          // --- Live Auxiliary Sensor Readouts ---
          Container(
            decoration: BoxDecoration(
              color: NanoTheme.bg,
              border: Border.all(color: NanoTheme.lineStrong),
            ),
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Row(
                  mainAxisAlignment: MainAxisAlignment.spaceBetween,
                  children: [
                    Text(
                      'ONBOARD SENSORS',
                      style: NanoTheme.mono(
                        size: 10,
                        weight: FontWeight.w700,
                        color: NanoTheme.muted,
                        letterSpacing: 1.0,
                      ),
                    ),
                    Text(
                      a.isDark ? 'NIGHT' : 'DAYLIGHT',
                      style: NanoTheme.mono(
                        size: 10,
                        weight: FontWeight.w700,
                        color: a.isDark ? NanoTheme.warnInk : NanoTheme.okInk,
                      ),
                    ),
                  ],
                ),
                const SizedBox(height: 12),
                _SensorRow(
                  label: 'BMI270 Gyro RMS',
                  value: '${a.gyroRmsDps.toStringAsFixed(1)} °/s',
                  enabled: hasBit(SensorMaskBits.gyro),
                  onToggle: () => toggleBit(SensorMaskBits.gyro),
                ),
                _SensorRow(
                  label: 'HS3003 Temp / RH',
                  value: '${a.tempC.toStringAsFixed(1)} °C · ${a.humidityPct.toStringAsFixed(0)}%',
                  enabled: hasBit(SensorMaskBits.hs3003),
                  onToggle: () => toggleBit(SensorMaskBits.hs3003),
                ),
                _SensorRow(
                  label: 'nRF52840 Die Temp',
                  value: '${a.dieTempC.toStringAsFixed(1)} °C',
                  enabled: hasBit(SensorMaskBits.dieTemp),
                  onToggle: () => toggleBit(SensorMaskBits.dieTemp),
                ),
                _SensorRow(
                  label: 'LPS22HB Pressure',
                  value: '${a.pressureHpa.toStringAsFixed(1)} hPa',
                  enabled: hasBit(SensorMaskBits.lps22hb),
                  onToggle: () => toggleBit(SensorMaskBits.lps22hb),
                ),
                _SensorRow(
                  label: 'BMM150 Mag Norm',
                  value: '${a.magTotalUt.toStringAsFixed(1)} µT',
                  enabled: hasBit(SensorMaskBits.bmm150),
                  onToggle: () => toggleBit(SensorMaskBits.bmm150),
                ),
                _SensorRow(
                  label: 'APDS9960 Light',
                  value: '${a.lightLux} lux',
                  enabled: hasBit(SensorMaskBits.light),
                  onToggle: () => toggleBit(SensorMaskBits.light),
                ),
                _SensorRow(
                  label: 'APDS9960 Proximity',
                  value: 'raw ${a.proxRaw}',
                  enabled: hasBit(SensorMaskBits.prox),
                  onToggle: () => toggleBit(SensorMaskBits.prox),
                  isLast: true,
                ),
              ],
            ),
          ),

          const SizedBox(height: 12),

          // --- Latency / Power / Hands-Free Controls ---
          Container(
            decoration: BoxDecoration(
              color: NanoTheme.bg,
              border: Border.all(color: NanoTheme.lineStrong),
            ),
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  'BEHAVIOR & LATENCY',
                  style: NanoTheme.mono(
                    size: 10,
                    weight: FontWeight.w700,
                    color: NanoTheme.muted,
                    letterSpacing: 1.0,
                  ),
                ),
                const SizedBox(height: 10),
                Row(
                  children: [
                    const Expanded(
                      child: Text('Aux poll interval', style: TextStyle(fontSize: 13)),
                    ),
                    Container(
                      height: 38,
                      padding: const EdgeInsets.symmetric(horizontal: 10),
                      decoration: BoxDecoration(
                        border: Border.all(color: NanoTheme.lineStrong),
                      ),
                      child: DropdownButtonHideUnderline(
                        child: DropdownButton<int>(
                          value: [250, 500, 1000, 5000, 10000, 60000]
                                  .contains(sc.auxPollMs)
                              ? sc.auxPollMs
                              : 1000,
                          style: NanoTheme.mono(size: 12),
                          items: const [
                            DropdownMenuItem(value: 250, child: Text('250 ms')),
                            DropdownMenuItem(value: 500, child: Text('500 ms')),
                            DropdownMenuItem(value: 1000, child: Text('1 s')),
                            DropdownMenuItem(value: 5000, child: Text('5 s')),
                            DropdownMenuItem(value: 10000, child: Text('10 s')),
                            DropdownMenuItem(value: 60000, child: Text('60 s')),
                          ],
                          onChanged: (v) {
                            if (v != null) {
                              c.updateSensorConfig(sc.copyWith(auxPollMs: v));
                            }
                          },
                        ),
                      ),
                    ),
                  ],
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Night auto-dim LEDs', style: TextStyle(fontSize: 13)),
                  subtitle: Text(
                    'Below ${sc.lightNightLux} lux',
                    style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                  ),
                  value: hasFlag(SensorConfigFlags.ledAutoDim),
                  onChanged: (_) => toggleFlag(SensorConfigFlags.ledAutoDim),
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('Wave gesture → BLE TX on/off', style: TextStyle(fontSize: 13)),
                  subtitle: const Text(
                    'Hover 0.15–1.5 s over APDS9960',
                    style: TextStyle(fontSize: 11, color: NanoTheme.muted),
                  ),
                  value: hasFlag(SensorConfigFlags.gestureBleTx),
                  onChanged: (_) => toggleFlag(SensorConfigFlags.gestureBleTx),
                ),
                SwitchListTile(
                  contentPadding: EdgeInsets.zero,
                  title: const Text('5 s cover → Factory reset NVS', style: TextStyle(fontSize: 13)),
                  subtitle: const Text(
                    'Touchless long-press (Nano has no user button)',
                    style: TextStyle(fontSize: 11, color: NanoTheme.muted),
                  ),
                  value: hasFlag(SensorConfigFlags.proxReset),
                  onChanged: (_) => toggleFlag(SensorConfigFlags.proxReset),
                ),
                Row(
                  children: [
                    SizedBox(
                      width: 82,
                      child: Text('Night lux', style: const TextStyle(fontSize: 12)),
                    ),
                    Expanded(
                      child: Slider(
                        value: sc.lightNightLux.toDouble().clamp(5, 200),
                        min: 5,
                        max: 200,
                        divisions: 39,
                        onChanged: (v) => c.updateSensorConfig(
                          sc.copyWith(lightNightLux: v.round()),
                        ),
                      ),
                    ),
                    SizedBox(
                      width: 56,
                      child: Text(
                        '${sc.lightNightLux} lx',
                        textAlign: TextAlign.right,
                        style: NanoTheme.mono(size: 10),
                      ),
                    ),
                  ],
                ),
                Row(
                  children: [
                    SizedBox(
                      width: 82,
                      child: Text('Temp warn', style: const TextStyle(fontSize: 12)),
                    ),
                    Expanded(
                      child: Slider(
                        value: sc.tempWarnC.toDouble().clamp(30, 85),
                        min: 30,
                        max: 85,
                        divisions: 55,
                        onChanged: (v) => c.updateSensorConfig(
                          sc.copyWith(tempWarnC: v.round()),
                        ),
                      ),
                    ),
                    SizedBox(
                      width: 56,
                      child: Text(
                        '${sc.tempWarnC} °C',
                        textAlign: TextAlign.right,
                        style: NanoTheme.mono(size: 10),
                      ),
                    ),
                  ],
                ),
              ],
            ),
          ),

          const SizedBox(height: 12),

          // --- LED Pattern Legend ---
          Container(
            decoration: BoxDecoration(
              color: NanoTheme.bg,
              border: Border.all(color: NanoTheme.lineStrong),
            ),
            padding: const EdgeInsets.all(16),
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  'BOARD LED PATTERNS',
                  style: NanoTheme.mono(
                    size: 10,
                    weight: FontWeight.w700,
                    color: NanoTheme.muted,
                    letterSpacing: 1.0,
                  ),
                ),
                const SizedBox(height: 10),
                const _LedRow(color: NanoTheme.ok, label: 'Green heartbeat (2 s)', desc: 'Nominal'),
                const _LedRow(color: NanoTheme.warn, label: 'Amber double-blink', desc: 'Warning'),
                const _LedRow(color: NanoTheme.signal, label: 'Red fast strobe', desc: 'Critical'),
                const _LedRow(color: Color(0xFF2855C5), label: 'Red / Blue alternating', desc: 'HW Fault'),
                const _LedRow(color: Color(0xFFD99B00), label: 'Yellow slow blink', desc: 'BLE Adv'),
                const _LedRow(color: Color(0xFFB37B00), label: 'Yellow solid ON', desc: 'Connected'),
                const _LedRow(color: Color(0xFF0097A7), label: 'Cyan triple-flash', desc: 'Confirm / Reset'),
              ],
            ),
          ),
        ],
      ),
    );
  }
}

class _SensorRow extends StatelessWidget {
  const _SensorRow({
    required this.label,
    required this.value,
    required this.enabled,
    required this.onToggle,
    this.isLast = false,
  });

  final String label;
  final String value;
  final bool enabled;
  final VoidCallback onToggle;
  final bool isLast;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 4),
      decoration: BoxDecoration(
        border: Border(
          bottom: isLast
              ? BorderSide.none
              : const BorderSide(color: NanoTheme.line),
        ),
      ),
      child: Row(
        children: [
          Expanded(
            child: Column(
              crossAxisAlignment: CrossAxisAlignment.start,
              children: [
                Text(
                  label,
                  style: TextStyle(
                    fontSize: 13,
                    color: enabled ? NanoTheme.ink : NanoTheme.muted,
                  ),
                ),
                Text(
                  enabled ? value : 'DISABLED',
                  style: NanoTheme.mono(
                    size: 11,
                    weight: FontWeight.w600,
                    color: enabled ? NanoTheme.ink2 : NanoTheme.muted,
                  ),
                ),
              ],
            ),
          ),
          Switch(
            value: enabled,
            activeTrackColor: NanoTheme.ink,
            onChanged: (_) => onToggle(),
          ),
        ],
      ),
    );
  }
}

class _LedRow extends StatelessWidget {
  const _LedRow({required this.color, required this.label, required this.desc});

  final Color color;
  final String label;
  final String desc;

  @override
  Widget build(BuildContext context) {
    return Padding(
      padding: const EdgeInsets.symmetric(vertical: 4),
      child: Row(
        children: [
          Container(
            width: 9,
            height: 9,
            decoration: BoxDecoration(color: color, shape: BoxShape.circle),
          ),
          const SizedBox(width: 10),
          Expanded(child: Text(label, style: const TextStyle(fontSize: 12.5))),
          Text(desc, style: NanoTheme.mono(size: 10, color: NanoTheme.muted)),
        ],
      ),
    );
  }
}
