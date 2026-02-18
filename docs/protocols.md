# Protocols Cookbook

Practical configuration recipes for the protocols supported by `gateway-hal`.

---

## Modbus RTU (RS-485)

```bash
# Identify the serial device for your USB-to-RS485 adapter
dmesg | grep tty   # usually /dev/ttyUSB0 or /dev/ttymxc3

# Set the user permissions
sudo usermod -aG dialout $USER
```

Configuration in code:

```c
modbus_rtu_cfg_t cfg = {
    .device     = "/dev/ttyUSB0",
    .baud       = 9600,        // 9600 / 19200 / 38400 / 57600 / 115200
    .data_bits  = 8,
    .parity     = 'N',         // 'N', 'E', 'O'
    .stop_bits  = 1,           // 1 or 2; 2 typical with parity 'N'
    .timeout_ms = 500,
};
modbus_ctx_t *ctx = modbus_rtu_create(&cfg);
```

### Function codes implemented

| FC | Name | Purpose |
|---|---|---|
| 0x03 | Read Holding Registers | Read writable registers (setpoints, configuration) |
| 0x04 | Read Input Registers | Read read-only registers (measurements, status) |
| 0x06 | Write Single Register | Write a single 16-bit value |
| 0x10 | Write Multiple Registers | Atomic write of contiguous registers |

### 32-bit float decoding

Most industrial devices use big-endian word order (CD-AB or AB-CD). The mapping engine assumes AB-CD (high word first, IEEE-754 single precision):

```json
{ "reg_addr": 100, "reg_count": 2, "scale": 1.0, "unit": "kW" }
```

If your device uses CD-AB swap, set `reg_count: 2` and the engine will read both words; consult the device manual for byte order.

---

## Modbus TCP

```c
modbus_tcp_cfg_t cfg = {
    .host       = "192.168.1.50",
    .port       = 502,
    .timeout_ms = 1000,
};
modbus_ctx_t *ctx = modbus_tcp_create(&cfg);
```

The TCP implementation validates the MBAP transaction-id and protocol-id (must be 0x0000) on every response, defending against replay and malformed frames.

---

## MQTT (TLS / mTLS)

### One-way TLS (broker certificate verified)

```cpp
hal::mqtt::ClientConfig cfg;
cfg.host       = "broker.example.com";
cfg.port       = 8883;
cfg.tls.ca_file = "/etc/ssl/certs/ca-certificates.crt";
```

### Mutual TLS (client certificate)

```cpp
cfg.tls.ca_file     = "/etc/gateway-hal/ca.pem";
cfg.tls.cert_file   = "/etc/gateway-hal/client.crt";
cfg.tls.key_file    = "/etc/gateway-hal/client.key";
cfg.tls.verify_peer = true;
```

Generate a client certificate signed by your own CA:

```bash
openssl genrsa -out client.key 2048
openssl req -new -key client.key -out client.csr -subj "/CN=gateway-001"
openssl x509 -req -in client.csr -CA ca.pem -CAkey ca.key -out client.crt -days 3650
```

### Quality of Service

| QoS | Guarantee | When to use |
|---|---|---|
| 0 | At most once | High-frequency telemetry (temperature, current) |
| 1 | At least once | Setpoints, alarms |
| 2 | Exactly once | Energy meter totals, billing data |

---

## CAN / SocketCAN

```bash
# Bring up a CAN interface on Linux
sudo ip link set can0 type can bitrate 500000
sudo ip link set up can0
```

```cpp
hal::can::CanSocket sock("can0");
sock.open();
sock.add_filter(0x180, CAN_SFF_MASK);   // PDO1 TPDO from any node

sock.start_rx([](const hal::can::CanFrame& f) {
    // decode CANopen TPDO payload
});
```

---

## RS-485 (raw, without Modbus)

```cpp
hal::serial::Rs485Config cfg;
cfg.device              = "/dev/ttyS1";
cfg.baud                = 115200;
cfg.parity              = hal::serial::Parity::Even;
cfg.stop_bits           = 1;
cfg.use_rts_direction   = true;   // TIOCSRS485 hardware direction control
cfg.rts_delay_before_us = 100;    // settle time before TX
cfg.rts_delay_after_us  = 100;    // settle time after TX

hal::serial::Rs485 port(cfg);
port.open();
port.write(buffer, len);
port.read(rx_buffer, sizeof(rx_buffer), 200 /* ms */);
```
