import 'package:flutter/material.dart';

/// Industrial instrumentation palette & typography tokens inspired by
/// the Ostinato VX-01 reference UI.
class NanoTheme {
  static const Color bg = Color(0xFFFFFFFF);
  static const Color surface = Color(0xFFF5F3F2);
  static const Color surface2 = Color(0xFFECE9E7);
  static const Color ink = Color(0xFF2A2624);
  static const Color ink2 = Color(0xFF5A5451);
  static const Color muted = Color(0xFF736D6A);
  static const Color line = Color(0xFFDEDAD8);
  static const Color lineStrong = Color(0xFFC7C1BE);

  // Signal red accent (peak bar, slider thumb, diagnostic spectrum band)
  static const Color signal = Color(0xFFD83A1C);
  static const Color signalBand = Color(0xFFB82B11);
  static const Color signalPanel = Color(0xFF9D200B);
  static const Color signalDeep = Color(0xFFA0240E);
  static const Color signalTint = Color(0xFFFBEFEB);

  // Semantic alert tokens
  static const Color ok = Color(0xFF2E8E5E);
  static const Color okInk = Color(0xFF1F6A44);
  static const Color okBg = Color(0xFFEFF8F2);
  static const Color okBorder = Color(0xFFBDE0CC);

  static const Color warn = Color(0xFFC58B1E);
  static const Color warnInk = Color(0xFF7D560E);
  static const Color warnBg = Color(0xFFFDF6E7);
  static const Color warnBorder = Color(0xFFE8D19A);

  static const Color critBorder = Color(0xFFEAB7AB);

  static TextStyle mono({
    double size = 12,
    FontWeight weight = FontWeight.w500,
    Color color = ink,
    double letterSpacing = 0.2,
  }) {
    return TextStyle(
      fontFamily: 'Menlo',
      fontFamilyFallback: const ['monospace', 'Courier'],
      fontSize: size,
      fontWeight: weight,
      color: color,
      letterSpacing: letterSpacing,
      fontFeatures: const [FontFeature.tabularFigures()],
    );
  }

  static ThemeData build() {
    return ThemeData(
      useMaterial3: true,
      scaffoldBackgroundColor: surface,
      colorScheme: const ColorScheme.light(
        primary: signal,
        onPrimary: Colors.white,
        surface: bg,
        onSurface: ink,
        outline: line,
      ),
      dividerColor: line,
      appBarTheme: const AppBarTheme(
        backgroundColor: bg,
        foregroundColor: ink,
        elevation: 0,
        scrolledUnderElevation: 0,
        centerTitle: false,
      ),
      sliderTheme: SliderThemeData(
        activeTrackColor: ink,
        inactiveTrackColor: line,
        thumbColor: signal,
        overlayColor: signal.withValues(alpha: 0.14),
        trackHeight: 3,
        thumbShape: const RoundSliderThumbShape(enabledThumbRadius: 7),
      ),
    );
  }
}
