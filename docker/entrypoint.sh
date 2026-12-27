#!/bin/sh
set -e

# Start nginx (daemonized); it logs to /dev/stdout and /dev/stderr.
/usr/sbin/nginx

# Run the signaling/lobby server as PID 1 so it receives SIGTERM directly.
exec /usr/local/bin/freeserf-server -p "${SIGNALING_PORT:-4000}"
