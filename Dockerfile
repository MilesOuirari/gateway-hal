# syntax=docker/dockerfile:1.6

#───────────────────────────────────────────────────────────────────────
# Stage 1: build
#───────────────────────────────────────────────────────────────────────
FROM debian:bookworm-slim AS build

RUN apt-get update -qq && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        build-essential \
        cmake \
        ninja-build \
        pkg-config \
        libmosquitto-dev \
        nlohmann-json3-dev \
        libsystemd-dev \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake -B build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DENABLE_HARDENING=ON \
        -DENABLE_SYSTEMD=ON \
        -DBUILD_TESTS=OFF \
        -DBUILD_EXAMPLES=ON && \
    cmake --build build --parallel && \
    strip build/gateway-hal

#───────────────────────────────────────────────────────────────────────
# Stage 2: runtime
#───────────────────────────────────────────────────────────────────────
FROM debian:bookworm-slim

RUN apt-get update -qq && \
    DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
        libmosquitto1 \
        libsystemd0 \
        ca-certificates \
    && rm -rf /var/lib/apt/lists/* /var/cache/apt/archives/* && \
    groupadd --system gateway && \
    useradd  --system --gid gateway --no-create-home --shell /usr/sbin/nologin gateway

COPY --from=build /src/build/gateway-hal              /usr/bin/gateway-hal
COPY --from=build /src/examples/power-meter/config.json /etc/gateway-hal/mapping.json

USER gateway
EXPOSE 9100/tcp

ENTRYPOINT ["/usr/bin/gateway-hal"]
CMD ["--help"]

LABEL org.opencontainers.image.title="gateway-hal" \
      org.opencontainers.image.description="Industrial IoT gateway HAL" \
      org.opencontainers.image.source="https://github.com/MilesOuirari/gateway-hal" \
      org.opencontainers.image.licenses="MIT"
