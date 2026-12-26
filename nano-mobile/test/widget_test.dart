import 'package:flutter_test/flutter_test.dart';
import 'package:nano_mobile/main.dart';

void main() {
  testWidgets('NanoVibApp starts on Nodes tab without demo mode', (tester) async {
    await tester.pumpWidget(const NanoVibApp());
    expect(find.text('NANOVIB'), findsOneWidget);
    expect(find.text('OFFLINE'), findsOneWidget);
    expect(find.text('SCAN FOR NANOVIB'), findsOneWidget);
    expect(find.text('DEMO'), findsNothing);
    expect(find.text('Live'), findsOneWidget);
    expect(find.text('Spectrum'), findsOneWidget);
    expect(find.text('Sensors'), findsOneWidget);
    expect(find.text('Fleet'), findsOneWidget);
    expect(find.text('Nodes'), findsOneWidget);

    await tester.tap(find.text('Live'));
    await tester.pump();
    expect(find.text('RMS VELOCITY'), findsOneWidget);

    await tester.tap(find.text('Spectrum'));
    await tester.pump();
    expect(find.text('OUTER-RACE WEAR · 4.6 MM/S RMS · PEAK 87.0 HZ'), findsOneWidget);
  });
}
