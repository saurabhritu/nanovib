import 'package:flutter/material.dart';

import '../models/gatt_schema.dart';
import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';
import '../widgets/charts.dart';
import 'provisioning_sheet.dart';

/// Interface 2 (`#live`): Live Node Telemetry & Configurator UI inspired by
/// Ostinato VX-01.
class LiveNodeScreen extends StatelessWidget {
  const LiveNodeScreen({super.key, required this.controller});

  final VibController controller;

  Color _dotColor(VibState st) => switch (st) {
        VibState.nominal => NanoTheme.ok,
        VibState.warning => NanoTheme.warn,
        VibState.critical => NanoTheme.signal,
      };

  Color _inkColor(VibState st) => switch (st) {
        VibState.nominal => NanoTheme.okInk,
        VibState.warning => NanoTheme.warnInk,
        VibState.critical => NanoTheme.signalDeep,
      };

  Color _bgColor(VibState st) => switch (st) {
        VibState.nominal => NanoTheme.okBg,
        VibState.warning => NanoTheme.warnBg,
        VibState.critical => NanoTheme.signalTint,
      };

  Color _borderColor(VibState st) => switch (st) {
        VibState.nominal => NanoTheme.okBorder,
        VibState.warning => NanoTheme.warnBorder,
        VibState.critical => NanoTheme.critBorder,
      };

  @override
  Widget build(BuildContext context) {
    final c = controller;
    final t = c.telemetry;
    final st = t.state;
    final maxFreq = c.sampling.odrHz ~/ 2;

    return SingleChildScrollView(
      padding: const EdgeInsets.all(14),
      child: Container(
        decoration: BoxDecoration(
          color: NanoTheme.bg,
          border: Border.all(color: NanoTheme.lineStrong),
        ),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.stretch,
          children: [
            // --- Top status bar ---
            Container(
              padding: const EdgeInsets.symmetric(horizontal: 14, vertical: 10),
              decoration: const BoxDecoration(
                border: Border(bottom: BorderSide(color: NanoTheme.line)),
              ),
              child: Row(
                children: [
                  _StatusDot(color: _dotColor(st), blink: st == VibState.critical),
                  const SizedBox(width: 8),
                  Expanded(
                    child: Text(
                      '${c.provisioning.nodeId} · ${c.preset.machineName.toUpperCase()}',
                      overflow: TextOverflow.ellipsis,
                      style: NanoTheme.mono(size: 11, weight: FontWeight.w600),
                    ),
                  ),
                  Text(
                    c.isBleConnected ? 'BLE · 2M PHY' : 'OFFLINE',
                    style: NanoTheme.mono(
                      size: 10,
                      color: c.isBleConnected ? NanoTheme.okInk : NanoTheme.muted,
                    ),
                  ),
                ],
              ),
            ),

            // --- Hero KPI + 2x2 Secondary Readouts ---
            Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    'RMS VELOCITY',
                    style: NanoTheme.mono(
                      size: 10,
                      color: NanoTheme.muted,
                      letterSpacing: 1.0,
                    ),
                  ),
                  const SizedBox(height: 6),
                  Row(
                    crossAxisAlignment: CrossAxisAlignment.baseline,
                    textBaseline: TextBaseline.alphabetic,
                    children: [
                      Text(
                        t.rmsVelMms.toStringAsFixed(1),
                        style: NanoTheme.mono(
                          size: 54,
                          weight: FontWeight.w700,
                          color: st == VibState.nominal
                              ? NanoTheme.ink
                              : _inkColor(st),
                          letterSpacing: -1.5,
                        ),
                      ),
                      const SizedBox(width: 8),
                      Text(
                        'mm/s',
                        style: NanoTheme.mono(size: 14, color: NanoTheme.muted),
                      ),
                      const Spacer(),
                      Container(
                        padding: const EdgeInsets.symmetric(
                          horizontal: 10,
                          vertical: 5,
                        ),
                        decoration: BoxDecoration(
                          color: _bgColor(st),
                          border: Border.all(color: _borderColor(st)),
                        ),
                        child: Row(
                          mainAxisSize: MainAxisSize.min,
                          children: [
                            _StatusDot(
                              color: _dotColor(st),
                              blink: st == VibState.critical,
                            ),
                            const SizedBox(width: 6),
                            Text(
                              st.label,
                              style: NanoTheme.mono(
                                size: 11,
                                weight: FontWeight.w600,
                                color: _inkColor(st),
                              ),
                            ),
                          ],
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 16),
                  Row(
                    children: [
                      Expanded(
                        child: _MiniStat(
                          label: 'PEAK',
                          value: '${t.peakFreqHz.toStringAsFixed(1)} HZ',
                        ),
                      ),
                      const SizedBox(width: 14),
                      Expanded(
                        child: _MiniStat(
                          label: 'CREST',
                          value: t.crestFactor.toStringAsFixed(1),
                        ),
                      ),
                    ],
                  ),
                  const SizedBox(height: 8),
                  Row(
                    children: [
                      Expanded(
                        child: _MiniStat(
                          label: '1×',
                          value: '${t.peakAmpMms.toStringAsFixed(2)} MM/S',
                        ),
                      ),
                      const SizedBox(width: 14),
                      Expanded(
                        child: _MiniStat(
                          label: 'HF BAND',
                          value: '${t.bandHighMms.toStringAsFixed(2)} MM/S',
                        ),
                      ),
                    ],
                  ),
                ],
              ),
            ),

            const Divider(height: 1),

            // --- Stacked Charts: 60 s RMS Trend + 48-Bar Live Spectrum ---
            Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      Text(
                        'RMS TREND · 60 S',
                        style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                      ),
                      Text(
                        'WARN ${c.thresholds.velWarnMms.toStringAsFixed(1)} · CRIT ${c.thresholds.velCritMms.toStringAsFixed(1)}',
                        style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                      ),
                    ],
                  ),
                  const SizedBox(height: 8),
                  RmsTrendChart(
                    history: c.rmsHistory,
                    warnMms: c.thresholds.velWarnMms,
                    critMms: c.thresholds.velCritMms,
                  ),
                  const SizedBox(height: 18),
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      Text(
                        'SPECTRUM · 0–$maxFreq HZ',
                        style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                      ),
                      Text(
                        '${c.sampling.fftSize} PT · HANN · ±${c.sampling.accelRangeG} G',
                        style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                      ),
                    ],
                  ),
                  const SizedBox(height: 10),
                  LiveSpectrumBars(bins: c.spectrumBins),
                ],
              ),
            ),

            const Divider(height: 1),

            // --- Configurator Controls ---
            Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    'MACHINE PRESET',
                    style: NanoTheme.mono(
                      size: 10,
                      color: NanoTheme.muted,
                      letterSpacing: 0.9,
                    ),
                  ),
                  const SizedBox(height: 8),
                  Column(
                    children: MachinePreset.values.map((p) {
                      final active = c.preset == p;
                      return Padding(
                        padding: const EdgeInsets.only(bottom: 6),
                        child: InkWell(
                          onTap: () => c.selectPreset(p),
                          child: Container(
                            width: double.infinity,
                            height: 44,
                            alignment: Alignment.center,
                            decoration: BoxDecoration(
                              color: active ? NanoTheme.ink : NanoTheme.bg,
                              border: Border.all(color: NanoTheme.ink),
                            ),
                            child: Text(
                              p.label,
                              style: NanoTheme.mono(
                                size: 12,
                                weight: FontWeight.w600,
                                color: active ? Colors.white : NanoTheme.ink,
                              ),
                            ),
                          ),
                        ),
                      );
                    }).toList(),
                  ),

                  const SizedBox(height: 14),
                  Text(
                    'SAMPLING CONFIG',
                    style: NanoTheme.mono(
                      size: 10,
                      color: NanoTheme.muted,
                      letterSpacing: 0.9,
                    ),
                  ),
                  const SizedBox(height: 8),
                  _DropdownRow<int>(
                    label: 'ODR',
                    value: c.sampling.odrHz,
                    items: const [200, 400],
                    format: (v) => '$v Hz',
                    onChanged: (v) => c.updateSampling(c.sampling.copyWith(odrHz: v)),
                  ),
                  const SizedBox(height: 8),
                  _DropdownRow<int>(
                    label: 'FFT',
                    value: c.sampling.fftSize,
                    items: const [128, 256],
                    format: (v) => '$v pt',
                    onChanged: (v) => c.updateSampling(c.sampling.copyWith(fftSize: v)),
                  ),
                  const SizedBox(height: 8),
                  _DropdownRow<int>(
                    label: 'Range',
                    value: c.sampling.accelRangeG,
                    items: const [2, 4, 8, 16],
                    format: (v) => '±$v g',
                    onChanged: (v) =>
                        c.updateSampling(c.sampling.copyWith(accelRangeG: v)),
                  ),

                  const SizedBox(height: 16),
                  Text(
                    'ALERT THRESHOLDS',
                    style: NanoTheme.mono(
                      size: 10,
                      color: NanoTheme.muted,
                      letterSpacing: 0.9,
                    ),
                  ),
                  const SizedBox(height: 6),
                  _ThresholdSliderRow(
                    label: 'Warn',
                    value: c.thresholds.velWarnMms.clamp(1.0, 6.0),
                    min: 1.0,
                    max: 6.0,
                    onChanged: (v) => c.updateThresholds(warn: v),
                    onChangeEnd: (_) => c.commitThresholds(),
                  ),
                  _ThresholdSliderRow(
                    label: 'Critical',
                    value: c.thresholds.velCritMms.clamp(3.0, 10.0),
                    min: 3.0,
                    max: 10.0,
                    onChanged: (v) => c.updateThresholds(crit: v),
                    onChangeEnd: (_) => c.commitThresholds(),
                  ),
                ],
              ),
            ),

            const Divider(height: 1),

            // --- Action Footer ---
            Padding(
              padding: const EdgeInsets.all(16),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.stretch,
                children: [
                  SizedBox(
                    height: 44,
                    child: OutlinedButton(
                      style: OutlinedButton.styleFrom(
                        backgroundColor:
                            c.simFault ? NanoTheme.signal : NanoTheme.bg,
                        foregroundColor:
                            c.simFault ? Colors.white : NanoTheme.ink,
                        side: BorderSide(
                          color: c.simFault ? NanoTheme.signal : NanoTheme.ink,
                        ),
                        shape: const RoundedRectangleBorder(),
                      ),
                      onPressed: () => c.sendCommand(ControlCommand.simToggle),
                      child: Text(
                        c.simFault
                            ? 'Bearing wear active (tap to clear)'
                            : 'Simulate bearing wear',
                        style: NanoTheme.mono(
                          size: 12,
                          weight: FontWeight.w600,
                          color: c.simFault ? Colors.white : NanoTheme.ink,
                        ),
                      ),
                    ),
                  ),
                  const SizedBox(height: 10),
                  Wrap(
                    spacing: 8,
                    runSpacing: 8,
                    children: [
                      _ActionChip(
                        label: c.isAcquiring ? 'Stop' : 'Start',
                        onTap: () => c.sendCommand(
                          c.isAcquiring
                              ? ControlCommand.stop
                              : ControlCommand.start,
                        ),
                      ),
                      _ActionChip(
                        label: 'Zero cal',
                        onTap: () => c.sendCommand(ControlCommand.zeroCal),
                      ),
                      _ActionChip(
                        label: 'Provision',
                        onTap: () => showModalBottomSheet<void>(
                          context: context,
                          isScrollControlled: true,
                          backgroundColor: NanoTheme.bg,
                          shape: const RoundedRectangleBorder(),
                          builder: (_) => ProvisioningSheet(controller: c),
                        ),
                      ),
                      _ActionChip(
                        label: 'Factory reset',
                        onTap: () => c.sendCommand(ControlCommand.factoryReset),
                      ),
                    ],
                  ),
                  if (c.statusMessage != null) ...[
                    const SizedBox(height: 10),
                    Text(
                      c.statusMessage!.toUpperCase(),
                      style: NanoTheme.mono(size: 10, color: NanoTheme.muted),
                    ),
                  ],
                ],
              ),
            ),
          ],
        ),
      ),
    );
  }
}

class _MiniStat extends StatelessWidget {
  const _MiniStat({required this.label, required this.value});

  final String label;
  final String value;

  @override
  Widget build(BuildContext context) {
    return Container(
      padding: const EdgeInsets.symmetric(vertical: 6),
      decoration: const BoxDecoration(
        border: Border(top: BorderSide(color: NanoTheme.line)),
      ),
      child: Row(
        mainAxisAlignment: MainAxisAlignment.spaceBetween,
        children: [
          Text(label, style: NanoTheme.mono(size: 10, color: NanoTheme.muted)),
          Text(value, style: NanoTheme.mono(size: 11, weight: FontWeight.w600)),
        ],
      ),
    );
  }
}

class _DropdownRow<T> extends StatelessWidget {
  const _DropdownRow({
    required this.label,
    required this.value,
    required this.items,
    required this.format,
    required this.onChanged,
  });

  final String label;
  final T value;
  final List<T> items;
  final String Function(T) format;
  final ValueChanged<T> onChanged;

  @override
  Widget build(BuildContext context) {
    return Row(
      children: [
        SizedBox(
          width: 58,
          child: Text(
            label,
            style: const TextStyle(fontSize: 13, color: NanoTheme.ink2),
          ),
        ),
        Expanded(
          child: Container(
            height: 40,
            padding: const EdgeInsets.symmetric(horizontal: 10),
            decoration: BoxDecoration(
              border: Border.all(color: NanoTheme.lineStrong),
            ),
            child: DropdownButtonHideUnderline(
              child: DropdownButton<T>(
                value: items.contains(value) ? value : items.first,
                isExpanded: true,
                style: NanoTheme.mono(size: 12),
                items: items
                    .map(
                      (item) => DropdownMenuItem<T>(
                        value: item,
                        child: Text(format(item)),
                      ),
                    )
                    .toList(),
                onChanged: (v) {
                  if (v != null) onChanged(v);
                },
              ),
            ),
          ),
        ),
      ],
    );
  }
}

class _ThresholdSliderRow extends StatelessWidget {
  const _ThresholdSliderRow({
    required this.label,
    required this.value,
    required this.min,
    required this.max,
    required this.onChanged,
    required this.onChangeEnd,
  });

  final String label;
  final double value;
  final double min;
  final double max;
  final ValueChanged<double> onChanged;
  final ValueChanged<double> onChangeEnd;

  @override
  Widget build(BuildContext context) {
    return Row(
      children: [
        SizedBox(
          width: 58,
          child: Text(
            label,
            style: const TextStyle(fontSize: 13, color: NanoTheme.ink2),
          ),
        ),
        Expanded(
          child: Slider(
            value: value,
            min: min,
            max: max,
            divisions: ((max - min) * 10).round(),
            onChanged: onChanged,
            onChangeEnd: onChangeEnd,
          ),
        ),
        SizedBox(
          width: 72,
          child: Text(
            '${value.toStringAsFixed(1)} MM/S',
            textAlign: TextAlign.right,
            style: NanoTheme.mono(size: 10, weight: FontWeight.w600),
          ),
        ),
      ],
    );
  }
}

class _ActionChip extends StatelessWidget {
  const _ActionChip({required this.label, required this.onTap});

  final String label;
  final VoidCallback onTap;

  @override
  Widget build(BuildContext context) {
    return InkWell(
      onTap: onTap,
      child: Container(
        padding: const EdgeInsets.symmetric(horizontal: 12, vertical: 8),
        decoration: BoxDecoration(
          color: NanoTheme.surface,
          border: Border.all(color: NanoTheme.lineStrong),
        ),
        child: Text(
          label.toUpperCase(),
          style: NanoTheme.mono(size: 10, weight: FontWeight.w600),
        ),
      ),
    );
  }
}

class _StatusDot extends StatefulWidget {
  const _StatusDot({required this.color, required this.blink});

  final Color color;
  final bool blink;

  @override
  State<_StatusDot> createState() => _StatusDotState();
}

class _StatusDotState extends State<_StatusDot>
    with SingleTickerProviderStateMixin {
  late final AnimationController _anim = AnimationController(
    vsync: this,
    duration: const Duration(milliseconds: 800),
  );

  @override
  void initState() {
    super.initState();
    if (widget.blink) _anim.repeat(reverse: true);
  }

  @override
  void didUpdateWidget(covariant _StatusDot oldWidget) {
    super.didUpdateWidget(oldWidget);
    if (widget.blink && !_anim.isAnimating) {
      _anim.repeat(reverse: true);
    } else if (!widget.blink && _anim.isAnimating) {
      _anim.stop();
      _anim.value = 1.0;
    }
  }

  @override
  void dispose() {
    _anim.dispose();
    super.dispose();
  }

  @override
  Widget build(BuildContext context) {
    return FadeTransition(
      opacity: widget.blink
          ? Tween<double>(begin: 0.25, end: 1.0).animate(_anim)
          : const AlwaysStoppedAnimation(1.0),
      child: Container(
        width: 8,
        height: 8,
        decoration: BoxDecoration(color: widget.color, shape: BoxShape.circle),
      ),
    );
  }
}
