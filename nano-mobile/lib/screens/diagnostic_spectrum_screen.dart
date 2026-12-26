import 'package:flutter/material.dart';

import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';
import '../widgets/charts.dart';

/// Interface 1 (`#spectrum`): Signal-red Diagnostic FFT Velocity Spectrum view
/// with ISO 10816 reference lines, touch crosshair cursor, and 5-row KPI table.
class DiagnosticSpectrumScreen extends StatefulWidget {
  const DiagnosticSpectrumScreen({super.key, required this.controller});

  final VibController controller;

  @override
  State<DiagnosticSpectrumScreen> createState() =>
      _DiagnosticSpectrumScreenState();
}

class _DiagnosticSpectrumScreenState extends State<DiagnosticSpectrumScreen> {
  String _selected = 'bearing'; // 'live', 'healthy', 'bearing', 'imbalance'
  double? _cursorFreq;
  double? _cursorAmp;

  @override
  Widget build(BuildContext context) {
    final c = widget.controller;
    final t = c.telemetry;
    final isLive = _selected == 'live';
    final values = isLive ? c.spectrumBins : c.referenceCurve(_selected);
    final maxFreq = isLive ? c.sampling.odrHz / 2.0 : 200.0;

    final (title, rms, pkFreq, pkAmp, crest, bands, note) = switch (_selected) {
      'live' => (
          c.isBleConnected ? 'LIVE NODE' : 'OFFLINE',
          '${t.rmsVelMms.toStringAsFixed(1)} MM/S',
          '${t.peakFreqHz.toStringAsFixed(1)} HZ',
          '${t.peakAmpMms.toStringAsFixed(2)} MM/S',
          t.crestFactor.toStringAsFixed(1),
          '${t.bandLowMms.toStringAsFixed(1)} / ${t.bandMidMms.toStringAsFixed(1)} / ${t.bandHighMms.toStringAsFixed(1)}',
          c.isBleConnected
              ? 'Live FFT velocity spectrum streamed directly from Nano 33 BLE Sense Rev 2 (63 bins, 0.01 mm/s resolution).'
              : 'Disconnected. Connect to NanoVib in the Nodes tab to stream real BMI270 FFT frames.',
        ),
      'healthy' => (
          'HEALTHY BASELINE',
          '1.8 MM/S',
          '24.2 HZ',
          '1.60 MM/S',
          '2.9',
          '0.9 / 0.5 / 0.1',
          'Clean 1× running-speed peak at 24.2 Hz (1,450 rpm) with low harmonics and flat noise floor inside ISO 10816 Zone A/B.',
        ),
      'imbalance' => (
          'IMBALANCE',
          '7.2 MM/S',
          '24.2 HZ',
          '7.00 MM/S',
          '2.1',
          '5.8 / 0.9 / 0.4',
          'Dominant 1× peak at 24.2 Hz crosses the ISO 10816 C/D boundary (7.1 mm/s) while crest factor stays sinusoidal near 2.1.',
        ),
      _ => (
          'OUTER-RACE WEAR',
          '4.6 MM/S',
          '87.0 HZ',
          '2.40 MM/S',
          '4.8',
          '1.7 / 1.9 / 1.0',
          'Outer-race wear on the same pump: a peak at 87 Hz with sidebands ±24.2 Hz (62.8 and 111.2 Hz), plus a higher noise floor.',
        ),
    };

    final readout = (_cursorFreq != null && _cursorAmp != null)
        ? '$title · ${_cursorFreq!.toStringAsFixed(1)} HZ · ${_cursorAmp!.toStringAsFixed(2)} MM/S'
        : '$title · $rms RMS · PEAK $pkFreq';

    return ColoredBox(
      color: NanoTheme.signalBand,
      child: SingleChildScrollView(
        padding: const EdgeInsets.all(14),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            const SizedBox(height: 6),
            Text(
              'BMI270 · ${c.sampling.odrHz} HZ ODR · ${c.sampling.fftSize}-POINT HANN · 287 µS / FRAME',
              style: NanoTheme.mono(
                size: 10,
                color: Colors.white.withValues(alpha: 0.85),
                letterSpacing: 0.6,
              ),
            ),
            const SizedBox(height: 12),
            Container(
              decoration: BoxDecoration(
                color: NanoTheme.signalPanel,
                border: Border.all(color: Colors.white.withValues(alpha: 0.30)),
              ),
              padding: const EdgeInsets.all(14),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  // Condition tabs
                  Wrap(
                    spacing: 0,
                    runSpacing: 0,
                    children: [
                      _CondTab(
                        label: 'Live',
                        active: _selected == 'live',
                        onTap: () => setState(() {
                          _selected = 'live';
                          _cursorFreq = _cursorAmp = null;
                        }),
                      ),
                      _CondTab(
                        label: 'Healthy',
                        active: _selected == 'healthy',
                        onTap: () => setState(() {
                          _selected = 'healthy';
                          _cursorFreq = _cursorAmp = null;
                        }),
                      ),
                      _CondTab(
                        label: 'Bearing',
                        active: _selected == 'bearing',
                        onTap: () => setState(() {
                          _selected = 'bearing';
                          _cursorFreq = _cursorAmp = null;
                        }),
                      ),
                      _CondTab(
                        label: 'Imbalance',
                        active: _selected == 'imbalance',
                        onTap: () => setState(() {
                          _selected = 'imbalance';
                          _cursorFreq = _cursorAmp = null;
                        }),
                      ),
                    ],
                  ),
                  const SizedBox(height: 10),
                  Row(
                    children: [
                      Expanded(
                        child: Text(
                          readout,
                          overflow: TextOverflow.ellipsis,
                          style: NanoTheme.mono(
                            size: 10,
                            color: Colors.white.withValues(alpha: 0.95),
                            letterSpacing: 0.5,
                          ),
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 4),
                  Text(
                    '— VELOCITY   --- ISO 10816 B/C (2.8) · C/D (7.1)',
                    style: NanoTheme.mono(
                      size: 9,
                      color: Colors.white.withValues(alpha: 0.72),
                    ),
                  ),
                  const SizedBox(height: 12),
                  DiagnosticSpectrumChart(
                    values: values,
                    maxFreqHz: maxFreq,
                    onCursorChanged: (f, a) => setState(() {
                      _cursorFreq = f;
                      _cursorAmp = a;
                    }),
                  ),
                  const SizedBox(height: 6),
                  Text(
                    'DRAG ACROSS CURVE TO INSPECT · LONG-PRESS TO CLEAR',
                    style: NanoTheme.mono(
                      size: 9,
                      color: Colors.white.withValues(alpha: 0.58),
                    ),
                  ),
                  const SizedBox(height: 14),
                  Container(
                    height: 1,
                    color: Colors.white.withValues(alpha: 0.24),
                  ),
                  const SizedBox(height: 14),
                  Text(
                    note,
                    style: const TextStyle(
                      color: Colors.white,
                      fontSize: 13.5,
                      height: 1.45,
                    ),
                  ),
                  const SizedBox(height: 14),
                  _KpiRow(label: 'RMS VELOCITY', value: rms),
                  _KpiRow(label: 'PEAK FREQUENCY', value: pkFreq),
                  _KpiRow(label: 'PEAK AMPLITUDE', value: pkAmp),
                  _KpiRow(label: 'CREST FACTOR', value: crest),
                  _KpiRow(label: '3-BAND ENERGY', value: bands, isLast: true),
                ],
              ),
            ),
            const SizedBox(height: 12),
            Text(
              'ISO 10816 ZONE BOUNDARIES SHOWN FOR CLASS I MACHINERY (2.8 / 7.1 MM/S RMS).',
              style: NanoTheme.mono(
                size: 9,
                color: Colors.white.withValues(alpha: 0.75),
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _CondTab extends StatelessWidget {
  const _CondTab({
    required this.label,
    required this.active,
    required this.onTap,
  });

  final String label;
  final bool active;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 11, vertical: 8),
        decoration: BoxDecoration(
          color: active ? Colors.white : Colors.transparent,
          border: Border.all(color: Colors.white.withValues(alpha: 0.80)),
        ),
        child: Text(
          label,
          style: NanoTheme.mono(
            size: 11,
            weight: FontWeight.w600,
            color: active ? NanoTheme.signalPanel : Colors.white,
          ),
        ),
      ),
    );
  }
}

class _KpiRow extends StatelessWidget {
  const _KpiRow({
    required this.label,
    required this.value,
    this.isLast = false,
  });

  final String label;
  final String value;
  final bool isLast;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 9),
      decoration: BoxDecoration(
        border: Border(
          bottom: isLast
              ? BorderSide.none
              : BorderSide(color: Colors.white.withValues(alpha: 0.22)),
        ),
      ),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: [
          Text(
            label,
            style: NanoTheme.mono(
              size: 10,
              color: Colors.white.withValues(alpha: 0.78),
            ),
          ),
          Text(
            value,
            style: NanoTheme.mono(
              size: 11,
              weight: FontWeight.w700,
              color: Colors.white,
            ),
          ),
        ],
      ),
    );
  }
}
