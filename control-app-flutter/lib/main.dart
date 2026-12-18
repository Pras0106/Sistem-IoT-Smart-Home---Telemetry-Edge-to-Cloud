import 'dart:async';
import 'dart:convert';

import 'package:flutter/material.dart';
import 'package:web_socket_channel/web_socket_channel.dart';

import 'models/telemetry_models.dart';
import 'services/api_service.dart';
import 'widgets/telemetry_chart.dart';

void main() {
  runApp(const SmartHomeApp());
}

class SmartHomeApp extends StatelessWidget {
  const SmartHomeApp({super.key});

  @override
  Widget build(BuildContext context) {
    return MaterialApp(
      title: 'Smart Home Edge-to-Cloud IoT',
      debugShowCheckedModeBanner: false,
      theme: ThemeData.dark().copyWith(
        scaffoldBackgroundColor: const Color(0xFF0D1117),
        colorScheme: const ColorScheme.dark(
          primary: Color(0xFF58A6FF),
          secondary: Color(0xFF3FB950),
        ),
      ),
      home: const DashboardPage(),
    );
  }
}

class DashboardPage extends StatefulWidget {
  const DashboardPage({super.key});

  @override
  State<DashboardPage> createState() => _DashboardPageState();
}

class _DashboardPageState extends State<DashboardPage> {
  static const int _maxHistory = 30;
  static const Map<String, Color> _sensorColors = {
    'SENSOR-LIVING-ROOM': Color(0xFF58A6FF),
    'SENSOR-KITCHEN': Color(0xFFF0883E),
    'SENSOR-MAIN-PANEL': Color(0xFF3FB950),
  };

  final ApiService _api = ApiService();
  WebSocketChannel? _channel;
  StreamSubscription<dynamic>? _wsSub;
  Timer? _reconnectTimer;

  bool _wsConnected = false;
  List<DeviceModel> _devices = [];
  final Map<String, TelemetryPoint> _latestBySensor = {};
  final Map<String, List<double>> _tempHistory = {};
  final Map<String, List<double>> _powerHistory = {};
  final List<AnomalyAlertModel> _alerts = [];

  @override
  void initState() {
    super.initState();
    _loadDevices();
    _connectWebSocket();
  }

  @override
  void dispose() {
    _reconnectTimer?.cancel();
    _wsSub?.cancel();
    _channel?.sink.close();
    super.dispose();
  }

  Future<void> _loadDevices() async {
    try {
      final list = await _api.fetchDevices();
      if (!mounted) return;
      setState(() => _devices = list);
    } catch (_) {
      // Backend might not be running yet; WebSocket reconnect will retry.
    }
  }

  void _connectWebSocket() {
    _wsSub?.cancel();
    _channel?.sink.close();

    try {
      final ch = _api.connectTelemetryStream();
      _channel = ch;
      setState(() => _wsConnected = true);

      _wsSub = ch.stream.listen(
        (raw) {
          if (!mounted) return;
          _handleWsMessage(raw.toString());
        },
        onError: (_) => _scheduleReconnect(),
        onDone: () => _scheduleReconnect(),
      );
    } catch (_) {
      _scheduleReconnect();
    }
  }

  void _scheduleReconnect() {
    if (!mounted) return;
    setState(() => _wsConnected = false);
    _reconnectTimer?.cancel();
    _reconnectTimer = Timer(const Duration(seconds: 3), () {
      _loadDevices();
      _connectWebSocket();
    });
  }

  void _handleWsMessage(String raw) {
    try {
      final msg = jsonDecode(raw) as Map<String, dynamic>;
      final type = msg['type'] as String? ?? '';
      final data = msg['data'] as Map<String, dynamic>? ?? {};

      if (type == 'telemetry') {
        final point = TelemetryPoint.fromJson(data);
        setState(() {
          _latestBySensor[point.deviceId] = point;
          _appendHistory(_tempHistory, point.deviceId, point.temperatureC.avg);
          _appendHistory(_powerHistory, point.deviceId, point.powerWatts.avg);
        });
      } else if (type == 'device_status') {
        final updated = DeviceModel.fromJson(data);
        setState(() {
          final idx = _devices.indexWhere((d) => d.id == updated.id);
          if (idx >= 0) {
            _devices[idx] = updated;
          }
        });
      } else if (type == 'anomaly_alert') {
        final alert = AnomalyAlertModel.fromJson(data);
        setState(() {
          _alerts.insert(0, alert);
          if (_alerts.length > 50) {
            _alerts.removeLast();
          }
        });
      }
    } catch (_) {
      // Ignore malformed frame
    }
  }

  void _appendHistory(
      Map<String, List<double>> map, String key, double value) {
    final list = map.putIfAbsent(key, () => []);
    list.add(value);
    if (list.length > _maxHistory) {
      list.removeAt(0);
    }
  }

  Future<void> _toggleActuator(DeviceModel device, bool turnOn) async {
    final nextStatus = turnOn ? 'ON' : 'OFF';
    try {
      final updated = await _api.sendDeviceCommand(device.id, nextStatus);
      if (!mounted) return;
      setState(() {
        final idx = _devices.indexWhere((d) => d.id == updated.id);
        if (idx >= 0) _devices[idx] = updated;
      });
    } catch (e) {
      if (!mounted) return;
      ScaffoldMessenger.of(context).showSnackBar(
        SnackBar(content: Text('Failed to toggle ${device.id}: $e')),
      );
    }
  }

  @override
  Widget build(BuildContext context) {
    final actuators = _devices.where((d) => d.isActuator).toList();
    final tempSeries = _sensorColors.entries
        .map((e) => ChartSeries(
              label: e.key.replaceFirst('SENSOR-', ''),
              color: e.value,
              values: _tempHistory[e.key] ?? const [],
            ))
        .toList();
    final powerSeries = _sensorColors.entries
        .map((e) => ChartSeries(
              label: e.key.replaceFirst('SENSOR-', ''),
              color: e.value,
              values: _powerHistory[e.key] ?? const [],
            ))
        .toList();

    return Scaffold(
      appBar: AppBar(
        backgroundColor: const Color(0xFF161B22),
        title: const Text(
          'Smart Home Edge-to-Cloud Telemetry',
          style: TextStyle(fontWeight: FontWeight.w600, fontSize: 18),
        ),
        actions: [
          Padding(
            padding: const EdgeInsets.symmetric(horizontal: 12),
            child: Chip(
              backgroundColor: _wsConnected
                  ? const Color(0xFF1F3A2A)
                  : const Color(0xFF3A1F24),
              avatar: Icon(
                Icons.circle,
                size: 12,
                color: _wsConnected ? const Color(0xFF3FB950) : Colors.redAccent,
              ),
              label: Text(
                _wsConnected ? 'WS Live' : 'Reconnecting...',
                style: const TextStyle(fontSize: 12),
              ),
            ),
          ),
          IconButton(
            tooltip: 'Refresh Devices',
            icon: const Icon(Icons.refresh),
            onPressed: () {
              _loadDevices();
              if (!_wsConnected) _connectWebSocket();
            },
          ),
        ],
      ),
      body: SingleChildScrollView(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            _buildSensorCards(),
            const SizedBox(height: 16),
            LayoutBuilder(
              builder: (context, constraints) {
                if (constraints.maxWidth > 900) {
                  return Row(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Expanded(
                        child: TelemetryLineChart(
                          title: 'Real-Time Temperature (°C)',
                          unit: '°C',
                          series: tempSeries,
                          thresholdValue: 45.0,
                        ),
                      ),
                      const SizedBox(width: 16),
                      Expanded(
                        child: TelemetryLineChart(
                          title: 'Real-Time Power Consumption (W)',
                          unit: 'W',
                          series: powerSeries,
                          thresholdValue: 2200.0,
                        ),
                      ),
                    ],
                  );
                }
                return Column(
                  children: [
                    TelemetryLineChart(
                      title: 'Real-Time Temperature (°C)',
                      unit: '°C',
                      series: tempSeries,
                      thresholdValue: 45.0,
                    ),
                    const SizedBox(height: 12),
                    TelemetryLineChart(
                      title: 'Real-Time Power Consumption (W)',
                      unit: 'W',
                      series: powerSeries,
                      thresholdValue: 2200.0,
                    ),
                  ],
                );
              },
            ),
            const SizedBox(height: 16),
            LayoutBuilder(
              builder: (context, constraints) {
                if (constraints.maxWidth > 900) {
                  return Row(
                    crossAxisAlignment: CrossAxisAlignment.start,
                    children: [
                      Expanded(flex: 2, child: _buildActuatorsCard(actuators)),
                      const SizedBox(width: 16),
                      Expanded(flex: 3, child: _buildAnomalyCard()),
                    ],
                  );
                }
                return Column(
                  children: [
                    _buildActuatorsCard(actuators),
                    const SizedBox(height: 12),
                    _buildAnomalyCard(),
                  ],
                );
              },
            ),
          ],
        ),
      ),
    );
  }

  Widget _buildSensorCards() {
    return Wrap(
      spacing: 12,
      runSpacing: 12,
      children: _sensorColors.entries.map((entry) {
        final id = entry.key;
        final color = entry.value;
        final point = _latestBySensor[id];
        return SizedBox(
          width: 280,
          child: Card(
            color: const Color(0xFF161B22),
            shape: RoundedRectangleBorder(
              borderRadius: BorderRadius.circular(12),
              side: BorderSide(color: color.withOpacity(0.4)),
            ),
            child: Padding(
              padding: const EdgeInsets.all(14),
              child: Column(
                crossAxisAlignment: CrossAxisAlignment.start,
                children: [
                  Text(
                    id,
                    style: TextStyle(
                      color: color,
                      fontWeight: FontWeight.bold,
                      fontSize: 13,
                    ),
                  ),
                  const SizedBox(height: 10),
                  Row(
                    mainAxisAlignment: MainAxisAlignment.spaceBetween,
                    children: [
                      _metricTile(
                        'Temp',
                        point != null
                            ? '${point.temperatureC.avg.toStringAsFixed(1)}°C'
                            : '--',
                      ),
                      _metricTile(
                        'Humidity',
                        point != null
                            ? '${point.humidityPct.avg.toStringAsFixed(0)}%'
                            : '--',
                      ),
                      _metricTile(
                        'Power',
                        point != null
                            ? '${point.powerWatts.avg.toStringAsFixed(0)}W'
                            : '--',
                      ),
                      _metricTile(
                        'Volt',
                        point != null
                            ? '${point.voltage.avg.toStringAsFixed(0)}V'
                            : '--',
                      ),
                    ],
                  ),
                ],
              ),
            ),
          ),
        );
      }).toList(),
    );
  }

  Widget _metricTile(String label, String value) {
    return Column(
      crossAxisAlignment: CrossAxisAlignment.start,
      children: [
        Text(label, style: const TextStyle(fontSize: 11, color: Colors.white54)),
        const SizedBox(height: 2),
        Text(
          value,
          style: const TextStyle(
            fontSize: 15,
            fontWeight: FontWeight.w600,
            color: Colors.white,
          ),
        ),
      ],
    );
  }

  Widget _buildActuatorsCard(List<DeviceModel> actuators) {
    return Card(
      color: const Color(0xFF161B22),
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(12),
        side: const BorderSide(color: Color(0xFF30363D)),
      ),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            const Text(
              'Smart Actuator Controls',
              style: TextStyle(fontSize: 15, fontWeight: FontWeight.w600),
            ),
            const SizedBox(height: 8),
            if (actuators.isEmpty)
              const Padding(
                padding: EdgeInsets.symmetric(vertical: 16),
                child: Text(
                  'Waiting for Go Ingestion API (:8080)...',
                  style: TextStyle(color: Colors.white54),
                ),
              )
            else
              ...actuators.map((dev) => SwitchListTile(
                    contentPadding: EdgeInsets.zero,
                    title: Text(dev.name,
                        style: const TextStyle(fontSize: 14, color: Colors.white)),
                    subtitle: Text('${dev.id} • ${dev.room}',
                        style: const TextStyle(fontSize: 12, color: Colors.white54)),
                    value: dev.isOn,
                    activeColor: const Color(0xFF3FB950),
                    onChanged: (val) => _toggleActuator(dev, val),
                  )),
          ],
        ),
      ),
    );
  }

  Widget _buildAnomalyCard() {
    return Card(
      color: const Color(0xFF161B22),
      shape: RoundedRectangleBorder(
        borderRadius: BorderRadius.circular(12),
        side: const BorderSide(color: Color(0xFF30363D)),
      ),
      child: Padding(
        padding: const EdgeInsets.all(16),
        child: Column(
          crossAxisAlignment: CrossAxisAlignment.start,
          children: [
            Row(
              mainAxisAlignment: MainAxisAlignment.spaceBetween,
              children: [
                const Text(
                  'Anomaly Alerts (Rust Stream Processor)',
                  style: TextStyle(fontSize: 15, fontWeight: FontWeight.w600),
                ),
                Text(
                  '${_alerts.length} alert(s)',
                  style: const TextStyle(fontSize: 12, color: Colors.white54),
                ),
              ],
            ),
            const SizedBox(height: 10),
            if (_alerts.isEmpty)
              const Padding(
                padding: EdgeInsets.symmetric(vertical: 16),
                child: Text(
                  'No anomalies detected yet (thresholds: >45°C or >2200W).',
                  style: TextStyle(color: Colors.white54),
                ),
              )
            else
              SizedBox(
                height: 220,
                child: ListView.separated(
                  itemCount: _alerts.length,
                  separatorBuilder: (_, __) =>
                      const Divider(color: Color(0xFF21262D), height: 12),
                  itemBuilder: (context, idx) {
                    final a = _alerts[idx];
                    final isOverheat = a.alertType == 'OVERHEAT';
                    return Row(
                      children: [
                        Icon(
                          isOverheat ? Icons.local_fire_department : Icons.bolt,
                          color: isOverheat ? Colors.redAccent : Colors.amber,
                          size: 20,
                        ),
                        const SizedBox(width: 10),
                        Expanded(
                          child: Column(
                            crossAxisAlignment: CrossAxisAlignment.start,
                            children: [
                              Text(
                                '${a.alertType} • ${a.deviceId}',
                                style: const TextStyle(
                                  fontWeight: FontWeight.w600,
                                  fontSize: 13,
                                ),
                              ),
                              Text(
                                a.message,
                                style: const TextStyle(
                                  fontSize: 12,
                                  color: Colors.white70,
                                ),
                              ),
                            ],
                          ),
                        ),
                      ],
                    );
                  },
                ),
              ),
          ],
        ),
      ),
    );
  }
}
