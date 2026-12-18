package models

import "time"

type MetricStats struct {
	Avg float64 `json:"avg"`
	Min float64 `json:"min"`
	Max float64 `json:"max"`
}

type TelemetryPayload struct {
	DeviceID        string      `json:"device_id"`
	WindowStartMs   int64       `json:"window_start_ms"`
	WindowEndMs     int64       `json:"window_end_ms"`
	SampleCount     int         `json:"sample_count"`
	AnomalyDetected bool        `json:"anomaly_detected"`
	TemperatureC    MetricStats `json:"temperature_c"`
	HumidityPct     MetricStats `json:"humidity_pct"`
	PowerWatts      MetricStats `json:"power_watts"`
	Voltage         MetricStats `json:"voltage"`
}

type Device struct {
	ID         string    `json:"id"`
	Name       string    `json:"name"`
	Room       string    `json:"room"`
	DeviceType string    `json:"device_type"` // SENSOR | ACTUATOR
	Status     string    `json:"status"`      // ON | OFF
	UpdatedAt  time.Time `json:"updated_at"`
}

type DeviceCommandRequest struct {
	Status  string `json:"status"`
	Command string `json:"command,omitempty"`
}

type WSEnvelope struct {
	Type string `json:"type"`
	Data any    `json:"data"`
}

type AnomalyAlert struct {
	Time          time.Time `json:"time"`
	DeviceID      string    `json:"device_id"`
	AlertType     string    `json:"alert_type"`
	MeasuredValue float64   `json:"measured_value"`
	Message       string    `json:"message"`
}
