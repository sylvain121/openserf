/*
 * * signaling-server.h - Dedicated signaling/lobby server (no game/simulation)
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
#ifndef SRC_SIGNALING_SERVER_H_
#define SRC_SIGNALING_SERVER_H_

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "src/multiplayer-lobby.h"
#include "src/multiplayer-protocol.h"
#include "src/net-socket.h"
#include "src/net-websocket.h"

namespace freeserf {

class SignalingServer {
 public:
  struct ClientConn {
    SocketHandle fd;
    uint32_t client_id;
    int slot_index; /* -1 if not assigned */
    std::string name;
    std::string room_id;
    std::string peer_ip;
    std::vector<uint8_t> inbuf;  // raw TCP recv buffer (WS handshake/frames)
    std::vector<uint8_t> app_inbuf; /* decoded MpProtocol stream bytes */
    std::vector<uint8_t> outbuf;    /* raw TCP send buffer */
    bool hello_received;
    bool ws_open;
    WebSocket::MessageAssembler ws_asm;
    ClientConn() : fd(NetSocket::kInvalid), client_id(0), slot_index(-1),
                   hello_received(false), ws_open(false) {}
  };

  struct Room {
    std::string id;
    MpLobbyState lobby;
    uint32_t host_client_id;
    Room() : host_client_id(0) {}
  };

  SignalingServer();
  ~SignalingServer();

  bool Start(uint16_t port, std::string *error);
  void Stop();
  bool IsRunning() const { return listen_fd_ != NetSocket::kInvalid; }
  uint16_t GetBoundPort() const { return bound_port_; }
  void Poll(uint64_t now_ms);
  size_t GetConnectionCount() const { return clients_.size(); }
  size_t GetRoomCount() const { return rooms_.size(); }
  const MpLobbyState *GetRoomLobby(const std::string &room_id) const;
  void SetIceServers(const std::vector<MpIceServer> &servers);
  const std::vector<MpIceServer> &GetIceServers() const { return ice_servers_; }

  static bool IsPrivatePeerAddress(const std::string &ip);
  static std::string RewriteIceCandidateForPeer(const std::string &payload,
                                                const std::string &peer_ip);

 private:
  static const size_t kMaxFrame = 128 * 1024;
  static const size_t kMaxInbuf = 512 * 1024;
  static const size_t kMaxOutbuf = 512 * 1024;
  static const size_t kMaxRooms = 64;
  static const size_t kMaxConnections = 256;

  SocketHandle listen_fd_;
  uint16_t bound_port_;
  uint32_t next_client_id_;
  std::string last_error_;
  std::map<uint32_t, ClientConn> clients_; /* key = client_id */
  std::map<std::string, Room> rooms_;
  std::vector<MpIceServer> ice_servers_;
  bool net_inited_;

  void AcceptClients();
  void CloseClient(uint32_t client_id);
  void SendToClient(uint32_t client_id, const std::vector<uint8_t> &frame);
  void QueueToClient(ClientConn *c, const std::vector<uint8_t> &frame);
  void FlushClient(ClientConn *c);
  void ReadClient(ClientConn *c);
  void HandleFrame(ClientConn *c, MpMsgType type,
                   const std::vector<uint8_t> &payload);
  void HandleHello(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleCreateRoom(ClientConn *c);
  void HandleJoinRoom(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleReady(ClientConn *c, const std::vector<uint8_t> &payload);
  void HandleLobbyControl(ClientConn *c, MpMsgType type,
                          const std::vector<uint8_t> &payload);
  void HandleSignal(ClientConn *c, const std::vector<uint8_t> &payload);

  void BroadcastLobbyState(Room *room);
  void BroadcastToRoom(Room *room, const std::vector<uint8_t> &frame,
                       uint32_t except_client_id = 0);
  Room *GetRoom(const std::string &room_id);
  Room *GetRoomForClient(ClientConn *c);
  std::string GenerateRoomId();
  void PromoteHostIfNeeded(Room *room);
  void RemoveClientFromRoom(uint32_t client_id, bool disconnected);
  void SendError(uint32_t client_id, const std::string &message);
};

}  // namespace freeserf

#endif  // SRC_SIGNALING_SERVER_H_
