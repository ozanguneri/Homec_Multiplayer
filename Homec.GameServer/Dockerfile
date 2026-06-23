# ── Stage 1: Build ───────────────────────────────────────────────────────────
FROM ubuntu:24.04 AS build

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    build-essential \
    cmake \
    pkg-config \
    libpq-dev \
    libhiredis-dev \
    libssl-dev \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src/Homec.GameServer

# Copy build system first (layer-cache friendly)
COPY Homec.GameServer/CMakeLists.txt .

# Copy sources
COPY Homec.GameServer/include/ include/
COPY Homec.GameServer/src/     src/
COPY Homec.GameServer/main.cpp .
COPY Shared/ /src/Shared/

# Build in Release mode
RUN cmake -B build -DCMAKE_BUILD_TYPE=Release && \
    cmake --build build --parallel $(nproc)

# ── Stage 2: Runtime ─────────────────────────────────────────────────────────
FROM ubuntu:24.04 AS runtime

ENV DEBIAN_FRONTEND=noninteractive

RUN apt-get update && apt-get install -y --no-install-recommends \
    libpq5 \
    libhiredis-dev \
    libssl3 \
    ca-certificates \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /app

COPY --from=build /src/Homec.GameServer/build/HomecGameServer .

# Game server binds to 0.0.0.0 — reachable from outside the container.
# TCP: reliable channel (login, state sync, chat)
# UDP: optional fast channel (movement, position updates) — expose via compose
EXPOSE 7777/tcp
EXPOSE 7777/udp

# Run as non-root — give homec write access to /app for log file
RUN useradd -r -s /bin/false homec && chown homec /app
USER homec

ENTRYPOINT ["./HomecGameServer"]
