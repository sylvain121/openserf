/*
 * freeserf-server.cc - Dedicated multiplayer signaling server entry point
 */

#include <cstdlib>
#include <csignal>
#include <iostream>
#include <string>
#include <vector>

#include "src/log.h"
#include "src/multiplayer-protocol.h"
#include "src/signaling-server.h"

#ifndef _WIN32
# include <unistd.h>
#else
# include <windows.h>
static void usleep(unsigned int usec) { Sleep(usec / 1000); }
#endif

static volatile sig_atomic_t g_running = 1;

static void on_signal(int /*sig*/) {
  g_running = 0;
}

static void print_help(const char *prog) {
  std::cout << "Usage: " << prog << " [options]\n"
            << "Options:\n"
            << "  -p PORT   Listen port (default 27330)\n"
            << "  -d        Run as daemon (detach from terminal)\n"
            << "  -h        Show this help\n"
            << "\n"
            << "Environment (optional ICE config):\n"
            << "  FREESERF_STUN_URL   STUN server URL (replaces default STUN)\n"
            << "  FREESERF_TURN_URL   TURN server URL\n"
            << "  FREESERF_TURN_USER  TURN username\n"
            << "  FREESERF_TURN_PASS  TURN credential/password\n"
            << "\n"
            << "This server provides lobby/signaling only (no game simulation).\n";
}

static const char *get_env_or_null(const char *name) {
  const char *v = std::getenv(name);
  if (v == nullptr || *v == '\0') return nullptr;
  return v;
}

int main(int argc, char *argv[]) {
  uint16_t port = 27330;
  bool run_as_daemon = false;

  for (int i = 1; i < argc; i++) {
    std::string arg = argv[i];
    if (arg == "-h" || arg == "--help") {
      print_help(argv[0]);
      return 0;
    } else if (arg == "-p" && i + 1 < argc) {
      port = static_cast<uint16_t>(atoi(argv[++i]));
    } else if (arg == "-d") {
      run_as_daemon = true;
    } else {
      std::cerr << "Unknown option: " << arg << "\n";
      print_help(argv[0]);
      return 1;
    }
  }

#ifndef _WIN32
  if (run_as_daemon) {
    if (daemon(0, 0) != 0) {
      std::cerr << "Failed to daemonize\n";
      return 1;
    }
  }
#endif

  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
#ifndef _WIN32
  signal(SIGPIPE, SIG_IGN);
#endif

  std::cout << "FreeSerf signaling server\n";
  std::cout << "Listening on port " << port << "...\n";

  freeserf::SignalingServer server;

  std::vector<freeserf::MpIceServer> ice_servers;
  const char *stun_url = get_env_or_null("FREESERF_STUN_URL");
  if (stun_url != nullptr) {
    freeserf::MpIceServer stun;
    stun.url = stun_url;
    ice_servers.push_back(stun);
  } else {
    freeserf::MpIceServer stun;
    stun.url = "stun:stun.l.google.com:19302";
    ice_servers.push_back(stun);
  }
  const char *turn_url = get_env_or_null("FREESERF_TURN_URL");
  if (turn_url != nullptr) {
    freeserf::MpIceServer turn;
    turn.url = turn_url;
    const char *turn_user = get_env_or_null("FREESERF_TURN_USER");
    const char *turn_pass = get_env_or_null("FREESERF_TURN_PASS");
    if (turn_user != nullptr) turn.username = turn_user;
    if (turn_pass != nullptr) turn.credential = turn_pass;
    ice_servers.push_back(turn);
  }
  server.SetIceServers(ice_servers);

  std::string err;
  if (!server.Start(port, &err)) {
    std::cerr << "Failed to start server: " << err << "\n";
    return 1;
  }

  std::cout << "Server started on port " << server.GetBoundPort() << "\n";
  std::cout << "Press Ctrl+C to stop.\n";

  while (g_running) {
    server.Poll(0);

    static int tick_count = 0;
    if (++tick_count % 100 == 0) {
      size_t clients = server.GetConnectionCount();
      size_t rooms = server.GetRoomCount();
      if (clients > 0 || rooms > 0) {
        std::cout << "[status] clients=" << clients
                  << " rooms=" << rooms << "\n";
      }
    }

    usleep(16000); /* ~60fps poll rate */
  }

  std::cout << "\nShutting down...\n";
  server.Stop();
  std::cout << "Server stopped.\n";
  return 0;
}
