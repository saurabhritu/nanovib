import 'package:flutter/material.dart';

import 'screens/diagnostic_spectrum_screen.dart';
import 'screens/discovery_screen.dart';
import 'screens/fleet_screen.dart';
import 'screens/live_node_screen.dart';
import 'screens/sensors_screen.dart';
import 'state/vib_controller.dart';
import 'theme/ostinato_theme.dart';

void main() {
  runApp(const NanoVibApp());
}

class NanoVibApp extends StatefulWidget {
  const NanoVibApp({super.key});

  @override
  State<NanoVibApp> createState() => _NanoVibAppState();
}

class _NanoVibAppState extends State<NanoVibApp> {
  final VibController _controller = VibController();
  int _tab = 4; // Start on Nodes tab to connect directly to hardware.

  @override
  void dispose() {
    _controller.dispose();
    super.dispose();
  }

  Widget _connectionBadge(VibController c) {
    final (label, color) = switch (c.mode) {
      AppConnectionMode.mqttConnected => (
          'CLOUD · MQTT',
          NanoTheme.ok,
        ),
      AppConnectionMode.mqttConnecting => (
          'MQTT…',
          NanoTheme.warn,
        ),
      AppConnectionMode.bleConnected when c.isGatewayConnected => (
          'GW · ESP32-S3',
          NanoTheme.warn,
        ),
      AppConnectionMode.bleConnected => (
          'NANO · 2M',
          NanoTheme.ok,
        ),
      AppConnectionMode.bleConnecting => (
          'CONNECTING…',
          NanoTheme.warn,
        ),
      AppConnectionMode.disconnected => (
          'OFFLINE',
          NanoTheme.muted,
        ),
    };

    return Container(
      padding: const EdgeInsets.symmetric(horizontal: 8, vertical: 4),
      decoration: BoxDecoration(
        color: NanoTheme.surface,
        borderRadius: BorderRadius.circular(999),
        border: Border.all(color: color),
      ),
      child: Row(
        mainAxisSize: MainAxisSize.min,
        children: [
          Container(
            width: 7,
            height: 7,
            decoration: BoxDecoration(color: color, shape: BoxShape.circle),
          ),
          const SizedBox(width: 5),
          Text(
            label,
            style: NanoTheme.mono(size: 9.5, color: color, weight: FontWeight.w700),
          ),
        ],
      ),
    );
  }

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'NanoVib',
      debugShowCheckedModeBanner: false,
      theme: NanoTheme.build(),
      home: AnimatedBuilder(
        animation: _controller,
        builder: (context, _) {
          final showSensors = _controller.hasSensors;
          final pages = <Widget>[
            if (showSensors) ...[
              LiveNodeScreen(controller: _controller),
              DiagnosticSpectrumScreen(controller: _controller),
              SensorsScreen(controller: _controller),
            ],
            FleetScreen(controller: _controller),
            DiscoveryScreen(
              controller: _controller,
              onConnected: () => setState(() => _tab = 0),
              onMqttConnected: () => setState(() => _tab = 0),
            ),
          ];
          final destinations = <NavigationDestination>[
            if (showSensors) ...const [
              NavigationDestination(
                icon: Icon(Icons.monitor_heart_outlined),
                selectedIcon: Icon(Icons.monitor_heart, color: NanoTheme.signal),
                label: 'Live',
              ),
              NavigationDestination(
                icon: Icon(Icons.show_chart),
                selectedIcon: Icon(Icons.show_chart, color: NanoTheme.signal),
                label: 'Spectrum',
              ),
              NavigationDestination(
                icon: Icon(Icons.sensors_outlined),
                selectedIcon: Icon(Icons.sensors, color: NanoTheme.signal),
                label: 'Sensors',
              ),
            ],
            const NavigationDestination(
              icon: Icon(Icons.hub_outlined),
              selectedIcon: Icon(Icons.hub, color: NanoTheme.signal),
              label: 'Fleet',
            ),
            const NavigationDestination(
              icon: Icon(Icons.bluetooth_searching),
              selectedIcon: Icon(Icons.bluetooth_connected, color: NanoTheme.signal),
              label: 'Nodes',
            ),
          ];
          final activeTab = _tab.clamp(0, pages.length - 1);

          return Scaffold(
            appBar: AppBar(
              title: Row(
                children: [
                  Container(
                    width: 10,
                    height: 10,
                    decoration: const BoxDecoration(
                      color: NanoTheme.signal,
                      shape: BoxShape.circle,
                    ),
                  ),
                  const SizedBox(width: 8),
                  const Text(
                    'NANOVIB',
                    style: TextStyle(
                      fontSize: 15,
                      fontWeight: FontWeight.w800,
                      letterSpacing: 1.4,
                    ),
                  ),
                ],
              ),
              actions: [
                Center(child: _connectionBadge(_controller)),
                if (_controller.isAnyConnected || _controller.isConnecting)
                  IconButton(
                    tooltip: 'Disconnect',
                    icon: const Icon(Icons.link_off, size: 19),
                    onPressed: () {
                      _controller.disconnect();
                      setState(() => _tab = pages.length - 1);
                    },
                  )
                else
                  const SizedBox(width: 12),
              ],
              bottom: PreferredSize(
                preferredSize: const Size.fromHeight(1),
                child: Container(height: 1, color: NanoTheme.line),
              ),
            ),
            body: IndexedStack(
              index: activeTab,
              children: pages,
            ),
            bottomNavigationBar: Container(
              decoration: const BoxDecoration(
                color: NanoTheme.bg,
                border: Border(top: BorderSide(color: NanoTheme.line)),
              ),
              child: NavigationBar(
                height: 62,
                backgroundColor: NanoTheme.bg,
                indicatorColor: NanoTheme.surface2,
                selectedIndex: activeTab,
                onDestinationSelected: (i) => setState(() => _tab = i),
                destinations: destinations,
              ),
            ),
          );
        },
      ),
    );
  }
}
