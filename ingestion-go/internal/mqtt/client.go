package mqtt

import (
	"bufio"
	"bytes"
	"context"
	"encoding/binary"
	"errors"
	"io"
	"log"
	"net"
	"sync"
	"time"
)

// Client is a lightweight MQTT v3.1.1 client using only the Go standard library.
type Client struct {
	brokerAddr string
	clientID   string
	onMessage  func(topic string, payload []byte)

	mu   sync.Mutex
	conn net.Conn
}

func NewClient(brokerAddr, clientID string, onMessage func(topic string, payload []byte)) *Client {
	return &Client{
		brokerAddr: brokerAddr,
		clientID:   clientID,
		onMessage:  onMessage,
	}
}

func (c *Client) Start(ctx context.Context, topicFilter string) {
	go func() {
		for {
			if ctx.Err() != nil {
				return
			}
			if err := c.connectAndLoop(ctx, topicFilter); err != nil && ctx.Err() == nil {
				log.Printf("[MQTT] broker (%s) unavailable: %v; retrying in 5s", c.brokerAddr, err)
			}
			select {
			case <-ctx.Done():
				return
			case <-time.After(5 * time.Second):
			}
		}
	}()
}

func (c *Client) Publish(topic string, payload []byte) error {
	c.mu.Lock()
	conn := c.conn
	c.mu.Unlock()
	if conn == nil {
		return errors.New("mqtt not connected")
	}

	var body bytes.Buffer
	writeMQTTString(&body, topic)
	body.Write(payload)
	pkt := encodePacket(0x30, body.Bytes())

	c.mu.Lock()
	defer c.mu.Unlock()
	if c.conn == nil {
		return errors.New("mqtt not connected")
	}
	_, err := c.conn.Write(pkt)
	return err
}

func (c *Client) connectAndLoop(ctx context.Context, topicFilter string) error {
	dialer := net.Dialer{Timeout: 3 * time.Second}
	conn, err := dialer.DialContext(ctx, "tcp", c.brokerAddr)
	if err != nil {
		return err
	}

	defer func() {
		c.mu.Lock()
		if c.conn == conn {
			c.conn = nil
		}
		c.mu.Unlock()
		_ = conn.Close()
	}()

	// Send CONNECT (MQTT 3.1.1)
	if _, err := conn.Write(buildConnectPacket(c.clientID)); err != nil {
		return err
	}

	br := bufio.NewReader(conn)
	pktType, payload, err := readMQTTPacket(br)
	if err != nil {
		return err
	}
	if pktType != 0x20 || len(payload) < 2 || payload[1] != 0x00 {
		return errors.New("mqtt connack rejected")
	}

	// Send SUBSCRIBE
	if _, err := conn.Write(buildSubscribePacket(1, topicFilter)); err != nil {
		return err
	}

	c.mu.Lock()
	c.conn = conn
	c.mu.Unlock()
	log.Printf("[MQTT] connected to %s and subscribed to %s", c.brokerAddr, topicFilter)

	// Keepalive ticker
	pingDone := make(chan struct{})
	go func() {
		ticker := time.NewTicker(20 * time.Second)
		defer ticker.Stop()
		for {
			select {
			case <-ctx.Done():
				_ = conn.Close()
				return
			case <-pingDone:
				return
			case <-ticker.C:
				c.mu.Lock()
				if c.conn != nil {
					_, _ = c.conn.Write([]byte{0xC0, 0x00}) // PINGREQ
				}
				c.mu.Unlock()
			}
		}
	}()
	defer close(pingDone)

	for {
		if ctx.Err() != nil {
			return ctx.Err()
		}
		pType, data, err := readMQTTPacket(br)
		if err != nil {
			return err
		}
		if (pType & 0xF0) == 0x30 { // PUBLISH
			qos := (pType >> 1) & 0x03
			topic, msg, err := parsePublishPayload(data, qos > 0)
			if err == nil && c.onMessage != nil {
				c.onMessage(topic, msg)
			}
		}
	}
}

func buildConnectPacket(clientID string) []byte {
	var body bytes.Buffer
	writeMQTTString(&body, "MQTT")
	body.WriteByte(0x04) // Protocol level 4 (3.1.1)
	body.WriteByte(0x02) // Clean session
	_ = binary.Write(&body, binary.BigEndian, uint16(60))
	writeMQTTString(&body, clientID)
	return encodePacket(0x10, body.Bytes())
}

func buildSubscribePacket(packetID uint16, topic string) []byte {
	var body bytes.Buffer
	_ = binary.Write(&body, binary.BigEndian, packetID)
	writeMQTTString(&body, topic)
	body.WriteByte(0x00) // QoS 0
	return encodePacket(0x82, body.Bytes())
}

func writeMQTTString(b *bytes.Buffer, s string) {
	_ = binary.Write(b, binary.BigEndian, uint16(len(s)))
	b.WriteString(s)
}

func encodePacket(headerByte byte, body []byte) []byte {
	var out bytes.Buffer
	out.WriteByte(headerByte)
	x := len(body)
	for {
		encodedByte := byte(x % 128)
		x /= 128
		if x > 0 {
			encodedByte |= 0x80
		}
		out.WriteByte(encodedByte)
		if x == 0 {
			break
		}
	}
	out.Write(body)
	return out.Bytes()
}

func readMQTTPacket(r *bufio.Reader) (byte, []byte, error) {
	hdr, err := r.ReadByte()
	if err != nil {
		return 0, nil, err
	}
	multiplier := 1
	remLen := 0
	for {
		b, err := r.ReadByte()
		if err != nil {
			return 0, nil, err
		}
		remLen += int(b&0x7F) * multiplier
		if (b & 0x80) == 0 {
			break
		}
		multiplier *= 128
		if multiplier > 128*128*128 {
			return 0, nil, errors.New("malformed mqtt remaining length")
		}
	}
	payload := make([]byte, remLen)
	if remLen > 0 {
		if _, err := io.ReadFull(r, payload); err != nil {
			return 0, nil, err
		}
	}
	return hdr, payload, nil
}

func parsePublishPayload(data []byte, hasPacketID bool) (string, []byte, error) {
	if len(data) < 2 {
		return "", nil, errors.New("short publish payload")
	}
	topicLen := int(binary.BigEndian.Uint16(data[:2]))
	offset := 2 + topicLen
	if len(data) < offset {
		return "", nil, errors.New("invalid topic length")
	}
	topic := string(data[2:offset])
	if hasPacketID {
		offset += 2
		if len(data) < offset {
			return "", nil, errors.New("missing packet id")
		}
	}
	return topic, data[offset:], nil
}
