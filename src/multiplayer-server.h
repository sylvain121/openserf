/*
 * * multiplayer-server.h - Local multiplayer host server (WebSocket)
 *
 * Copyright (C) 2026  The FreeSerf contributors
 *
 * This file is part of freeserf.
 *
 * freeserf is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * freeserf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with freeserf.  If not, see <http://www.gnu.org/licenses/>.
 */
#ifndef SRC_MULTIPLAYER_SERVER_H_
#define SRC_MULTIPLAYER_SERVER_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "src/host-session.h"
#include "src/multiplayer-lobby.h"
#include "src/multiplayer-protocol.h"
#include "src/net-socket.h"
#include "src/net-websocket.h"

namespace freeserf {

class MultiplayerServer {
 public:
  struct ClientConn {
    SocketHandle fd;
    uint32_t client_id;
    int slot_index; /* -1 if not assigned */
    std::string name;
    std::vector<uint8_t> inbuf;  // raw TCP recv buffer (WS handshake/frames)
    std::vector<uint8_t> app_inbuf; /* decoded MpProtocol stream bytes */
    std::vector<uint8_t> outbuf;    /* raw TCP send buffer */
    bool hello_received;
    bool ws_open;
    WebSocket::MessageAssembler ws_asm;
    ClientConn() : fd(NetSocket::kInvalid), client_id(0), slot_index(-1),
                   hello_received(false), ws_open(false) {}
  };

  MultiplayerServer();
  ~MultiplayerServer();

  bool Start(uint16_t port, std::string *error);
  void Stop();
  bool IsRunning() const { return listen_fd_ != NetSocket::kInvalid; }
  uint16_t GetBoundPort() const { return bound_port_; }

  const MpLobbyState &GetLobbyState() const { return lobby_; }
  void SetHostName(const std::string &name);

  /* Host-only lobby controls (local API). */
  bool SetSlotController(int slot, MpSlotController controller,
                         std::string *error);
  bool SetSlotTeam(int slot, int team, std::string *error);
  bool SetSlotAiFace(int slot, int face, std::string *error);
  bool SetLobbySettings(int map_size, int human_count, int ai_count,
                        std::string *error);
  bool SetSlotColor(int slot, int color, std::string *error);

  bool StartMatch(PGame game, std::string *error);
  bool StartMatchFromLobby(std::string *error);
  PGame GetMatchGame() const { return host_session_.GetGame(); }

  /* Poll network and authoritative game actions. */
  void Poll(PGame game, uint64_t now_ms);

  std::string GetLastError() const { return last_error_; }
  size_t GetConnectionCount() const { return clients_.size(); }
  bool IsMatchStarted() const { return host_session_.IsStarted(); }

 private:
  SocketHandle listen_fd_;
  uint16_t bound_port_;
  uint32_t next_client_id_;
  std::string last_error_;
  MpLobbyState lobby_;
  HostSession host_session_;
  std::map<uint32_t, ClientConn> clients_; /* key = client_id */
  bool net_inited_;

  void AcceptClients();
  void CloseClient(uint32_t client_id, const std::string &reason);
  void BroadcastFrame(const std::vector<uint8_t> &frame);
  void SendToClient(uint32_t client_id, const std::vector<uint8_t> &frame);
  void QueueToClient(ClientConn *c, const std::vector<uint8_t> &frame);
  void FlushClient(ClientConn *c);
  void ReadClient(ClientConn *c);
  void HandleFrame(ClientConn *c, MpMsgType type,
                   const std::vector<uint8_t> &payload);
  void HandleHello(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleReady(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleCommand(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleLobbyControl(ClientConn *c, MpMsgType type,
                          const std::vector<uint8_t> &payload);

  void BroadcastLobbyState();
  void RouteOutgoing(const std::vector<HostSession::OutgoingFrame> &out);
};

}  // namespace freeserf

#endif  // SRC_MULTIPLAYER_SERVER_H_
