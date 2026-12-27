# syntax=docker/dockerfile:1

# ---------------------------------------------------------------------------
# Stage 1: Web client (Emscripten / Open HD data pack)
# ---------------------------------------------------------------------------
FROM emscripten/emsdk:7.0.5 AS wasm-builder

WORKDIR /src
COPY . .

RUN emcmake cmake -S . -B build-wasm \
      -DCMAKE_BUILD_TYPE=Release \
      -DFREESERF_WASM_OPEN_HD=ON \
      -DCPPLINT_FOUND=ON \
      -DCPPLINT_COMMAND=/bin/true \
 && cmake --build build-wasm --target FreeSerf -j"$(nproc)"

# ---------------------------------------------------------------------------
# Stage 2: Dedicated signaling/lobby server (native, no SDL runtime needed)
# ---------------------------------------------------------------------------
FROM debian:bookworm-slim AS server-builder

RUN apt-get update \
 && apt-get install -y --no-install-recommends \
      build-essential \
      ca-certificates \
      cmake \
      git \
      libsdl2-dev \
 && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake -S . -B build-server \
      -DCMAKE_BUILD_TYPE=Release \
      -DENABLE_TESTS=OFF \
      -DENABLE_SDL2_MIXER=OFF \
      -DENABLE_SDL2_IMAGE=OFF \
      -DCPPLINT_FOUND=ON \
      -DCPPLINT_COMMAND=/bin/true \
 && cmake --build build-server --target freeserf-server -j"$(nproc)"

# ---------------------------------------------------------------------------
# Stage 3: Runtime (nginx static web client + signaling server)
# ---------------------------------------------------------------------------
FROM debian:bookworm-slim

RUN apt-get update \
 && apt-get install -y --no-install-recommends nginx \
 && rm -rf /var/lib/apt/lists/* \
 && rm -f /etc/nginx/sites-enabled/default

COPY --from=wasm-builder /src/build-wasm/src/FreeSerfHD.* /usr/share/nginx/html/
COPY --from=server-builder /src/build-server/src/freeserf-server /usr/local/bin/freeserf-server
COPY docker/nginx.conf /etc/nginx/conf.d/freeserf.conf
COPY docker/entrypoint.sh /usr/local/bin/docker-entrypoint.sh
RUN chmod +x /usr/local/bin/docker-entrypoint.sh

# 8095: web client (FreeSerfHD.html), 4000: WebSocket signaling/lobby server.
EXPOSE 8095 4000

# Optional ICE configuration passed through to freeserf-server:
#   FREESERF_STUN_URL, FREESERF_TURN_URL, FREESERF_TURN_USER, FREESERF_TURN_PASS
# SIGNALING_PORT changes the signaling port (default 4000, matching the client
# default "<page-host>:4000"; if changed, users must edit the Server field).
ENV SIGNALING_PORT=4000

ENTRYPOINT ["/usr/local/bin/docker-entrypoint.sh"]
