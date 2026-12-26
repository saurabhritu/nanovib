import 'package:flutter/material.dart';

import '../models/gatt_schema.dart';
import '../state/vib_controller.dart';
import '../theme/ostinato_theme.dart';

class ProvisioningSheet extends StatefulWidget {
  const ProvisioningSheet({super.key, required this.controller});

  final VibController controller;

  @override
  State<ProvisioningSheet> createState() => _ProvisioningSheetState();
}

class _ProvisioningSheetState extends State<ProvisioningSheet> {
  late final TextEditingController _nodeCtrl;
  late final TextEditingController _zoneCtrl;
  late final TextEditingController _minFreqCtrl;
  late final TextEditingController _maxFreqCtrl;
  late bool _locked;

  @override
  void initState() {
    super.initState();
    final prov = widget.controller.provisioning;
    final thr = widget.controller.thresholds;
    _nodeCtrl = TextEditingController(text: prov.nodeId);
    _zoneCtrl = TextEditingController(text: prov.zone);
    _minFreqCtrl = TextEditingController(text: '${thr.peakFreqMinHz}');
    _maxFreqCtrl = TextEditingController(text: '${thr.peakFreqMaxHz}');
    _locked = prov.locked;
  }

  @override
  void dispose() {
    _nodeCtrl.dispose();
    _zoneCtrl.dispose();
    _minFreqCtrl.dispose();
    _maxFreqCtrl.dispose();
    super.dispose();
  }

  Future<void> _save() async {
    final minHz = int.tryParse(_minFreqCtrl.text.trim()) ?? 10;
    final maxHz = int.tryParse(_maxFreqCtrl.text.trim()) ?? 200;
    await widget.controller.saveProvisioning(
      ProvisioningConfig(
        nodeId: _nodeCtrl.text.trim(),
        zone: _zoneCtrl.text.trim(),
        locked: _locked,
      ),
    );
    if (maxHz > minHz) {
      await widget.controller.saveFreqBounds(minHz, maxHz);
    }
    if (mounted) Navigator.pop(context);
  }

  @override
  Widget build(BuildContext context) {
    final readOnly = widget.controller.provisioning.locked;
    return Padding(
      padding: EdgeInsets.only(
        left: 20,
        right: 20,
        top: 20,
        bottom: MediaQuery.of(context).viewInsets.bottom + 24,
      ),
      child: Column(
        mainAxisSize: MainAxisSize.min,
        crossAxisAlignment: CrossAxisAlignment.start,
        children: [
          Text(
            'PROVISIONING & BAND BOUNDS',
            style: NanoTheme.mono(
              size: 11,
              weight: FontWeight.w700,
              color: NanoTheme.muted,
              letterSpacing: 1.0,
            ),
          ),
          const SizedBox(height: 14),
          TextField(
            controller: _nodeCtrl,
            enabled: !readOnly,
            maxLength: 15,
            decoration: const InputDecoration(
              labelText: 'Node ID (ASCII)',
              border: OutlineInputBorder(),
            ),
          ),
          const SizedBox(height: 8),
          TextField(
            controller: _zoneCtrl,
            enabled: !readOnly,
            maxLength: 15,
            decoration: const InputDecoration(
              labelText: 'Deployment Zone Tag',
              border: OutlineInputBorder(),
            ),
          ),
          Row(
            children: [
              Expanded(
                child: TextField(
                  controller: _minFreqCtrl,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: 'Peak min (Hz)',
                    border: OutlineInputBorder(),
                  ),
                ),
              ),
              const SizedBox(width: 12),
              Expanded(
                child: TextField(
                  controller: _maxFreqCtrl,
                  keyboardType: TextInputType.number,
                  decoration: const InputDecoration(
                    labelText: 'Peak max (Hz)',
                    border: OutlineInputBorder(),
                  ),
                ),
              ),
            ],
          ),
          const SizedBox(height: 8),
          SwitchListTile(
            contentPadding: EdgeInsets.zero,
            title: const Text('Commissioning lock'),
            subtitle: Text(
              readOnly
                  ? 'Locked on NVS (use Factory Reset to unlock)'
                  : 'Prevents accidental Node ID / Zone edits',
              style: const TextStyle(fontSize: 12, color: NanoTheme.muted),
            ),
            value: _locked,
            onChanged: readOnly ? null : (v) => setState(() => _locked = v),
          ),
          const SizedBox(height: 12),
          SizedBox(
            width: double.infinity,
            height: 46,
            child: FilledButton(
              style: FilledButton.styleFrom(
                backgroundColor: NanoTheme.ink,
                shape: const RoundedRectangleBorder(),
              ),
              onPressed: _save,
              child: Text(
                'WRITE TO NVS',
                style: NanoTheme.mono(size: 12, color: Colors.white),
              ),
            ),
          ),
        ],
      ),
    );
  }
}
