use std::time::Duration;

use sqlx::{PgPool, Postgres, QueryBuilder};
use tokio::sync::mpsc;
use tracing::{error, info, warn};

use crate::models::{AnomalyAlert, TelemetryReadingRow};

const MAX_BATCH_SIZE: usize = 25;
const FLUSH_INTERVAL: Duration = Duration::from_secs(2);

pub enum BatchItem {
    Reading(TelemetryReadingRow),
    Alert(AnomalyAlert),
    FlushAndExit,
}

#[derive(Clone)]
pub struct BatchWriter {
    tx: mpsc::Sender<BatchItem>,
}

impl BatchWriter {
    pub fn spawn(pool: PgPool) -> (Self, tokio::task::JoinHandle<()>) {
        let (tx, rx) = mpsc::channel(1024);
        let handle = tokio::spawn(run_batch_loop(pool, rx));
        (Self { tx }, handle)
    }

    pub async fn enqueue(&self, reading: TelemetryReadingRow, alerts: Vec<AnomalyAlert>) {
        if let Err(err) = self.tx.send(BatchItem::Reading(reading)).await {
            error!("Failed to enqueue telemetry reading: {err}");
        }
        for alert in alerts {
            if let Err(err) = self.tx.send(BatchItem::Alert(alert)).await {
                error!("Failed to enqueue anomaly alert: {err}");
            }
        }
    }

    pub async fn shutdown(&self) {
        let _ = self.tx.send(BatchItem::FlushAndExit).await;
    }
}

async fn run_batch_loop(pool: PgPool, mut rx: mpsc::Receiver<BatchItem>) {
    let mut readings: Vec<TelemetryReadingRow> = Vec::with_capacity(MAX_BATCH_SIZE);
    let mut alerts: Vec<AnomalyAlert> = Vec::with_capacity(MAX_BATCH_SIZE);
    let mut ticker = tokio::time::interval(FLUSH_INTERVAL);

    loop {
        tokio::select! {
            _ = ticker.tick() => {
                if !readings.is_empty() || !alerts.is_empty() {
                    flush_batches(&pool, &mut readings, &mut alerts).await;
                }
            }
            maybe_item = rx.recv() => {
                match maybe_item {
                    Some(BatchItem::Reading(row)) => {
                        readings.push(row);
                        if readings.len() >= MAX_BATCH_SIZE {
                            flush_batches(&pool, &mut readings, &mut alerts).await;
                        }
                    }
                    Some(BatchItem::Alert(alert)) => {
                        alerts.push(alert);
                        if alerts.len() >= MAX_BATCH_SIZE {
                            flush_batches(&pool, &mut readings, &mut alerts).await;
                        }
                    }
                    Some(BatchItem::FlushAndExit) | None => {
                        if !readings.is_empty() || !alerts.is_empty() {
                            flush_batches(&pool, &mut readings, &mut alerts).await;
                        }
                        info!("Batch writer flushed and exited.");
                        break;
                    }
                }
            }
        }
    }
}

async fn flush_batches(
    pool: &PgPool,
    readings: &mut Vec<TelemetryReadingRow>,
    alerts: &mut Vec<AnomalyAlert>,
) {
    if !readings.is_empty() {
        let count = readings.len();
        let mut qb: QueryBuilder<Postgres> = QueryBuilder::new(
            "INSERT INTO telemetry_readings (time, device_id, temperature_c, humidity_pct, power_watts, voltage) ",
        );
        qb.push_values(readings.iter(), |mut b, row| {
            b.push_bind(row.time)
                .push_bind(&row.device_id)
                .push_bind(row.temperature_c)
                .push_bind(row.humidity_pct)
                .push_bind(row.power_watts)
                .push_bind(row.voltage);
        });

        match qb.build().execute(pool).await {
            Ok(_) => {
                info!("Batch inserted {count} telemetry reading(s) into TimescaleDB");
                readings.clear();
            }
            Err(err) => {
                warn!("TimescaleDB batch insert failed (will retry next tick): {err}");
                if readings.len() > 500 {
                    readings.drain(0..readings.len() - 500);
                }
            }
        }
    }

    if !alerts.is_empty() {
        let count = alerts.len();
        let mut qb: QueryBuilder<Postgres> = QueryBuilder::new(
            "INSERT INTO anomaly_alerts (time, device_id, alert_type, measured_value, message) ",
        );
        qb.push_values(alerts.iter(), |mut b, alert| {
            b.push_bind(alert.time)
                .push_bind(&alert.device_id)
                .push_bind(&alert.alert_type)
                .push_bind(alert.measured_value)
                .push_bind(&alert.message);
        });

        match qb.build().execute(pool).await {
            Ok(_) => {
                info!("Batch inserted {count} anomaly alert(s) into TimescaleDB");
                alerts.clear();
            }
            Err(err) => {
                warn!("TimescaleDB anomaly insert failed (will retry next tick): {err}");
                if alerts.len() > 500 {
                    alerts.drain(0..alerts.len() - 500);
                }
            }
        }
    }
}
