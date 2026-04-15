# Changelog

All notable changes to this project will be documented in this file. The format follows [Keep a Changelog](https://keepachangelog.com/en/1.1.0/) and this project adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [0.4.0] — Unreleased

### Added
- Structured JSON logger (`hal/log/`) with thread-safe emission and runtime level control.
- Prometheus-compatible metrics endpoint (`hal/metrics/`) with built-in HTTP server.
- RS-485 half-duplex driver (`hal/serial/`) using the kernel TIOCSRS485 ioctl.
- Production daemon (`daemon/gateway_daemon.cpp`) with SIGHUP config reload, graceful shutdown, and systemd watchdog integration.
- Mapping configuration schema (`mapping-engine/config_schema.json`) with strict validation, descriptive errors.
- HVAC bridge example (`examples/hvac-bridge/`) targeting building-management deployments.
- Documentation set in `docs/`: architecture, protocols, deployment, security.
- libFuzzer target for the Modbus frame parser (`tests/fuzz/`).
- Multi-stage `Dockerfile` producing a hardened, minimal runtime image.
- `clang-format`, `.editorconfig`, and `CONTRIBUTING.md` for contributor onboarding.

### Changed
- Modbus TCP parser now validates transaction id and protocol id on responses to defend against replayed or malformed frames.
- Mapping engine reports a human-readable error string via `last_error()` when config loading fails.

### Security
- All production builds now ship with `-fstack-protector-strong`, `_FORTIFY_SOURCE=2`, RELRO, BIND_NOW, and PIE.

## [0.3.0] — 2025-09-15

### Added
- ARM cross-compile CI job (`gcc-arm-linux-gnueabihf`).
- Catch2 unit tests for Modbus CRC and mapping engine.
- Power-meter example with 3-phase voltage, current, power, and energy mappings.

## [0.2.0] — 2025-02-14

### Added
- JSON-driven mapping engine bridging Modbus registers to MQTT topics.
- SocketCAN abstraction with filter support and RX thread.

## [0.1.0] — 2024-12-11

### Added
- Modbus RTU and TCP transport with function codes 0x03/04/06/10.
- MQTT client wrapper around libmosquitto with TLS support.
- Initial CMake build system and ARM toolchain file.

[0.4.0]: https://github.com/MilesOuirari/gateway-hal/releases/tag/v0.4.0
[0.3.0]: https://github.com/MilesOuirari/gateway-hal/releases/tag/v0.3.0
[0.2.0]: https://github.com/MilesOuirari/gateway-hal/releases/tag/v0.2.0
[0.1.0]: https://github.com/MilesOuirari/gateway-hal/releases/tag/v0.1.0
