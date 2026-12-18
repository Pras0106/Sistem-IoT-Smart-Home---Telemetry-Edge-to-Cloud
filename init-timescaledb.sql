-- Smart Home IoT & Telemetry Edge-to-Cloud Schema
-- PostgreSQL 16 + TimescaleDB

CREATE EXTENSION IF NOT EXISTS timescaledb;

-- 1. Devices table (sensors & actuators)
CREATE TABLE IF NOT EXISTS devices (
    id          TEXT PRIMARY KEY,
    name        TEXT NOT NULL,
    room        TEXT NOT NULL,
    device_type TEXT NOT NULL CHECK (device_type IN ('SENSOR', 'ACTUATOR')),
    status      TEXT NOT NULL DEFAULT 'ON' CHECK (status IN ('ON', 'OFF')),
    updated_at  TIMESTAMPTZ NOT NULL DEFAULT NOW()
);

-- 2. Telemetry readings table (TimescaleDB Hypertable)
CREATE TABLE IF NOT EXISTS telemetry_readings (
    time          TIMESTAMPTZ NOT NULL,
    device_id     TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE,
    temperature_c DOUBLE PRECISION NOT NULL,
    humidity_pct  DOUBLE PRECISION NOT NULL,
    power_watts   DOUBLE PRECISION NOT NULL,
    voltage       DOUBLE PRECISION NOT NULL
);

SELECT create_hypertable('telemetry_readings', 'time', if_not_exists => TRUE);

CREATE INDEX IF NOT EXISTS idx_telemetry_device_time
    ON telemetry_readings (device_id, time DESC);

-- 3. Anomaly alerts table
CREATE TABLE IF NOT EXISTS anomaly_alerts (
    id             BIGSERIAL PRIMARY KEY,
    time           TIMESTAMPTZ NOT NULL DEFAULT NOW(),
    device_id      TEXT NOT NULL REFERENCES devices(id) ON DELETE CASCADE,
    alert_type     TEXT NOT NULL CHECK (alert_type IN ('OVERHEAT', 'POWER_SURGE')),
    measured_value DOUBLE PRECISION NOT NULL,
    message        TEXT NOT NULL
);

CREATE INDEX IF NOT EXISTS idx_anomaly_time
    ON anomaly_alerts (time DESC);

CREATE INDEX IF NOT EXISTS idx_anomaly_device_time
    ON anomaly_alerts (device_id, time DESC);

-- Seed initial devices (3 sensors + 3 actuators)
INSERT INTO devices (id, name, room, device_type, status) VALUES
    ('SENSOR-LIVING-ROOM', 'Living Room Env & Power Sensor', 'Living Room', 'SENSOR', 'ON'),
    ('SENSOR-KITCHEN',     'Kitchen Env & Power Sensor',     'Kitchen',     'SENSOR', 'ON'),
    ('SENSOR-MAIN-PANEL',  'Main Electrical Panel Sensor',   'Utility',     'SENSOR', 'ON'),
    ('AC-LIVING-ROOM',     'Living Room Smart AC',           'Living Room', 'ACTUATOR', 'ON'),
    ('LIGHT-KITCHEN',      'Kitchen Smart Lighting',         'Kitchen',     'ACTUATOR', 'ON'),
    ('PLUG-MAIN-PANEL',    'Main Panel Heavy Load Relay',    'Utility',     'ACTUATOR', 'OFF')
ON CONFLICT (id) DO NOTHING;

-- Seed initial telemetry readings so dashboard has immediate baseline data
INSERT INTO telemetry_readings (time, device_id, temperature_c, humidity_pct, power_watts, voltage) VALUES
    (NOW() - INTERVAL '30 seconds', 'SENSOR-LIVING-ROOM', 24.8, 55.2, 210.5, 220.4),
    (NOW() - INTERVAL '20 seconds', 'SENSOR-LIVING-ROOM', 25.0, 54.9, 215.0, 220.1),
    (NOW() - INTERVAL '10 seconds', 'SENSOR-LIVING-ROOM', 25.1, 55.0, 212.3, 220.3),
    (NOW() - INTERVAL '30 seconds', 'SENSOR-KITCHEN',     28.4, 62.1, 640.0, 219.8),
    (NOW() - INTERVAL '20 seconds', 'SENSOR-KITCHEN',     28.7, 61.8, 655.2, 219.9),
    (NOW() - INTERVAL '10 seconds', 'SENSOR-KITCHEN',     28.9, 61.5, 650.4, 220.0),
    (NOW() - INTERVAL '30 seconds', 'SENSOR-MAIN-PANEL',  31.2, 45.0, 1180.0, 221.2),
    (NOW() - INTERVAL '20 seconds', 'SENSOR-MAIN-PANEL',  31.4, 44.8, 1210.5, 221.0),
    (NOW() - INTERVAL '10 seconds', 'SENSOR-MAIN-PANEL',  31.5, 44.9, 1195.8, 221.1);
