package main

import (
	"context"
	"log"
	"net/http"
	"os"
	"os/signal"
	"syscall"
	"time"

	"github.com/smarthome-iot/ingestion-go/internal/api"
	"github.com/smarthome-iot/ingestion-go/internal/mqtt"
	"github.com/smarthome-iot/ingestion-go/internal/ws"
)

func envOrDefault(key, fallback string) string {
	if v := os.Getenv(key); v != "" {
		return v
	}
	return fallback
}

func main() {
	port := envOrDefault("PORT", "8080")
	rustURL := envOrDefault("RUST_PROCESSOR_URL", "http://localhost:8081/internal/ingest")
	mqttBroker := envOrDefault("MQTT_BROKER", "localhost:1883")

	ctx, stop := signal.NotifyContext(context.Background(), syscall.SIGINT, syscall.SIGTERM)
	defer stop()

	hub := ws.NewHub()

	var srv *api.Server
	mqttClient := mqtt.NewClient(mqttBroker, "ingestion-go-service", func(topic string, payload []byte) {
		if srv != nil {
			if _, err := srv.IngestTelemetry(payload); err != nil {
				log.Printf("[MQTT] invalid telemetry on %s: %v", topic, err)
			}
		}
	})
	mqttClient.Start(ctx, "smarthome/telemetry/#")

	srv = api.NewServer(hub, rustURL, mqttClient)

	httpServer := &http.Server{
		Addr:              ":" + port,
		Handler:           srv.Handler(),
		ReadHeaderTimeout: 5 * time.Second,
	}

	go func() {
		log.Printf("[INGEST] Go Ingestion Service listening on :%s (Rust target: %s)", port, rustURL)
		if err := httpServer.ListenAndServe(); err != nil && err != http.ErrServerClosed {
			log.Fatalf("[INGEST] server error: %v", err)
		}
	}()

	<-ctx.Done()
	log.Println("[INGEST] Shutting down...")

	shutdownCtx, cancel := context.WithTimeout(context.Background(), 5*time.Second)
	defer cancel()
	_ = httpServer.Shutdown(shutdownCtx)
}
