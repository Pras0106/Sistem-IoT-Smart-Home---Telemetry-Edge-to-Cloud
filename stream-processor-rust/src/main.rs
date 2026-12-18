mod db;
mod models;
mod processor;

use std::net::SocketAddr;
use std::time::Duration;

use axum::{
    extract::State,
    http::StatusCode,
    response::IntoResponse,
    routing::{get, post},
    Json, Router,
};
use sqlx::postgres::PgPoolOptions;
use tracing::{info, warn};

use crate::db::BatchWriter;
use crate::models::{IngestResponse, TelemetryPayload};
use crate::processor::process_telemetry;

#[derive(Clone)]
struct AppState {
    batcher: BatchWriter,
}

#[tokio::main]
async fn main() {
    tracing_subscriber::fmt()
        .with_env_filter(
            tracing_subscriber::EnvFilter::try_from_default_env()
                .unwrap_or_else(|_| "stream_processor_rust=info".into()),
        )
        .init();

    let port: u16 = std::env::var("PORT")
        .ok()
        .and_then(|v| v.parse().ok())
        .unwrap_or(8081);

    let database_url = std::env::var("DATABASE_URL").unwrap_or_else(|_| {
        "postgres://smarthome:smarthome_secret@localhost:5432/smarthome_telemetry".to_string()
    });

    let pool = PgPoolOptions::new()
        .max_connections(10)
        .acquire_timeout(Duration::from_secs(5))
        .connect_lazy(&database_url)
        .expect("Failed to parse DATABASE_URL");

    let (batcher, batch_handle) = BatchWriter::spawn(pool);
    let state = AppState {
        batcher: batcher.clone(),
    };

    let app = Router::new()
        .route("/health", get(health_handler))
        .route("/internal/ingest", post(ingest_handler))
        .with_state(state);

    let addr = SocketAddr::from(([0, 0, 0, 0], port));
    info!("Rust Stream Processor listening on http://{addr}");

    let listener = tokio::net::TcpListener::bind(addr)
        .await
        .expect("Failed to bind TCP listener");

    axum::serve(listener, app)
        .with_graceful_shutdown(shutdown_signal())
        .await
        .expect("Server error");

    batcher.shutdown().await;
    let _ = batch_handle.await;
}

async fn health_handler() -> impl IntoResponse {
    (StatusCode::OK, Json(serde_json::json!({ "status": "ok" })))
}

async fn ingest_handler(
    State(state): State<AppState>,
    Json(payload): Json<TelemetryPayload>,
) -> impl IntoResponse {
    match process_telemetry(&payload) {
        Ok((reading, alerts)) => {
            if !alerts.is_empty() {
                warn!(
                    "Detected {} anomaly alert(s) for {}",
                    alerts.len(),
                    reading.device_id
                );
            }
            state.batcher.enqueue(reading, alerts.clone()).await;
            (
                StatusCode::ACCEPTED,
                Json(IngestResponse {
                    status: "accepted".to_string(),
                    alerts,
                }),
            )
                .into_response()
        }
        Err(err) => (
            StatusCode::BAD_REQUEST,
            Json(serde_json::json!({ "error": err.to_string() })),
        )
            .into_response(),
    }
}

async fn shutdown_signal() {
    let _ = tokio::signal::ctrl_c().await;
    info!("Shutdown signal received, flushing pending batches...");
}
