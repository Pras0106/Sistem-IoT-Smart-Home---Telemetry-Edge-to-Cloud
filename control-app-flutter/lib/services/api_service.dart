import 'dart:convert';
import 'package:http/http.dart' as http;
import 'package:web_socket_channel/web_socket_channel.dart';

import '../models/telemetry_models.dart';

class ApiService {
  final String host;
  final int port;

  ApiService({
    this.host = const String.fromEnvironment('API_HOST', defaultValue: 'localhost'),
    this.port = const int.fromEnvironment('API_PORT', defaultValue: 8080),
  });

  String get httpBaseUrl => 'http://$host:$port';
  String get wsUrl => 'ws://$host:$port/ws/telemetry';

  Future<List<DeviceModel>> fetchDevices() async {
    final resp = await http
        .get(Uri.parse('$httpBaseUrl/api/v1/devices'))
        .timeout(const Duration(seconds: 5));

    if (resp.statusCode != 200) {
      throw Exception('Failed to fetch devices: HTTP ${resp.statusCode}');
    }
    final decoded = jsonDecode(resp.body) as Map<String, dynamic>;
    final list = decoded['devices'] as List<dynamic>? ?? [];
    return list
        .map((e) => DeviceModel.fromJson(e as Map<String, dynamic>))
        .toList();
  }

  Future<DeviceModel> sendDeviceCommand(String deviceId, String status) async {
    final resp = await http
        .post(
          Uri.parse('$httpBaseUrl/api/v1/devices/$deviceId/command'),
          headers: {'Content-Type': 'application/json'},
          body: jsonEncode({'status': status}),
        )
        .timeout(const Duration(seconds: 5));

    if (resp.statusCode != 200) {
      throw Exception('Command failed: HTTP ${resp.statusCode}');
    }
    return DeviceModel.fromJson(jsonDecode(resp.body) as Map<String, dynamic>);
  }

  WebSocketChannel connectTelemetryStream() {
    return WebSocketChannel.connect(Uri.parse(wsUrl));
  }
}
