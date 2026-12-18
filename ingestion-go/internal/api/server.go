package api

import (
	"bytes"
	"encoding/json"
	"io"
	"log"
	"net/http"
	"sort"
	"strings"
	"sync"
	"time"

	"github.com/smarthome-iot/ingestion-go/internal/models"
	"github.com/smarthome-iot/ingestion-go/internal/ws"
)

type CommandPublisher interface {
	Publish(topic string, payload []byte) error
}

type Server struct {
	hub              *ws.Hub
	rustProcessorURL string
	httpClient       *http.Client
	mqttPub          CommandPublisher

	mu      sync.RWMutex
	devices map[string]models.Device
}

func NewServer(hub *ws.Hub, rustProcessorURL string, mqttPub CommandPublisher) *Server {
	s := &Server{
		hub:              hub,
		rustProcessorURL: rustProcessorURL,
		httpClient: &http.Client{
			Timeout: 3 * time.Second,
		},
		mqttPub: mqttPub,
		devices: make(map[string]models.Device),
	}
	s.seedDevices()
	return s
}

func (s *Server) seedDevices() {
	now := time.Now().UTC()
	initial := []models.Device{
		{ID: "SENSOR-LIVING-ROOM", Name: "Living Room Env & Power Sensor", Room: "Living Room", DeviceType: "SENSOR", Status: "ON", UpdatedAt: now},
		{ID: "SENSOR-KITCHEN", Name: "Kitchen Env & Power Sensor", Room: "Kitchen", DeviceType: "SENSOR", Status: "ON", UpdatedAt: now},
		{ID: "SENSOR-MAIN-PANEL", Name: "Main Electrical Panel Sensor", Room: "Utility", DeviceType: "SENSOR", Status: "ON", UpdatedAt: now},
		{ID: "AC-LIVING-ROOM", Name: "Living Room Smart AC", Room: "Living Room", DeviceType: "ACTUATOR", Status: "ON", UpdatedAt: now},
		{ID: "LIGHT-KITCHEN", Name: "Kitchen Smart Lighting", Room: "Kitchen", DeviceType: "ACTUATOR", Status: "ON", UpdatedAt: now},
		{ID: "PLUG-MAIN-PANEL", Name: "Main Panel Heavy Load Relay", Room: "Utility", DeviceType: "ACTUATOR", Status: "OFF", UpdatedAt: now},
	}
	for _, d := range initial {
		s.devices[d.ID] = d
	}
}

func (s *Server) Handler() http.Handler {
	mux := http.NewServeMux()
	mux.HandleFunc("GET /health", s.handleHealth)
	mux.HandleFunc("POST /api/v1/telemetry", s.handleIngestTelemetry)
	mux.HandleFunc("GET /api/v1/devices", s.handleListDevices)
	mux.HandleFunc("POST /api/v1/devices/{id}/command", s.handleDeviceCommand)
	mux.HandleFunc("GET /ws/telemetry", s.hub.HandleWS)

	return corsMiddleware(mux)
}

func corsMiddleware(next http.Handler) http.Handler {
	return http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		w.Header().Set("Access-Control-Allow-Origin", "*")
		w.Header().Set("Access-Control-Allow-Methods", "GET, POST, OPTIONS")
		w.Header().Set("Access-Control-Allow-Headers", "Content-Type, Authorization")

		if r.Method == http.MethodOptions {
			w.WriteHeader(http.StatusNoContent)
			return
		}
		next.ServeHTTP(w, r)
	})
}

func (s *Server) handleHealth(w http.ResponseWriter, _ *http.Request) {
	writeJSON(w, http.StatusOK, map[string]any{
		"status":     "ok",
		"ws_clients": s.hub.ClientCount(),
	})
}

func (s *Server) handleIngestTelemetry(w http.ResponseWriter, r *http.Request) {
	body, err := io.ReadAll(io.LimitReader(r.Body, 1<<20))
	if err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "failed to read body"})
		return
	}

	forwarded, err := s.IngestTelemetry(body)
	if err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": err.Error()})
		return
	}

	writeJSON(w, http.StatusAccepted, map[string]any{
		"status":    "accepted",
		"forwarded": forwarded,
	})
}

// IngestTelemetry validates a telemetry JSON payload, broadcasts it over WebSocket,
// and forwards it to the Rust Stream Processor.
func (s *Server) IngestTelemetry(raw []byte) (bool, error) {
	var payload models.TelemetryPayload
	if err := json.Unmarshal(raw, &payload); err != nil {
		return false, err
	}
	if strings.TrimSpace(payload.DeviceID) == "" {
		return false, io.ErrUnexpectedEOF
	}

	// Update device timestamp if known
	s.mu.Lock()
	if dev, ok := s.devices[payload.DeviceID]; ok {
		dev.UpdatedAt = time.Now().UTC()
		s.devices[payload.DeviceID] = dev
	}
	s.mu.Unlock()

	// Broadcast live telemetry to connected dashboard clients
	s.hub.BroadcastJSON(models.WSEnvelope{
		Type: "telemetry",
		Data: payload,
	})

	// Forward to Rust Stream Processor (:8081)
	if s.rustProcessorURL == "" {
		return false, nil
	}

	req, err := http.NewRequest(http.MethodPost, s.rustProcessorURL, bytes.NewReader(raw))
	if err != nil {
		return false, nil
	}
	req.Header.Set("Content-Type", "application/json")

	resp, err := s.httpClient.Do(req)
	if err != nil {
		log.Printf("[INGEST] Rust processor unreachable (%s): %v", s.rustProcessorURL, err)
		return false, nil
	}
	defer resp.Body.Close()

	if resp.StatusCode >= 200 && resp.StatusCode < 300 {
		respBytes, _ := io.ReadAll(io.LimitReader(resp.Body, 1<<16))
		var rustResp struct {
			Alerts []models.AnomalyAlert `json:"alerts"`
		}
		if len(respBytes) > 0 && json.Unmarshal(respBytes, &rustResp) == nil {
			for _, alert := range rustResp.Alerts {
				s.hub.BroadcastJSON(models.WSEnvelope{
					Type: "anomaly_alert",
					Data: alert,
				})
			}
		}
		return true, nil
	}

	log.Printf("[INGEST] Rust processor returned HTTP %d", resp.StatusCode)
	return false, nil
}

func (s *Server) handleListDevices(w http.ResponseWriter, _ *http.Request) {
	s.mu.RLock()
	list := make([]models.Device, 0, len(s.devices))
	for _, d := range s.devices {
		list = append(list, d)
	}
	s.mu.RUnlock()

	sort.Slice(list, func(i, j int) bool {
		return list[i].ID < list[j].ID
	})

	writeJSON(w, http.StatusOK, map[string]any{
		"devices": list,
	})
}

func (s *Server) handleDeviceCommand(w http.ResponseWriter, r *http.Request) {
	deviceID := r.PathValue("id")
	if deviceID == "" {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "missing device id"})
		return
	}

	var req models.DeviceCommandRequest
	if err := json.NewDecoder(io.LimitReader(r.Body, 4096)).Decode(&req); err != nil {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "invalid JSON body"})
		return
	}

	status := strings.ToUpper(strings.TrimSpace(req.Status))
	if status == "" {
		status = strings.ToUpper(strings.TrimSpace(req.Command))
	}
	if status != "ON" && status != "OFF" {
		writeJSON(w, http.StatusBadRequest, map[string]string{"error": "status must be ON or OFF"})
		return
	}

	s.mu.Lock()
	dev, ok := s.devices[deviceID]
	if !ok {
		s.mu.Unlock()
		writeJSON(w, http.StatusNotFound, map[string]string{"error": "device not found"})
		return
	}
	dev.Status = status
	dev.UpdatedAt = time.Now().UTC()
	s.devices[deviceID] = dev
	s.mu.Unlock()

	// Publish command to MQTT if connected (best-effort)
	if s.mqttPub != nil {
		cmdPayload, _ := json.Marshal(map[string]string{
			"device_id": deviceID,
			"status":    status,
		})
		_ = s.mqttPub.Publish("smarthome/commands/"+deviceID, cmdPayload)
	}

	// Broadcast device status change to WebSocket clients
	s.hub.BroadcastJSON(models.WSEnvelope{
		Type: "device_status",
		Data: dev,
	})

	writeJSON(w, http.StatusOK, dev)
}

func writeJSON(w http.ResponseWriter, status int, v any) {
	w.Header().Set("Content-Type", "application/json")
	w.WriteHeader(status)
	_ = json.NewEncoder(w).Encode(v)
}
