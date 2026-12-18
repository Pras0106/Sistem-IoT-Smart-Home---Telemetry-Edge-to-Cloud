use chrono::{DateTime, Utc};
use serde::{Deserialize, Serialize};

#[derive(Debug, Clone, Deserialize, Serialize)]
pub struct MetricStats {
    pub avg: f64,
    pub min: f64,
    pub max: f64,
}

#[derive(Debug, Clone, Deserialize, Serialize)]
pub struct TelemetryPayload {
    pub device_id: String,
    pub window_start_ms: i64,
    pub window_end_ms: i64,
    pub sample_count: i32,
    #[serde(default)]
    pub anomaly_detected: bool,
    pub temperature_c: MetricStats,
    pub humidity_pct: MetricStats,
    pub power_watts: MetricStats,
    pub voltage: MetricStats,
}

#[derive(Debug, Clone, Serialize)]
pub struct AnomalyAlert {
    pub time: DateTime<Utc>,
    pub device_id: String,
    pub alert_type: String,
    pub measured_value: f64,
    pub message: String,
}

#[derive(Debug, Clone)]
pub struct TelemetryReadingRow {
    pub time: DateTime<Utc>,
    pub device_id: String,
    pub temperature_c: f64,
    pub humidity_pct: f64,
    pub power_watts: f64,
    pub voltage: f64,
}

#[derive(Debug, Serialize)]
pub struct IngestResponse {
    pub status: String,
    pub alerts: Vec<AnomalyAlert>,
}
