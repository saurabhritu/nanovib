import 'dart:math' as math;

import 'package:flutter/material.dart';

import '../theme/ostinato_theme.dart';

/// Rolling 60-sample RMS velocity trend chart with live moving Warn/Crit lines.
class RmsTrendChart extends StatelessWidget {
  const RmsTrendChart({
    super.key,
    required this.history,
    required this.warnMms,
    required this.critMms,
  });

  final List<double> history;
  final double warnMms;
  final double critMms;

  @override
  Widget build(BuildContext context) {
    final maxVal = math.max(
      8.0,
      math.max(critMms + 0.8, history.isEmpty ? 8.0 : history.reduce(math.max) + 0.6),
    );
    return CustomPaint(
      size: const Size(double.infinity, 130),
      painter: _RmsTrendPainter(
        history: history,
        warnMms: warnMms,
        critMms: critMms,
        maxVal: maxVal,
      ),
    );
  }
}

class _RmsTrendPainter extends CustomPainter {
  _RmsTrendPainter({
    required this.history,
    required this.warnMms,
    required this.critMms,
    required this.maxVal,
  });

  final List<double> history;
  final double warnMms;
  final double critMms;
  final double maxVal;

  double _y(double v, double h) => h - 8 - (v.clamp(0.0, maxVal) / maxVal) * (h - 16);

  @override
  void paint(Canvas canvas, Size size) {
    final gridPaint = Paint()
      ..color = NanoTheme.line
      ..strokeWidth = 1;

    for (final frac in [0.25, 0.5, 0.75]) {
      final gy = size.height * frac;
      canvas.drawLine(Offset(0, gy), Offset(size.width, gy), gridPaint);
    }

    _drawDashedHLine(canvas, size.width, _y(warnMms, size.height), NanoTheme.warn, 5, 4);
    _drawDashedHLine(canvas, size.width, _y(critMms, size.height), NanoTheme.signal, 7, 4);

    if (history.length < 2) return;

    final line = Path();
    final fill = Path();
    for (var i = 0; i < history.length; i++) {
      final x = (i / (history.length - 1)) * size.width;
      final y = _y(history[i], size.height);
      if (i == 0) {
        line.moveTo(x, y);
        fill.moveTo(x, size.height - 8);
        fill.lineTo(x, y);
      } else {
        line.lineTo(x, y);
        fill.lineTo(x, y);
      }
    }
    fill.lineTo(size.width, size.height - 8);
    fill.close();

    canvas.drawPath(
      fill,
      Paint()..color = NanoTheme.ink.withValues(alpha: 0.06),
    );
    canvas.drawPath(
      line,
      Paint()
        ..color = NanoTheme.ink
        ..strokeWidth = 1.8
        ..style = PaintingStyle.stroke
        ..strokeJoin = StrokeJoin.round,
    );
  }

  void _drawDashedHLine(
    Canvas canvas,
    double width,
    double y,
    Color color,
    double dash,
    double gap,
  ) {
    final p = Paint()
      ..color = color.withValues(alpha: 0.85)
      ..strokeWidth = 1.2;
    double x = 0;
    while (x < width) {
      canvas.drawLine(Offset(x, y), Offset(math.min(x + dash, width), y), p);
      x += dash + gap;
    }
  }

  @override
  bool shouldRepaint(covariant _RmsTrendPainter old) =>
      old.warnMms != warnMms ||
      old.critMms != critMms ||
      old.maxVal != maxVal ||
      !identical(old.history, history);
}

/// 48-bar live FFT spectrum chart (peak bars highlighted in signal red).
class LiveSpectrumBars extends StatelessWidget {
  const LiveSpectrumBars({super.key, required this.bins});

  final List<double> bins;

  @override
  Widget build(BuildContext context) {
    return CustomPaint(
      size: const Size(double.infinity, 96),
      painter: _SpectrumBarsPainter(bins),
    );
  }
}

class _SpectrumBarsPainter extends CustomPainter {
  _SpectrumBarsPainter(this.bins);

  final List<double> bins;

  @override
  void paint(Canvas canvas, Size size) {
    if (bins.isEmpty) return;

    // Resample cleanly to 48 visual bars preserving local peaks.
    const barCount = 48;
    final resampled = List<double>.generate(barCount, (i) {
      final start = (i * bins.length) ~/ barCount;
      final end = math.max(start + 1, ((i + 1) * bins.length) ~/ barCount);
      var mx = 0.0;
      for (var k = start; k < end && k < bins.length; k++) {
        if (bins[k] > mx) mx = bins[k];
      }
      return mx;
    });

    final maxV = math.max(0.5, resampled.reduce(math.max));
    final slot = size.width / barCount;
    final gap = math.max(1.2, slot * 0.22);
    final barW = math.max(1.5, slot - gap);

    final basePaint = Paint()..color = NanoTheme.ink;
    final peakPaint = Paint()..color = NanoTheme.signal;

    for (var i = 0; i < barCount; i++) {
      final norm = (resampled[i] / maxV).clamp(0.0, 1.0);
      final heightFrac = math.max(0.04, math.pow(norm, 0.68).toDouble());
      final h = heightFrac * size.height;
      final x = i * slot;
      canvas.drawRect(
        Rect.fromLTWH(x, size.height - h, barW, h),
        norm > 0.60 ? peakPaint : basePaint,
      );
    }
  }

  @override
  bool shouldRepaint(covariant _SpectrumBarsPainter old) => true;
}

/// High-contrast signal-red continuous FFT velocity curve with ISO 10816 lines
/// and touch/drag crosshair cursor (matches Ostinato VX-01 `#spectrum`).
class DiagnosticSpectrumChart extends StatefulWidget {
  const DiagnosticSpectrumChart({
    super.key,
    required this.values,
    required this.maxFreqHz,
    required this.onCursorChanged,
  });

  final List<double> values;
  final double maxFreqHz;
  final void Function(double? freqHz, double? ampMms) onCursorChanged;

  @override
  State<DiagnosticSpectrumChart> createState() =>
      _DiagnosticSpectrumChartState();
}

class _DiagnosticSpectrumChartState extends State<DiagnosticSpectrumChart> {
  double? _cursorFrac;

  void _updateCursor(Offset local, double width) {
    final f = (local.dx / width).clamp(0.0, 1.0);
    setState(() => _cursorFrac = f);
    if (widget.values.isEmpty) return;
    final idx = (f * (widget.values.length - 1)).round();
    widget.onCursorChanged(f * widget.maxFreqHz, widget.values[idx]);
  }

  void _clearCursor() {
    setState(() => _cursorFrac = null);
    widget.onCursorChanged(null, null);
  }

  @override
  Widget build(BuildContext context) {
    return LayoutBuilder(
      builder: (context, constraints) {
        const leftPad = 30.0;
        const bottomPad = 20.0;
        final plotW = math.max(10.0, constraints.maxWidth - leftPad);

        return GestureDetector(
          behavior: HitTestBehavior.opaque,
          onTapDown: (d) => _updateCursor(
            Offset(d.localPosition.dx - leftPad, d.localPosition.dy),
            plotW,
          ),
          onHorizontalDragUpdate: (d) => _updateCursor(
            Offset(d.localPosition.dx - leftPad, d.localPosition.dy),
            plotW,
          ),
          onTapUp: (_) {},
          onLongPressEnd: (_) => _clearCursor(),
          child: SizedBox(
            height: 250,
            width: double.infinity,
            child: CustomPaint(
              painter: _DiagnosticCurvePainter(
                values: widget.values,
                maxFreqHz: widget.maxFreqHz,
                cursorFrac: _cursorFrac,
                leftPad: leftPad,
                bottomPad: bottomPad,
              ),
            ),
          ),
        );
      },
    );
  }
}

class _DiagnosticCurvePainter extends CustomPainter {
  _DiagnosticCurvePainter({
    required this.values,
    required this.maxFreqHz,
    required this.cursorFrac,
    required this.leftPad,
    required this.bottomPad,
  });

  final List<double> values;
  final double maxFreqHz;
  final double? cursorFrac;
  final double leftPad;
  final double bottomPad;

  static const double _maxY = 8.0;

  @override
  void paint(Canvas canvas, Size size) {
    final plotW = size.width - leftPad;
    final plotH = size.height - bottomPad;
    double yFor(double v) => plotH - (v.clamp(0.0, _maxY) / _maxY) * plotH;

    final grid = Paint()
      ..color = Colors.white.withValues(alpha: 0.16)
      ..strokeWidth = 1;

    // Horizontal grid + Y labels (0, 2, 4, 6, 8 mm/s)
    for (final yv in [0.0, 2.0, 4.0, 6.0, 8.0]) {
      final y = yFor(yv);
      canvas.drawLine(Offset(leftPad, y), Offset(size.width, y), grid);
      _drawText(
        canvas,
        yv.toInt().toString(),
        Offset(2, y - 6),
        Colors.white.withValues(alpha: 0.72),
      );
    }

    // Vertical grid + X labels (0 .. maxFreqHz)
    final steps = 4;
    for (var s = 0; s <= steps; s++) {
      final x = leftPad + (s / steps) * plotW;
      canvas.drawLine(Offset(x, 0), Offset(x, plotH), grid);
      final label = ((s / steps) * maxFreqHz).round().toString();
      _drawText(
        canvas,
        label,
        Offset(math.min(x - 6, size.width - 26), plotH + 4),
        Colors.white.withValues(alpha: 0.72),
      );
    }

    // ISO 10816 B/C (2.8 mm/s) & C/D (7.1 mm/s) dashed reference lines
    _drawDashed(
      canvas,
      leftPad,
      size.width,
      yFor(2.8),
      Colors.white.withValues(alpha: 0.58),
      2,
      5,
    );
    _drawDashed(
      canvas,
      leftPad,
      size.width,
      yFor(7.1),
      Colors.white.withValues(alpha: 0.85),
      6,
      4,
    );

    if (values.length < 2) return;

    final line = Path();
    final fill = Path();
    for (var i = 0; i < values.length; i++) {
      final x = leftPad + (i / (values.length - 1)) * plotW;
      final y = yFor(values[i]);
      if (i == 0) {
        line.moveTo(x, y);
        fill.moveTo(x, plotH);
        fill.lineTo(x, y);
      } else {
        line.lineTo(x, y);
        fill.lineTo(x, y);
      }
    }
    fill.lineTo(leftPad + plotW, plotH);
    fill.close();

    canvas.drawPath(fill, Paint()..color = Colors.white.withValues(alpha: 0.14));
    canvas.drawPath(
      line,
      Paint()
        ..color = Colors.white
        ..strokeWidth = 2.4
        ..style = PaintingStyle.stroke
        ..strokeJoin = StrokeJoin.round,
    );

    if (cursorFrac != null) {
      final cx = leftPad + cursorFrac! * plotW;
      final idx = (cursorFrac! * (values.length - 1)).round();
      final cy = yFor(values[idx]);
      canvas.drawLine(
        Offset(cx, 0),
        Offset(cx, plotH),
        Paint()
          ..color = Colors.white.withValues(alpha: 0.65)
          ..strokeWidth = 1,
      );
      canvas.drawCircle(Offset(cx, cy), 5, Paint()..color = Colors.white);
      canvas.drawCircle(
        Offset(cx, cy),
        3,
        Paint()..color = NanoTheme.signalPanel,
      );
    }
  }

  void _drawDashed(
    Canvas canvas,
    double startX,
    double endX,
    double y,
    Color color,
    double dash,
    double gap,
  ) {
    final p = Paint()
      ..color = color
      ..strokeWidth = 1.2;
    var x = startX;
    while (x < endX) {
      canvas.drawLine(Offset(x, y), Offset(math.min(x + dash, endX), y), p);
      x += dash + gap;
    }
  }

  void _drawText(Canvas canvas, String text, Offset pos, Color color) {
    final tp = TextPainter(
      text: TextSpan(text: text, style: NanoTheme.mono(size: 10, color: color)),
      textDirection: TextDirection.ltr,
    )..layout();
    tp.paint(canvas, pos);
  }

  @override
  bool shouldRepaint(covariant _DiagnosticCurvePainter old) =>
      old.cursorFrac != cursorFrac ||
      old.maxFreqHz != maxFreqHz ||
      !identical(old.values, values);
}
