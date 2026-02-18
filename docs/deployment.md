# Deployment

Three deployment paths are supported: bare-metal Linux with systemd, Docker, and Yocto integration.

---

## 1. Bare metal — systemd

### Install

```bash
sudo install -m 0755 build/gateway-hal /usr/bin/gateway-hal

sudo install -d /etc/gateway-hal
sudo install -m 0644 daemon/systemd/gateway-hal.conf /etc/gateway-hal/
sudo install -m 0644 examples/power-meter/config.json /etc/gateway-hal/mapping.json

sudo install -m 0644 daemon/systemd/gateway-hal.service /etc/systemd/system/

sudo useradd --system --no-create-home --shell /usr/sbin/nologin gateway
sudo usermod -aG dialout gateway

sudo systemctl daemon-reload
sudo systemctl enable --now gateway-hal
```

### Operate

```bash
# Live logs (structured JSON)
journalctl -u gateway-hal -f -o cat | jq .

# Trigger a config reload without restart
sudo systemctl reload gateway-hal     # sends SIGHUP

# Inspect metrics
curl -s http://localhost:9100/metrics
```

### Watchdog

The service uses `Type=notify` and `WatchdogSec=30`. The daemon calls `sd_notify(WATCHDOG=1)` every second from the main loop. If the main loop blocks for more than 30 s, systemd will restart the process.

---

## 2. Docker

### Build

```bash
docker build -t gateway-hal:0.4.0 -f Dockerfile .
```

### Run

```bash
docker run -d \
    --name gateway-hal \
    --restart unless-stopped \
    --device /dev/ttyUSB0:/dev/ttyS1 \
    -v /etc/gateway-hal:/etc/gateway-hal:ro \
    -p 9100:9100 \
    gateway-hal:0.4.0 \
    --config /etc/gateway-hal/mapping.json \
    --modbus-device /dev/ttyS1 \
    --mqtt-host broker.example.com
```

The container is built FROM `debian:bookworm-slim` and contains only the binary, libmosquitto, and CA certificates. Final image is ~30 MB.

---

## 3. Yocto / OpenEmbedded

A bbappend-friendly recipe lives in `yocto/meta-gateway-hal/`. To integrate into your image:

```bitbake
# conf/local.conf
IMAGE_INSTALL:append = " gateway-hal"

# meta-your-distro/recipes-core/images/your-image.bb
SYSTEMD_AUTO_ENABLE:pn-gateway-hal = "enable"
```

The recipe pins SOEM and libmosquitto versions and disables debug symbols in production builds. Cross-compilation for `armhf` and `aarch64` is tested in CI.

---

## Configuration Management

For fleets, place `mapping.json` under configuration management (Ansible, NixOS, or a fleet-config service). The daemon hot-reloads on `SIGHUP`:

```bash
ansible-playbook -i hosts.ini deploy-mappings.yml
ansible all -m systemd -a "name=gateway-hal state=reloaded"
```

---

## Resource Footprint

Measured on a TI AM335x Cortex-A8 @ 1 GHz with 64 mappings polled every 1 s:

| Metric | Value |
|---|---|
| RSS (steady state) | 4.2 MB |
| CPU (avg) | < 1% |
| Modbus round-trip | 12 ms / rule |
| MQTT publish | < 1 ms / rule |
| Binary size (stripped) | 1.8 MB |
