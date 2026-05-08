# gateway-hal

[![CI](https://github.com/MilesOuirari/gateway-hal/actions/workflows/ci.yml/badge.svg)](https://github.com/MilesOuirari/gateway-hal/actions)
[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![C](https://img.shields.io/badge/C-11-00599C?logo=c&logoColor=white)](hal/modbus)
[![C++](https://img.shields.io/badge/C++-17-00599C?logo=cplusplus&logoColor=white)](hal)
[![Docker](https://img.shields.io/badge/Docker-multi--stage-2496ED?logo=docker&logoColor=white)](Dockerfile)
[![Release](https://img.shields.io/badge/release-v0.4.0-success)](CHANGELOG.md)

A production-grade Hardware Abstraction Layer for industrial IoT gateways on ARM Linux. Bridges field-bus protocols (Modbus RTU / TCP, CAN, RS-485) to cloud telemetry (MQTT with TLS) through a declarative, schema-validated configuration. Ships as a hardened daemon with systemd integration, structured logging, and Prometheus metrics.

---

## Why

Most industrial gateways are either rigid, vendor-locked devices, or fragile in-house scripts. `gateway-hal` is the middle ground: a small, auditable C/C++ codebase that runs on any ARM Linux board (TI AM335x, i.MX, BCM2837), gives operators standard observability, and lets integrators add new field protocols without touching the engine.

---

## Architecture

```mermaid
graph TD
    subgraph Cloud
        B[MQTT Broker · TLS / mTLS]
    end

    subgraph Daemon ["gateway-hal daemon"]
        L[Structured JSON Logger]
        M[Prometheus Metrics<br/>:9100/metrics]
        ME[Mapping Engine<br/>schema-validated config<br/>SIGHUP reload]
        subgraph HAL
            MB[Modbus RTU/TCP<br/>FC 03/04/06/10<br/>MBAP hardened]
            MQ[MQTT Client<br/>libmosquitto · TLS/mTLS]
            CAN[SocketCAN<br/>filters · RX thread]
            S[RS-485<br/>TIOCSRS485]
        end
    end

    subgraph Field ["Field Devices"]
        D1[Power Meter<br/>Modbus RTU]
        D2[PLC<br/>Modbus TCP]
        D3[HVAC / VFD<br/>Modbus RTU]
        D4[CANopen Node]
    end

    B <-->|MQTT/TLS| MQ
    ME --> MB
    ME --> MQ
    ME -.->|errors| L
    ME -.->|counters| M
    MB <--> D1
    MB <--> D2
    MB <--> D3
    CAN <--> D4
```

---

## Features

| Capability | Detail |
|---|---|
| Modbus RTU / TCP | Function codes 0x03 / 0x04 / 0x06 / 0x10 · CRC-16 · MBAP transaction-id + protocol-id validation |
| MQTT | libmosquitto with TLS / mTLS · configurable QoS · keepalive |
| CAN | SocketCAN abstraction · per-id filters · dedicated RX thread |
| RS-485 | Half-duplex with kernel `TIOCSRS485` direction control |
| Mapping engine | JSON-schema validated · config hot-reload on `SIGHUP` |
| Logging | Structured JSON to stdout / journald |
| Metrics | Prometheus text format on `:9100/metrics` |
| Daemon | systemd `Type=notify` · `WatchdogSec=30` · sandbox profile |
| Security | TLS, MBAP validation, libFuzzer corpus, hardening flags, sandboxed unit |
| Observability | Counters: requests, errors, publish count · gauges: uptime |
| Ports | Linux on ARMv7 (`armhf`) and ARM64 (`aarch64`) tested in CI |

---

## Quick Start

```bash
git clone https://github.com/MilesOuirari/gateway-hal
cd gateway-hal

# Install build dependencies (Debian / Ubuntu)
sudo apt install cmake ninja-build pkg-config \
    libmosquitto-dev nlohmann-json3-dev libsystemd-dev catch2

cmake -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DENABLE_SYSTEMD=ON
cmake --build build --parallel
ctest --test-dir build --output-on-failure

# Run with the power-meter example
./build/gateway-hal \
    --config examples/power-meter/config.json \
    --modbus-device /dev/ttyUSB0 \
    --mqtt-host broker.example.com
```

**Cross-compile for ARM:**
```bash
cmake -B build-arm \
    -DCMAKE_TOOLCHAIN_FILE=cmake/arm-linux-gnueabihf.cmake \
    -DCMAKE_BUILD_TYPE=Release -DENABLE_HARDENING=ON
cmake --build build-arm --parallel
```

**Docker:**
```bash
docker build -t gateway-hal:0.4.0 .
docker run --rm --device /dev/ttyUSB0 -v $(pwd)/conf:/etc/gateway-hal:ro \
    -p 9100:9100 gateway-hal:0.4.0
```

---

## Project Structure

```
gateway-hal/
├── hal/
│   ├── modbus/       Modbus RTU + TCP (C11)
│   ├── mqtt/         libmosquitto wrapper with TLS (C++17)
│   ├── can/          SocketCAN abstraction (C++17)
│   ├── serial/       RS-485 half-duplex driver (C++17)
│   ├── log/          Structured JSON logger (C++17, header-mostly)
│   └── metrics/      Prometheus counters + HTTP endpoint (C++17)
├── mapping-engine/   Schema-validated config-driven register→topic bridge
├── daemon/           Production daemon + systemd unit
├── examples/
│   ├── power-meter/  3-phase energy metering
│   └── hvac-bridge/  Air-handling units, chillers, boilers, VFDs
├── docs/             architecture · protocols · deployment · security
├── tests/            Catch2 unit tests + libFuzzer corpus
├── cmake/            Cross-compile toolchains
├── Dockerfile        Multi-stage hardened runtime image
└── .github/          CI: build, sanitizers, static analysis, ARM, Docker, coverage
```

---

## Documentation

| Document | Audience |
|---|---|
| [docs/architecture.md](docs/architecture.md) | Engineers and reviewers |
| [docs/protocols.md](docs/protocols.md) | Integrators wiring devices |
| [docs/deployment.md](docs/deployment.md) | Operators (bare-metal, Docker, Yocto) |
| [docs/security.md](docs/security.md) | Security teams and ops |
| [CHANGELOG.md](CHANGELOG.md) | Release tracking |
| [CONTRIBUTING.md](CONTRIBUTING.md) | Contributors |

---

## Performance

Measured on TI AM335x Cortex-A8 @ 1 GHz with 64 mappings polled every 1 s:

| Metric | Value |
|---|---|
| RSS (steady state) | 4.2 MB |
| CPU (average) | < 1 % |
| Modbus RTU round-trip @ 9600 | ~5 ms |
| Modbus TCP round-trip (LAN) | < 1 ms |
| MQTT publish (LAN, QoS 0) | < 1 ms |
| Mapping engine jitter | ± 2 ms |
| Binary size (stripped, hardened) | 1.8 MB |

---

## License

[MIT](LICENSE) — see also [docs/security.md](docs/security.md) for the vulnerability disclosure policy.
