use chrono::{DateTime, TimeZone, Utc};

use crate::models::{AnomalyAlert, MetricStats, TelemetryPayload, TelemetryReadingRow};

pub const OVERHEAT_THRESHOLD_C: f64 = 45.0;
pub const POWER_SURGE_THRESHOLD_W: f64 = 2200.0;

#[derive(Debug, PartialEq, Eq)]
pub enum ValidationError {
    EmptyDeviceId,
    DeviceIdTooLong,
    InvalidSampleCount,
    NonFiniteMetric(&'static str),
    OutOfRange(&'static str),
}

impl std::fmt::Display for ValidationError {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        match self {
            Self::EmptyDeviceId => write!(f, "device_id must not be empty"),
            Self::DeviceIdTooLong => write!(f, "device_id exceeds 64 characters"),
            Self::InvalidSampleCount => write!(f, "sample_count must be > 0"),
            Self::NonFiniteMetric(field) => write!(f, "{field} contains NaN or Infinity"),
            Self::OutOfRange(field) => write!(f, "{field} is outside physical bounds"),
        }
    }
}

fn validate_stats(
    name: &'static str,
    stats: &MetricStats,
    min_bound: f64,
    max_bound: f64,
) -> Result<(), ValidationError> {
    if !stats.avg.is_finite() || !stats.min.is_finite() || !stats.max.is_finite() {
        return Err(ValidationError::NonFiniteMetric(name));
    }
    if stats.min < min_bound || stats.max > max_bound || stats.min > stats.max {
        return Err(ValidationError::OutOfRange(name));
    }
    Ok(())
}

pub fn validate_payload(payload: &TelemetryPayload) -> Result<(), ValidationError> {
    let trimmed = payload.device_id.trim();
    if trimmed.is_empty() {
        return Err(ValidationError::EmptyDeviceId);
    }
    if trimmed.len() > 64 {
        return Err(ValidationError::DeviceIdTooLong);
    }
    if payload.sample_count <= 0 {
        return Err(ValidationError::InvalidSampleCount);
    }

    validate_stats("temperature_c", &payload.temperature_c, -50.0, 150.0)?;
    validate_stats("humidity_pct", &payload.humidity_pct, 0.0, 100.0)?;
    validate_stats("power_watts", &payload.power_watts, 0.0, 50_000.0)?;
    validate_stats("voltage", &payload.voltage, 0.0, 500.0)?;

    Ok(())
}

pub fn resolve_timestamp(window_end_ms: i64) -> DateTime<Utc> {
    if window_end_ms > 0 {
        if let Some(dt) = Utc.timestamp_millis_opt(window_end_ms).single() {
            return dt;
        }
    }
    Utc::now()
}

pub fn process_telemetry(
    payload: &TelemetryPayload,
) -> Result<(TelemetryReadingRow, Vec<AnomalyAlert>), ValidationError> {
    validate_payload(payload)?;

    let ts = resolve_timestamp(payload.window_end_ms);
    let reading = TelemetryReadingRow {
        time: ts,
        device_id: payload.device_id.trim().to_string(),
        temperature_c: payload.temperature_c.avg,
        humidity_pct: payload.humidity_pct.avg,
        power_watts: payload.power_watts.avg,
        voltage: payload.voltage.avg,
    };

    let mut alerts = Vec::new();
    let peak_temp = payload.temperature_c.max.max(payload.temperature_c.avg);
    if peak_temp > OVERHEAT_THRESHOLD_C {
        alerts.push(AnomalyAlert {
            time: ts,
            device_id: reading.device_id.clone(),
            alert_type: "OVERHEAT".to_string(),
            measured_value: peak_temp,
            message: format!(
                "Overheat detected on {}: {:.2}°C exceeds {:.1}°C threshold",
                reading.device_id, peak_temp, OVERHEAT_THRESHOLD_C
            ),
        });
    }

    let peak_power = payload.power_watts.max.max(payload.power_watts.avg);
    if peak_power > POWER_SURGE_THRESHOLD_W {
        alerts.push(AnomalyAlert {
            time: ts,
            device_id: reading.device_id.clone(),
            alert_type: "POWER_SURGE".to_string(),
            measured_value: peak_power,
            message: format!(
                "Power surge detected on {}: {:.1}W exceeds {:.0}W threshold",
                reading.device_id, peak_power, POWER_SURGE_THRESHOLD_W
            ),
        });
    }

    Ok((reading, alerts))
}

#[cfg(test)]
mod tests {
    use super::*;

    fn sample_payload() -> TelemetryPayload {
        TelemetryPayload {
            device_id: "SENSOR-LIVING-ROOM".to_string(),
            window_start_ms: 1_700_000_000_000,
            window_end_ms: 1_700_000_005_000,
            sample_count: 5,
            anomaly_detected: false,
            temperature_c: MetricStats { avg: 25.0, min: 24.5, max: 25.5 },
            humidity_pct: MetricStats { avg: 55.0, min: 54.0, max: 56.0 },
            power_watts: MetricStats { avg: 240.0, min: 220.0, max: 260.0 },
            voltage: MetricStats { avg: 220.0, min: 219.0, max: 221.0 },
        }
    }

    #[test]
    fn normal_payload_produces_no_alerts() {
        let p = sample_payload();
        let (row, alerts) = process_telemetry(&p).expect("should be valid");
        assert_eq!(row.device_id, "SENSOR-LIVING-ROOM");
        assert!(alerts.is_empty());
    }

    #[test]
    fn detects_overheat_and_power_surge() {
        let mut p = sample_payload();
        p.temperature_c.max = 48.2;
        p.power_watts.max = 2450.0;
        let (_row, alerts) = process_telemetry(&p).expect("should be valid");
        assert_eq!(alerts.len(), 2);
        assert_eq!(alerts[0].alert_type, "OVERHEAT");
        assert_eq!(alerts[1].alert_type, "POWER_SURGE");
    }

    #[test]
    fn rejects_invalid_metrics() {
        let mut p = sample_payload();
        p.humidity_pct.max = 120.0;
        assert_eq!(
            process_telemetry(&p).unwrap_err(),
            ValidationError::OutOfRange("humidity_pct")
        );

        let mut p2 = sample_payload();
        p2.temperature_c.avg = f64::NAN;
        assert_eq!(
            process_telemetry(&p2).unwrap_err(),
            ValidationError::NonFiniteMetric("temperature_c")
        );
    }
}
