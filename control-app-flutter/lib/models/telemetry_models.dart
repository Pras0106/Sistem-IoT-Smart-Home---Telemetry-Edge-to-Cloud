class MetricStats {
  final double avg;
  final double min;
  final double max;

  const MetricStats({
    required this.avg,
    required this.min,
    required this.max,
  });

  factory MetricStats.fromJson(Map<String, dynamic> json) {
    return MetricStats(
      avg: (json['avg'] as num?)?.toDouble() ?? 0.0,
      min: (json['min'] as num?)?.toDouble() ?? 0.0,
      max: (json['max'] as num?)?.toDouble() ?? 0.0,
    );
  }
}

class TelemetryPoint {
  final String deviceId;
  final DateTime timestamp;
  final MetricStats temperatureC;
  final MetricStats humidityPct;
  final MetricStats powerWatts;
  final MetricStats voltage;
  final bool anomalyDetected;

  const TelemetryPoint({
    required this.deviceId,
    required this.timestamp,
    required this.temperatureC,
    required this.humidityPct,
    required this.powerWatts,
    required this.voltage,
    required this.anomalyDetected,
  });

  factory TelemetryPoint.fromJson(Map<String, dynamic> json) {
    final endMs = (json['window_end_ms'] as num?)?.toInt() ?? 0;
    final ts = endMs > 0
        ? DateTime.fromMillisecondsSinceEpoch(endMs)
        : DateTime.now();

    return TelemetryPoint(
      deviceId: json['device_id'] as String? ?? 'UNKNOWN',
      timestamp: ts,
      temperatureC: MetricStats.fromJson(
          (json['temperature_c'] as Map<String, dynamic>?) ?? {}),
      humidityPct: MetricStats.fromJson(
          (json['humidity_pct'] as Map<String, dynamic>?) ?? {}),
      powerWatts: MetricStats.fromJson(
          (json['power_watts'] as Map<String, dynamic>?) ?? {}),
      voltage:
          MetricStats.fromJson((json['voltage'] as Map<String, dynamic>?) ?? {}),
      anomalyDetected: json['anomaly_detected'] as bool? ?? false,
    );
  }
}

class DeviceModel {
  final String id;
  final String name;
  final String room;
  final String deviceType; // SENSOR | ACTUATOR
  final String status; // ON | OFF
  final DateTime updatedAt;

  const DeviceModel({
    required this.id,
    required this.name,
    required this.room,
    required this.deviceType,
    required this.status,
    required this.updatedAt,
  });

  bool get isOn => status.toUpperCase() == 'ON';
  bool get isActuator => deviceType.toUpperCase() == 'ACTUATOR';

  DeviceModel copyWith({String? status, DateTime? updatedAt}) {
    return DeviceModel(
      id: id,
      name: name,
      room: room,
      deviceType: deviceType,
      status: status ?? this.status,
      updatedAt: updatedAt ?? this.updatedAt,
    );
  }

  factory DeviceModel.fromJson(Map<String, dynamic> json) {
    return DeviceModel(
      id: json['id'] as String? ?? '',
      name: json['name'] as String? ?? '',
      room: json['room'] as String? ?? '',
      deviceType: json['device_type'] as String? ?? 'SENSOR',
      status: json['status'] as String? ?? 'OFF',
      updatedAt: DateTime.tryParse(json['updated_at'] as String? ?? '') ??
          DateTime.now(),
    );
  }
}

class AnomalyAlertModel {
  final DateTime time;
  final String deviceId;
  final String alertType;
  final double measuredValue;
  final String message;

  const AnomalyAlertModel({
    required this.time,
    required this.deviceId,
    required this.alertType,
    required this.measuredValue,
    required this.message,
  });

  factory AnomalyAlertModel.fromJson(Map<String, dynamic> json) {
    return AnomalyAlertModel(
      time: DateTime.tryParse(json['time'] as String? ?? '') ?? DateTime.now(),
      deviceId: json['device_id'] as String? ?? 'UNKNOWN',
      alertType: json['alert_type'] as String? ?? 'ANOMALY',
      measuredValue: (json['measured_value'] as num?)?.toDouble() ?? 0.0,
      message: json['message'] as String? ?? '',
    );
  }
}
