# Security

This document covers the threat model, hardening choices, and operational practices for `gateway-hal` deployments.

---

## Threat Model

Industrial IoT gateways sit at the OT/IT boundary, exposing field-bus devices to networked infrastructure. The realistic threats:

| Threat | Vector | Mitigation |
|---|---|---|
| Eavesdropping on telemetry | Network sniffing | MQTT/TLS with strong cipher suites |
| Broker impersonation | DNS poisoning, ARP spoof | Peer verification with pinned CA |
| Unauthorized gateway | Compromised broker accepts any client | Mutual TLS (client certificate) |
| Malicious Modbus payload | Hostile peer on RS-485 or TCP | MBAP validation, CRC, frame length bounds |
| Local privilege escalation | Compromised process | systemd hardening (see below) |
| Persistence on the device | Filesystem write | `ProtectSystem=strict` + read-only rootfs |
| Memory corruption exploitation | Crafted Modbus frames | ASan/UBSan in CI, libFuzzer corpus |

---

## TLS Configuration

The MQTT client uses libmosquitto with OpenSSL. Configure the CA bundle and optionally a client certificate:

```cpp
hal::mqtt::ClientConfig cfg;
cfg.tls.ca_file     = "/etc/gateway-hal/ca.pem";    // pinned CA
cfg.tls.cert_file   = "/etc/gateway-hal/client.crt"; // mutual TLS
cfg.tls.key_file    = "/etc/gateway-hal/client.key";
cfg.tls.verify_peer = true;
```

The default `verify_peer=true` rejects self-signed broker certificates not present in the CA bundle.

---

## Modbus Hardening

The TCP frame parser validates three fields on every response:

1. **Transaction ID** must match the outstanding request — defends against replay
2. **Protocol ID** must be `0x0000` — anything else is malformed
3. **Length field** must satisfy `2 ≤ rlen ≤ MODBUS_MAX_PDU_SIZE + 1` — bounds the subsequent read

A fuzz target (`tests/fuzz/modbus_fuzz.cpp`) exercises the CRC routine and frame parser with libFuzzer + ASan to catch regressions.

---

## Build-time Hardening

Compile flags applied to all production builds (see `CMakeLists.txt` `ENABLE_HARDENING` option):

```
-fstack-protector-strong
-D_FORTIFY_SOURCE=2
-Wformat -Wformat-security -Werror=format-security
-fPIE -pie
-Wl,-z,relro -Wl,-z,now
-Wl,-z,noexecstack
```

The Docker image is built with these flags in the multi-stage builder.

---

## Runtime Hardening (systemd)

The provided unit file enables:

- `NoNewPrivileges=true`
- `ProtectSystem=strict` — read-only `/usr`, `/boot`, `/etc`
- `ProtectHome=true`
- `PrivateTmp=true`
- `ProtectKernelTunables=true`, `ProtectKernelModules=true`, `ProtectControlGroups=true`
- `MemoryDenyWriteExecute=true` — no W^X violation
- `RestrictAddressFamilies=AF_INET AF_INET6 AF_UNIX`
- `RestrictNamespaces=true`
- `LockPersonality=true`
- `CapabilityBoundingSet=` — drops all capabilities
- `DeviceAllow=` whitelist for TTY devices only

The service runs as a dedicated unprivileged user (`gateway`) in the `dialout` group for serial access.

---

## Certificate Provisioning

For fleet deployments, automate per-device client certificates:

```bash
# At factory provisioning, on the build host:
DEVICE_ID=gateway-$(uuidgen)
openssl req -new -newkey rsa:2048 -nodes \
    -keyout "${DEVICE_ID}.key" -out "${DEVICE_ID}.csr" \
    -subj "/CN=${DEVICE_ID}"

openssl x509 -req -in "${DEVICE_ID}.csr" \
    -CA fleet-ca.pem -CAkey fleet-ca.key -CAcreateserial \
    -out "${DEVICE_ID}.crt" -days 1825 \
    -extfile <(echo "extendedKeyUsage = clientAuth")

# Provision onto the device:
scp "${DEVICE_ID}.{key,crt}" gateway@$IP:/etc/gateway-hal/
ssh gateway@$IP "chmod 0400 /etc/gateway-hal/${DEVICE_ID}.key"
```

Broker-side ACL keys access by `CN`:

```
# mosquitto.acl
user gateway-*
topic write building/+/+/+/+
topic read  command/+/+
```

---

## Reporting Vulnerabilities

Open a private security advisory on GitHub: `Security → Report a vulnerability`. Do not file public issues for security bugs.
