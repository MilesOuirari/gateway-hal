# HVAC Bridge Example

Bridges HVAC field devices (Air Handling Units, chillers, boilers, VFDs) speaking Modbus RTU on an RS-485 bus to an MQTT broker for use in a building management system.

## Topology

```
┌──────────────────────────────────────────────────────────┐
│  Building Management System / Cloud                      │
│  (MQTT broker over TLS)                                  │
└──────────────────────────────────────────────────────────┘
                          ▲
                          │  building/floor3/...
                          │
┌──────────────────────────────────────────────────────────┐
│  Gateway (gateway-hal daemon)                            │
│  ─ Mapping engine reads HVAC config                      │
│  ─ Polls every 5 s; publishes scaled SI values           │
│  ─ Metrics endpoint at :9100/metrics                     │
└──────────────────────────────────────────────────────────┘
                          ▲
                          │  Modbus RTU @ 9600 baud
                          │  RS-485 multidrop
                          │
        ┌────────────┬────┴────────┬───────────────┐
        │            │             │               │
   slave 10      slave 11      slave 12       slave 13
   AHU          Chiller         Boiler           VFD
```

## Run

```bash
sudo gateway-hal \
    --config examples/hvac-bridge/config.json \
    --modbus-device /dev/ttyUSB0 \
    --modbus-baud 9600 \
    --mqtt-host mqtt.building.local
```
