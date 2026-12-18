package api

import (
	"bufio"
	"bytes"
	"encoding/binary"
	"encoding/json"
	"io"
	"net"
	"net/http"
	"net/http/httptest"
	"strings"
	"testing"
	"time"

	"github.com/smarthome-iot/ingestion-go/internal/models"
	"github.com/smarthome-iot/ingestion-go/internal/ws"
)

type mockMQTT struct {
	lastTopic   string
	lastPayload []byte
}

func (m *mockMQTT) Publish(topic string, payload []byte) error {
	m.lastTopic = topic
	m.lastPayload = payload
	return nil
}

func TestListDevicesAndCORS(t *testing.T) {
	srv := NewServer(ws.NewHub(), "", nil)
	ts := httptest.NewServer(srv.Handler())
	defer ts.Close()

	// Test OPTIONS preflight
	req, _ := http.NewRequest(http.MethodOptions, ts.URL+"/api/v1/devices", nil)
	resp, err := http.DefaultClient.Do(req)
	if err != nil {
		t.Fatalf("OPTIONS failed: %v", err)
	}
	resp.Body.Close()
	if resp.StatusCode != http.StatusNoContent {
		t.Fatalf("expected 204, got %d", resp.StatusCode)
	}
	if resp.Header.Get("Access-Control-Allow-Origin") != "*" {
		t.Fatalf("expected CORS header *, got %q", resp.Header.Get("Access-Control-Allow-Origin"))
	}

	// Test GET /api/v1/devices
	resp, err = http.Get(ts.URL + "/api/v1/devices")
	if err != nil {
		t.Fatalf("GET /devices failed: %v", err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200, got %d", resp.StatusCode)
	}

	var body struct {
		Devices []models.Device `json:"devices"`
	}
	if err := json.NewDecoder(resp.Body).Decode(&body); err != nil {
		t.Fatalf("decode failed: %v", err)
	}
	if len(body.Devices) != 6 {
		t.Fatalf("expected 6 seeded devices, got %d", len(body.Devices))
	}
}

func TestDeviceCommand(t *testing.T) {
	mq := &mockMQTT{}
	srv := NewServer(ws.NewHub(), "", mq)
	ts := httptest.NewServer(srv.Handler())
	defer ts.Close()

	// Valid toggle OFF
	resp, err := http.Post(ts.URL+"/api/v1/devices/AC-LIVING-ROOM/command",
		"application/json", strings.NewReader(`{"status":"OFF"}`))
	if err != nil {
		t.Fatalf("POST command failed: %v", err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusOK {
		t.Fatalf("expected 200, got %d", resp.StatusCode)
	}

	var updated models.Device
	if err := json.NewDecoder(resp.Body).Decode(&updated); err != nil {
		t.Fatalf("decode failed: %v", err)
	}
	if updated.Status != "OFF" {
		t.Fatalf("expected status OFF, got %s", updated.Status)
	}
	if mq.lastTopic != "smarthome/commands/AC-LIVING-ROOM" {
		t.Fatalf("expected MQTT topic smarthome/commands/AC-LIVING-ROOM, got %s", mq.lastTopic)
	}

	// Invalid status -> 400
	respBad, err := http.Post(ts.URL+"/api/v1/devices/AC-LIVING-ROOM/command",
		"application/json", strings.NewReader(`{"status":"INVALID"}`))
	if err != nil {
		t.Fatalf("POST invalid command failed: %v", err)
	}
	respBad.Body.Close()
	if respBad.StatusCode != http.StatusBadRequest {
		t.Fatalf("expected 400, got %d", respBad.StatusCode)
	}

	// Unknown device -> 404
	resp404, err := http.Post(ts.URL+"/api/v1/devices/NON-EXISTENT/command",
		"application/json", strings.NewReader(`{"status":"ON"}`))
	if err != nil {
		t.Fatalf("POST unknown device failed: %v", err)
	}
	resp404.Body.Close()
	if resp404.StatusCode != http.StatusNotFound {
		t.Fatalf("expected 404, got %d", resp404.StatusCode)
	}
}

func TestTelemetryIngestForwardAndWebSocketBroadcast(t *testing.T) {
	rustCalled := false
	rustMock := httptest.NewServer(http.HandlerFunc(func(w http.ResponseWriter, r *http.Request) {
		rustCalled = true
		w.Header().Set("Content-Type", "application/json")
		_, _ = w.Write([]byte(`{"alerts":[{"device_id":"SENSOR-KITCHEN","alert_type":"OVERHEAT","measured_value":48.5,"message":"Overheat detected"}]}`))
	}))
	defer rustMock.Close()

	hub := ws.NewHub()
	srv := NewServer(hub, rustMock.URL, nil)
	ts := httptest.NewServer(srv.Handler())
	defer ts.Close()

	// Connect raw TCP WebSocket client
	addr := strings.TrimPrefix(ts.URL, "http://")
	conn, err := net.DialTimeout("tcp", addr, 2*time.Second)
	if err != nil {
		t.Fatalf("dial ws failed: %v", err)
	}
	defer conn.Close()

	req := "GET /ws/telemetry HTTP/1.1\r\n" +
		"Host: " + addr + "\r\n" +
		"Upgrade: websocket\r\n" +
		"Connection: Upgrade\r\n" +
		"Sec-WebSocket-Key: dGhlIHNhbXBsZSBub25jZQ==\r\n" +
		"Sec-WebSocket-Version: 13\r\n\r\n"
	if _, err := conn.Write([]byte(req)); err != nil {
		t.Fatalf("write ws handshake failed: %v", err)
	}

	br := bufio.NewReader(conn)
	for {
		line, err := br.ReadString('\n')
		if err != nil {
			t.Fatalf("read ws handshake failed: %v", err)
		}
		if line == "\r\n" {
			break
		}
	}

	// Give hub a moment to register client
	time.Sleep(50 * time.Millisecond)

	payload := `{
		"device_id": "SENSOR-KITCHEN",
		"window_start_ms": 1700000000000,
		"window_end_ms": 1700000005000,
		"sample_count": 5,
		"anomaly_detected": true,
		"temperature_c": {"avg": 48.5, "min": 47.0, "max": 49.5},
		"humidity_pct": {"avg": 60.0, "min": 59.0, "max": 61.0},
		"power_watts": {"avg": 800.0, "min": 750.0, "max": 850.0},
		"voltage": {"avg": 220.0, "min": 219.0, "max": 221.0}
	}`
	resp, err := http.Post(ts.URL+"/api/v1/telemetry", "application/json", bytes.NewBufferString(payload))
	if err != nil {
		t.Fatalf("POST telemetry failed: %v", err)
	}
	defer resp.Body.Close()
	if resp.StatusCode != http.StatusAccepted {
		t.Fatalf("expected 202, got %d", resp.StatusCode)
	}
	if !rustCalled {
		t.Fatalf("expected Rust mock endpoint to be called")
	}

	// Read 2 WebSocket text frames (telemetry + anomaly_alert)
	_ = conn.SetReadDeadline(time.Now().Add(2 * time.Second))
	msg1 := readTestWSFrame(t, br)
	msg2 := readTestWSFrame(t, br)
	if !strings.Contains(msg1, `"type":"telemetry"`) {
		t.Fatalf("expected telemetry frame, got %s", msg1)
	}
	if !strings.Contains(msg2, `"type":"anomaly_alert"`) {
		t.Fatalf("expected anomaly_alert frame, got %s", msg2)
	}
}

func readTestWSFrame(t *testing.T, br *bufio.Reader) string {
	t.Helper()
	var hdr [2]byte
	if _, err := io.ReadFull(br, hdr[:]); err != nil {
		t.Fatalf("read ws frame header failed: %v", err)
	}
	length := uint64(hdr[1] & 0x7F)
	if length == 126 {
		var ext [2]byte
		if _, err := io.ReadFull(br, ext[:]); err != nil {
			t.Fatalf("read ws ext16 failed: %v", err)
		}
		length = uint64(binary.BigEndian.Uint16(ext[:]))
	}
	data := make([]byte, length)
	if _, err := io.ReadFull(br, data); err != nil {
		t.Fatalf("read ws payload failed: %v", err)
	}
	return string(data)
}
