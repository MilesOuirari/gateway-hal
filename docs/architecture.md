# Architecture

`gateway-hal` is built as four loosely coupled layers communicating through narrow, well-defined interfaces. Each layer can be replaced or extended without touching the others.

```
┌─────────────────────────────────────────────────────────────┐
│  Application                                                │
│  • daemon/gateway_daemon.cpp — lifecycle, signals           │
│  • examples/* — domain-specific bridges                     │
└─────────────────────────────────────────────────────────────┘
                              ▲
                              │
┌─────────────────────────────────────────────────────────────┐
│  Mapping Engine                                             │
│  • mapping-engine/                                          │
│  • JSON-schema validated config                             │
│  • Poll thread iterates rules at configurable cadence       │
└─────────────────────────────────────────────────────────────┘
              ▲                                ▲
              │ read fn                        │ publish fn
              │                                │
┌─────────────────────────────┐  ┌─────────────────────────────┐
│  Field-bus HAL              │  │  Cloud HAL                  │
│  • hal/modbus (RTU + TCP)   │  │  • hal/mqtt (TLS/mTLS)      │
│  • hal/can (SocketCAN)      │  │                             │
│  • hal/serial (RS-485)      │  │                             │
└─────────────────────────────┘  └─────────────────────────────┘
              ▲                                ▲
              │                                │
┌─────────────────────────────┐  ┌─────────────────────────────┐
│  Linux Kernel               │  │  TCP/IP stack + OpenSSL     │
│  • TTY layer / SocketCAN    │  │                             │
│  • TIOCSRS485 ioctl         │  │                             │
└─────────────────────────────┘  └─────────────────────────────┘
```

## Threading Model

- **Main thread** — daemon lifecycle, signal handling, watchdog ping
- **Mapping engine poll thread** — sequential per-rule polling; configurable interval
- **MQTT loop thread** — `mosquitto_loop_forever`, services keepalive and incoming messages
- **CAN RX thread** — optional, only when CAN reception is registered
- **Metrics HTTP thread** — single-threaded accept loop, one client at a time

All shared state is either atomic (counters), mutex-protected (gauges, subscription table), or copied through value semantics across thread boundaries. There are no lock-free queues or thread pools — the workload doesn't warrant them.

## Cross-cutting Concerns

| Concern | Module | Notes |
|---|---|---|
| Logging | `hal/log` | JSON lines on stdout; integrates with journald |
| Metrics | `hal/metrics` | Prometheus text format on `:9100/metrics` |
| Config | `mapping-engine/config_schema.json` | Validated at startup; SIGHUP reload |
| Health | systemd `Type=notify` + watchdog | `sd_notify(WATCHDOG=1)` every second |

## Module Boundaries

The mapping engine knows **nothing** about Modbus or MQTT. It receives two function objects:

```cpp
using ReadRegisters = std::function<bool(uint8_t, uint16_t, uint16_t, uint16_t*)>;
using PublishMqtt   = std::function<bool(const std::string&, const std::string&)>;
```

This is what makes the engine trivially testable (see `tests/test_mapping_engine.cpp` — full polling cycle exercised without a single byte of real I/O) and what makes adding new protocols (BACnet, OPC-UA, KNX) a matter of writing one more callback, not touching the engine.

## Data Flow (single poll cycle)

1. Mapping engine wakes after `poll_interval_ms`
2. For each rule:
   1. `read_fn(slave_id, reg_addr, reg_count, &buffer[])` — Modbus request
   2. Decode raw registers → physical value via `scale` + `offset`
   3. Format JSON payload with name, value, unit, ISO-8601 timestamp
   4. `publish_fn(topic, payload)` — MQTT publish
   5. Increment metrics counters
3. Sleep until next cycle

A single rule failure is logged but does not abort the cycle.
