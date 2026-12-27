/*
 * * signaling-server.cc - Dedicated signaling/lobby server (no game/simulation)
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
#include "src/signaling-server.h"

#include <algorithm>
#include <cctype>

#include "src/log.h"

namespace freeserf {

static std::string to_upper_ascii(const std::string &s) {
  std::string r = s;
  for (size_t i = 0; i < r.size(); i++) {
    r[i] = static_cast<char>(std::toupper(static_cast<unsigned char>(r[i])));
  }
  return r;
}

static bool parse_ipv4_octets(const std::string &ip, unsigned int octets[4]) {
  size_t pos = 0;
  for (int i = 0; i < 4; i++) {
    if (pos >= ip.size() || ip[pos] < '0' || ip[pos] > '9') return false;
    unsigned int value = 0;
    int digits = 0;
    while (pos < ip.size() && ip[pos] >= '0' && ip[pos] <= '9') {
      value = value * 10 + static_cast<unsigned int>(ip[pos] - '0');
      if (value > 255) return false;
      digits++;
      if (digits > 3) return false;
      pos++;
    }
    if (digits == 0) return false;
    octets[i] = value;
    if (i < 3) {
      if (pos >= ip.size() || ip[pos] != '.') return false;
      pos++;
    }
  }
  return pos == ip.size();
}

bool
SignalingServer::IsPrivatePeerAddress(const std::string &ip) {
  unsigned int o[4] = {0, 0, 0, 0};
  if (!parse_ipv4_octets(ip, o)) return false;
  if (o[0] == 10) return true;
  if (o[0] == 172 && o[1] >= 16 && o[1] <= 31) return true;
  if (o[0] == 192 && o[1] == 168) return true;
  if (o[0] == 127) return true;
  if (o[0] == 169 && o[1] == 254) return true;
  return false;
}

std::string
SignalingServer::RewriteIceCandidateForPeer(const std::string &payload,
                                            const std::string &peer_ip) {
  if (!IsPrivatePeerAddress(peer_ip)) return payload;

  const std::string key = "\"candidate\"";
  size_t key_pos = payload.find(key);
  if (key_pos == std::string::npos) return payload;
  size_t colon = payload.find(':', key_pos + key.size());
  if (colon == std::string::npos) return payload;
  size_t q1 = payload.find('"', colon + 1);
  if (q1 == std::string::npos) return payload;

  std::string value;
  size_t i = q1 + 1;
  bool closed = false;
  while (i < payload.size()) {
    char ch = payload[i];
    if (ch == '\\') {
      /* Candidate strings are not expected to contain escapes. */
      return payload;
    }
    if (ch == '"') {
      closed = true;
      break;
    }
    value.push_back(ch);
    i++;
  }
  if (!closed) return payload;
  size_t q2 = i;

  std::vector<std::string> tokens;
  std::string tok;
  for (size_t j = 0; j <= value.size(); j++) {
    if (j == value.size() || value[j] == ' ') {
      if (!tok.empty()) {
        tokens.push_back(tok);
        tok.clear();
      }
    } else {
      tok.push_back(value[j]);
    }
  }
  if (tokens.size() < 6) return payload;

  const std::string &addr = tokens[4];
  const std::string &port = tokens[5];
  const std::string suffix = ".local";
  if (addr.size() <= suffix.size()) return payload;
  std::string tail = addr.substr(addr.size() - suffix.size());
  for (size_t t = 0; t < tail.size(); t++) {
    tail[t] =
        static_cast<char>(std::tolower(static_cast<unsigned char>(tail[t])));
  }
  if (tail != suffix) return payload;
  for (size_t p = 0; p < port.size(); p++) {
    if (port[p] < '0' || port[p] > '9') return payload;
  }

  size_t tok_index = 0;
  size_t pos = 0;
  size_t addr_begin = std::string::npos;
  size_t addr_end = std::string::npos;
  while (pos < value.size()) {
    while (pos < value.size() && value[pos] == ' ') pos++;
    if (pos >= value.size()) break;
    size_t start = pos;
    while (pos < value.size() && value[pos] != ' ') pos++;
    size_t end = pos;
    if (tok_index == 4) {
      addr_begin = start;
      addr_end = end;
      break;
    }
    tok_index++;
  }
  if (addr_begin == std::string::npos || addr_end == std::string::npos) {
    return payload;
  }

  std::string new_value = value.substr(0, addr_begin) + peer_ip +
                          value.substr(addr_end);
  return payload.substr(0, q1 + 1) + new_value + payload.substr(q2);
}

SignalingServer::SignalingServer()
  : listen_fd_(NetSocket::kInvalid),
    bound_port_(0),
    next_client_id_(1),
    net_inited_(false) {
  MpIceServer stun;
  stun.url = "stun:stun.l.google.com:19302";
  ice_servers_.push_back(stun);
}

SignalingServer::~SignalingServer() {
  Stop();
}

void
SignalingServer::SetIceServers(const std::vector<MpIceServer> &servers) {
  ice_servers_ = servers;
}

bool
SignalingServer::Start(uint16_t port, std::string *error) {
  Stop();
  if (!NetSocket::GlobalInit(error)) return false;
  net_inited_ = true;
  listen_fd_ = NetSocket::Listen(port, &bound_port_, error);
  if (listen_fd_ == NetSocket::kInvalid) {
    NetSocket::GlobalCleanup();
    net_inited_ = false;
    return false;
  }
  return true;
}

void
SignalingServer::Stop() {
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    NetSocket::Close(&it->second.fd);
  }
  clients_.clear();
  rooms_.clear();
  if (listen_fd_ != NetSocket::kInvalid) {
    NetSocket::Close(&listen_fd_);
  }
  bound_port_ = 0;
  if (net_inited_) {
    NetSocket::GlobalCleanup();
    net_inited_ = false;
  }
}

const MpLobbyState *
SignalingServer::GetRoomLobby(const std::string &room_id) const {
  std::map<std::string, Room>::const_iterator it = rooms_.find(room_id);
  if (it == rooms_.end()) return NULL;
  return &it->second.lobby;
}

SignalingServer::Room *
SignalingServer::GetRoom(const std::string &room_id) {
  std::map<std::string, Room>::iterator it = rooms_.find(room_id);
  if (it == rooms_.end()) return NULL;
  return &it->second;
}

SignalingServer::Room *
SignalingServer::GetRoomForClient(ClientConn *c) {
  if (c == nullptr || c->room_id.empty()) return NULL;
  return GetRoom(c->room_id);
}

void
SignalingServer::SendError(uint32_t client_id, const std::string &message) {
  SendToClient(client_id, MpProtocol::EncodeError(message));
}

std::string
SignalingServer::GenerateRoomId() {
  static const char *alphabet = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
  const size_t alphabet_size = 32;
  for (int tries = 0; tries < 1000; tries++) {
    std::string id;
    std::vector<uint8_t> rnd = WebSocket::RandomBytes(6);
    if (rnd.size() < 6) continue;
    for (int i = 0; i < 6; i++) {
      id.push_back(alphabet[rnd[i] % alphabet_size]);
    }
    if (rooms_.find(id) == rooms_.end()) return id;
  }
  /* Deterministic bounded fallback: guaranteed not to overwrite existing
      room. */
  for (uint32_t i = 0; i < 100000u; i++) {
    std::string id;
    uint32_t v = next_client_id_ + i;
    for (int j = 0; j < 6; j++) {
      id.push_back(alphabet[v % alphabet_size]);
      v /= static_cast<uint32_t>(alphabet_size);
    }
    if (rooms_.find(id) == rooms_.end()) return id;
  }
  return std::string();
}

void
SignalingServer::AcceptClients() {
  if (listen_fd_ == NetSocket::kInvalid) return;
  for (;;) {
    if (clients_.size() >= kMaxConnections) return;
    std::string err;
    SocketHandle fd = NetSocket::Accept(listen_fd_, &err);
    if (fd == NetSocket::kInvalid) {
      return;
    }
    ClientConn c;
    c.fd = fd;
    c.client_id = next_client_id_++;
    c.peer_ip = NetSocket::GetPeerAddress(fd);
    clients_[c.client_id] = c;
  }
}

void
SignalingServer::QueueToClient(ClientConn *c,
    const std::vector<uint8_t> &frame) {
  if (c == nullptr || c->fd == NetSocket::kInvalid) return;
  if (!c->ws_open) return;
  if (frame.empty() || frame.size() > kMaxFrame) {
    last_error_ = "protocol frame too large/invalid";
    Log::Warn["signaling-server"] << last_error_;
    return;
  }
  std::vector<uint8_t> ws = WebSocket::EncodeFrame(
      static_cast<uint8_t>(WebSocket::Opcode::Binary),
      &frame[0], frame.size(), /*mask=*/false);
  if (ws.empty() || ws.size() > kMaxOutbuf) {
    last_error_ = "websocket frame exceeds output cap";
    Log::Warn["signaling-server"] << last_error_;
    return;
  }
  if (c->outbuf.size() + ws.size() > kMaxOutbuf) {
    last_error_ = "client outbuf cap exceeded";
    Log::Warn["signaling-server"] << last_error_ << " client=" << c->client_id;
    NetSocket::Close(&c->fd);
    c->outbuf.clear();
    return;
  }
  c->outbuf.insert(c->outbuf.end(), ws.begin(), ws.end());
}

void
SignalingServer::SendToClient(uint32_t client_id,
                              const std::vector<uint8_t> &frame) {
  std::map<uint32_t, ClientConn>::iterator it = clients_.find(client_id);
  if (it == clients_.end()) return;
  QueueToClient(&it->second, frame);
}

void
SignalingServer::FlushClient(ClientConn *c) {
  if (c == nullptr || c->fd == NetSocket::kInvalid) return;
  while (!c->outbuf.empty()) {
    int n = NetSocket::SendSome(c->fd, c->outbuf.data(), c->outbuf.size());
    if (n > 0) {
      c->outbuf.erase(c->outbuf.begin(), c->outbuf.begin() + n);
      continue;
    }
    if (n == -1) break; /* would block */
    NetSocket::Close(&c->fd);
    c->outbuf.clear();
    return;
  }
}

void
SignalingServer::BroadcastToRoom(Room *room, const std::vector<uint8_t> &frame,
                                 uint32_t except_client_id) {
  if (room == nullptr) return;
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    if (it->second.room_id == room->id && it->first != except_client_id) {
      QueueToClient(&it->second, frame);
    }
  }
}

void
SignalingServer::BroadcastLobbyState(Room *room) {
  if (room == nullptr) return;
  BroadcastToRoom(room, MpProtocol::EncodeLobbyState(room->lobby));
}

void
SignalingServer::PromoteHostIfNeeded(Room *room) {
  if (room == nullptr || room->lobby.started) return;
  if (room->host_client_id != 0) {
    /* ensure host still in room */
    for (int i = 0; i < 4
        && i < static_cast<int>(room->lobby.slots.size()); i++) {
      const MpLobbySlot &s = room->lobby.slots[i];
      if (s.client_id == room->host_client_id &&
          s.controller == static_cast<uint8_t>(MpSlotController::Human)) {
        room->lobby.host_client_id = room->host_client_id;
        return;
      }
    }
    room->host_client_id = 0;
  }
  for (int i = 0; i < 4
      && i < static_cast<int>(room->lobby.slots.size()); i++) {
    const MpLobbySlot &s = room->lobby.slots[i];
    if (s.controller != static_cast<uint8_t>(MpSlotController::Human)) {
      continue;
    }
    if (s.client_id != 0) {
      std::map<uint32_t, ClientConn>::iterator it = clients_.find(s.client_id);
      if (it != clients_.end() && it->second.room_id == room->id) {
        room->host_client_id = s.client_id;
        room->lobby.host_client_id = room->host_client_id;
        return;
      }
    }
  }
  room->lobby.host_client_id = 0;
  room->host_client_id = 0;
}

void
SignalingServer::RemoveClientFromRoom(uint32_t client_id,
    bool /*disconnected*/) {
  std::map<uint32_t, ClientConn>::iterator cit = clients_.find(client_id);
  if (cit == clients_.end()) return;
  std::string room_id = cit->second.room_id;
  if (room_id.empty()) return;
  Room *room = GetRoom(room_id);
  cit->second.room_id.clear();
  cit->second.slot_index = -1;
  if (room == nullptr) return;

  bool was_host = (room->host_client_id == client_id);
  if (!room->lobby.started) {
    for (int i = 0; i < 4
        && i < static_cast<int>(room->lobby.slots.size()); i++) {
      MpLobbySlot &s = room->lobby.slots[i];
      if (s.client_id == client_id) {
        s.controller = static_cast<uint8_t>(MpSlotController::Open);
        s.client_id = 0;
        s.ready = 0;
        s.name.clear();
      }
    }
    if (was_host) {
      room->host_client_id = 0;
      room->lobby.host_client_id = 0;
    }
    PromoteHostIfNeeded(room);
    MpProtocol::RefreshLobbyCounts(&room->lobby);
    /* delete room if empty */
    bool any = false;
    for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
         it != clients_.end(); ++it) {
      if (it->second.room_id == room_id) { any = true; break; }
    }
    if (!any) {
      rooms_.erase(room_id);
      return;
    }
    BroadcastLobbyState(room);
    return;
  }

  /* Match started. */
  if (was_host) {
    std::vector<uint8_t> abort = MpProtocol::EncodeMatchAborted("host left");
    std::vector<uint32_t> others;
    for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
         it != clients_.end(); ++it) {
      if (it->second.room_id == room_id && it->first != client_id) {
        others.push_back(it->first);
      }
    }
    for (size_t i = 0; i < others.size(); i++) {
      SendToClient(others[i], abort);
      std::map<uint32_t, ClientConn>::iterator oit = clients_.find(others[i]);
      if (oit != clients_.end()) {
        oit->second.room_id.clear();
        oit->second.slot_index = -1;
      }
    }
    rooms_.erase(room_id);
    return;
  }

  /* Guest left mid-match: keep slot identity, notify others. */
  for (int i = 0; i < 4
      && i < static_cast<int>(room->lobby.slots.size()); i++) {
    MpLobbySlot &s = room->lobby.slots[i];
    if (s.client_id == client_id) {
      s.client_id = 0;
      s.ready = 0;
      /* keep team/controller/name */
    }
  }
  MpProtocol::RefreshLobbyCounts(&room->lobby);
  BroadcastToRoom(room, MpProtocol::EncodePeerLeft(client_id), client_id);

  bool any = false;
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    if (it->second.room_id == room_id) { any = true; break; }
  }
  if (!any) {
    rooms_.erase(room_id);
  }
}

void
SignalingServer::CloseClient(uint32_t client_id) {
  std::map<uint32_t, ClientConn>::iterator it = clients_.find(client_id);
  if (it == clients_.end()) return;
  NetSocket::Close(&it->second.fd);
  it->second.fd = NetSocket::kInvalid;
  /* Remove from room while entry still exists. */
  std::string room_id = it->second.room_id;
  if (!room_id.empty()) {
    RemoveClientFromRoom(client_id, true);
  }
  clients_.erase(client_id);
}

void
SignalingServer::HandleHello(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  std::string name;
  if (!MpProtocol::DecodeHello(payload, &name)) {
    SendError(c->client_id, "bad hello");
    NetSocket::Close(&c->fd);
    return;
  }
  if (c->hello_received) return;
  c->hello_received = true;
  c->name = name.substr(0, kMpMaxNameLen);

  SendToClient(c->client_id, MpProtocol::EncodeWelcome(c->client_id));
  SendToClient(c->client_id, MpProtocol::EncodeIceConfig(ice_servers_));
}

void
SignalingServer::HandleCreateRoom(ClientConn *c) {
  if (c == nullptr || !c->hello_received) {
    SendError(c->client_id, "hello required");
    return;
  }
  if (!c->room_id.empty()) {
    SendError(c->client_id, "already in room");
    return;
  }
  if (rooms_.size() >= kMaxRooms) {
    SendError(c->client_id, "server full");
    return;
  }

  Room room;
  room.id = GenerateRoomId();
  if (room.id.empty() || rooms_.find(room.id) != rooms_.end()) {
    SendError(c->client_id, "server full");
    return;
  }
  LobbyRules::InitLobbyDefaults(&room.lobby, room.id, false);
  room.host_client_id = c->client_id;
  room.lobby.host_client_id = c->client_id;
  /* host occupies slot 0 */
  MpLobbySlot &s = room.lobby.slots[0];
  s.controller = static_cast<uint8_t>(MpSlotController::Human);
  s.client_id = c->client_id;
  s.ready = 0;
  s.name = c->name;
  c->slot_index = 0;
  c->room_id = room.id;
  MpProtocol::RefreshLobbyCounts(&room.lobby);

  rooms_[room.id] = room;
  SendToClient(c->client_id,
      MpProtocol::EncodeLobbyState(rooms_[room.id].lobby));
}

void
SignalingServer::HandleJoinRoom(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  if (c == nullptr || !c->hello_received) {
    SendError(c->client_id, "hello required");
    return;
  }
  if (!c->room_id.empty()) {
    SendError(c->client_id, "already in room");
    return;
  }
  std::string room_id;
  if (!MpProtocol::DecodeJoinRoom(payload, &room_id)) {
    SendError(c->client_id, "bad room id");
    return;
  }
  room_id = to_upper_ascii(room_id);
  Room *room = GetRoom(room_id);
  if (room == nullptr) {
    SendError(c->client_id, "room not found");
    return;
  }
  if (room->lobby.started) {
    SendError(c->client_id, "match already started");
    return;
  }
  int slot = LobbyRules::FindOpenSlot(room->lobby);
  if (slot < 0) {
    SendError(c->client_id, "room full");
    return;
  }
  MpLobbySlot &s = room->lobby.slots[slot];
  s.controller = static_cast<uint8_t>(MpSlotController::Human);
  s.client_id = c->client_id;
  s.ready = 0;
  s.name = c->name;
  if (s.color > 3) s.color = static_cast<uint8_t>(slot % 4);
  if (s.team > 3) s.team = static_cast<uint8_t>(slot % 4);
  LobbyRules::EnsureUniqueColors(&room->lobby);
  MpProtocol::RefreshLobbyCounts(&room->lobby);
  c->slot_index = slot;
  c->room_id = room_id;
  SendToClient(c->client_id, MpProtocol::EncodeLobbyState(room->lobby));
  BroadcastLobbyState(room);
}

void
SignalingServer::HandleReady(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  bool ready = false;
  if (!MpProtocol::DecodeReady(payload, &ready)) {
    SendError(c->client_id, "bad ready");
    return;
  }
  Room *room = GetRoomForClient(c);
  if (room == nullptr || room->lobby.started) return;
  int slot = LobbyRules::SlotForClient(room->lobby, c->client_id);
  if (slot < 0) {
    /* fallback to stored index */
    slot = c->slot_index;
    if (slot < 0 || slot >= 4) return;
    if (room->lobby.slots[slot].client_id != c->client_id) return;
  }
  room->lobby.slots[slot].ready = ready ? 1 : 0;
  c->slot_index = slot;
  BroadcastLobbyState(room);
}

void
SignalingServer::HandleSignal(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  if (c == nullptr || !c->hello_received) {
    SendError(c ? c->client_id : 0, "hello required");
    return;
  }
  Room *room = GetRoomForClient(c);
  if (room == nullptr) {
    SendError(c->client_id, "not in room");
    return;
  }
  MpSignalMessage msg;
  if (!MpProtocol::DecodeSignal(payload, &msg)) {
    SendError(c->client_id, "bad signal");
    return;
  }
  /* Overwrite from_client_id with the authenticated sender. */
  msg.from_client_id = c->client_id;

  if (msg.to_client_id == 0 || msg.to_client_id == c->client_id) {
    SendError(c->client_id, "bad signal target");
    return;
  }

  std::map<uint32_t,
      ClientConn>::iterator dit = clients_.find(msg.to_client_id);
  if (dit == clients_.end() || dit->second.room_id != room->id) {
    SendError(c->client_id, "signal target not in room");
    return;
  }

  if (msg.kind == static_cast<uint8_t>(MpSignalKind::IceCandidate)) {
    msg.payload = RewriteIceCandidateForPeer(msg.payload, c->peer_ip);
  }

  SendToClient(msg.to_client_id, MpProtocol::EncodeSignal(msg));
}

void
SignalingServer::HandleLobbyControl(ClientConn *c, MpMsgType type,
                                    const std::vector<uint8_t> &payload) {
  if (c == nullptr) return;
  Room *room = GetRoomForClient(c);
  if (room == nullptr) {
    SendError(c->client_id, "not in room");
    return;
  }
  if (room->lobby.started) {
    SendError(c->client_id, "match already started");
    return;
  }
  bool is_host = (room->host_client_id != 0
      && c->client_id == room->host_client_id);
  if (!is_host) {
    /* only LobbySetColor for own slot is allowed below */
    if (type != MpMsgType::LobbySetColor) {
      SendError(c->client_id, "not lobby host");
      return;
    }
  }

  switch (type) {
    case MpMsgType::LobbySetSettings: {
      uint8_t map_size = 7, human_count = 2, ai_count = 0;
      if (!MpProtocol::DecodeLobbySetSettings(payload, &map_size, &human_count,
          &ai_count)) {
        SendError(c->client_id, "bad settings");
        return;
      }
      std::string err;
      if (!LobbyRules::ApplyLobbySettings(&room->lobby, map_size, human_count,
          ai_count, &err)) {
        SendError(c->client_id, err.empty() ? "bad settings" : err);
        return;
      }
      room->lobby.host_client_id = room->host_client_id;
      MpProtocol::RefreshLobbyCounts(&room->lobby);
      BroadcastLobbyState(room);
      return;
    }
    case MpMsgType::LobbySetTeam: {
      uint8_t slot = 0, team = 0;
      if (!MpProtocol::DecodeLobbySetTeam(payload, &slot, &team)) {
        SendError(c->client_id, "bad team");
        return;
      }
      std::string err;
      if (!LobbyRules::SetSlotTeam(&room->lobby, slot, team, &err)) {
        SendError(c->client_id, err.empty() ? "bad team" : err);
        return;
      }
      BroadcastLobbyState(room);
      return;
    }
    case MpMsgType::LobbySetAiFace: {
      uint8_t slot = 0, face = 0;
      if (!MpProtocol::DecodeLobbySetAiFace(payload, &slot, &face)) {
        SendError(c->client_id, "bad face");
        return;
      }
      std::string err;
      if (!LobbyRules::SetSlotAiFace(&room->lobby, slot, face, &err)) {
        SendError(c->client_id, err.empty() ? "bad face" : err);
        return;
      }
      BroadcastLobbyState(room);
      return;
    }
    case MpMsgType::LobbySetColor: {
      uint8_t slot = 0, color = 0;
      if (!MpProtocol::DecodeLobbySetColor(payload, &slot, &color)) {
        SendError(c->client_id, "bad color");
        return;
      }
      if (!is_host) {
        int my_slot = LobbyRules::SlotForClient(room->lobby, c->client_id);
        if (my_slot < 0 || static_cast<uint8_t>(my_slot) != slot) {
          SendError(c->client_id, "not your slot");
          return;
        }
      }
      std::string err;
      if (!LobbyRules::SetSlotColor(&room->lobby, slot, color, &err)) {
        SendError(c->client_id, err.empty() ? "bad color" : err);
        return;
      }
      BroadcastLobbyState(room);
      return;
    }
    case MpMsgType::LobbySetSlot: {
      uint8_t slot = 0, controller = 0, team = 0, ai_face = 0;
      if (!MpProtocol::DecodeLobbySetSlot(payload, &slot, &controller, &team,
          &ai_face)) {
        SendError(c->client_id, "bad slot");
        return;
      }
      std::string err;
      if (!LobbyRules::SetSlotController(&room->lobby, slot, controller,
          &err)) {
        SendError(c->client_id, err.empty() ? "bad slot" : err);
        return;
      }
      if (controller == static_cast<uint8_t>(MpSlotController::AI)) {
        std::string ignore;
        (void)LobbyRules::SetSlotTeam(&room->lobby, slot, team, &ignore);
        (void)LobbyRules::SetSlotAiFace(&room->lobby, slot, ai_face, &ignore);
      }
      MpProtocol::RefreshLobbyCounts(&room->lobby);
      BroadcastLobbyState(room);
      return;
    }
    case MpMsgType::LobbyStart: {
      if (!MpProtocol::DecodeLobbyStart(payload)) {
        SendError(c->client_id, "bad start");
        return;
      }
      std::string err;
      /* Validate using lobby rules; host_client_id must be set in lobby. */
      room->lobby.host_client_id = room->host_client_id;
      if (!LobbyRules::ValidateLobbyForStart(room->lobby, &err)) {
        SendError(c->client_id, err.empty() ? "start failed" : err);
        return;
      }
      room->lobby.started = 1;
      room->lobby.host_client_id = room->host_client_id;
      MpProtocol::RefreshLobbyCounts(&room->lobby);
      BroadcastLobbyState(room);
      /* Send MatchStart to each room member. */
      for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
           it != clients_.end(); ++it) {
        if (it->second.room_id != room->id) continue;
        int slot = it->second.slot_index;
        if (slot < 0) continue;
        int player_index = LobbyRules::PlayerIndexForSlot(room->lobby, slot);
        if (player_index < 0) continue;
        SendToClient(it->first, MpProtocol::EncodeMatchStart(
            static_cast<uint32_t>(player_index), room->lobby));
      }
      return;
    }
    default:
      SendError(c->client_id, "unexpected message");
      return;
  }
}

void
SignalingServer::HandleFrame(ClientConn *c, MpMsgType type,
                             const std::vector<uint8_t> &payload) {
  switch (type) {
    case MpMsgType::Hello:
      HandleHello(c, payload);
      break;
    case MpMsgType::CreateRoom:
      if (!MpProtocol::DecodeCreateRoom(payload)) {
        SendError(c->client_id, "bad create");
        return;
      }
      HandleCreateRoom(c);
      break;
    case MpMsgType::JoinRoom:
      HandleJoinRoom(c, payload);
      break;
    case MpMsgType::SetReady:
      HandleReady(c, payload);
      break;
    case MpMsgType::LobbySetSlot:
    case MpMsgType::LobbySetTeam:
    case MpMsgType::LobbySetAiFace:
    case MpMsgType::LobbyStart:
    case MpMsgType::LobbySetSettings:
    case MpMsgType::LobbySetColor:
      HandleLobbyControl(c, type, payload);
      break;
    case MpMsgType::Signal:
      HandleSignal(c, payload);
      break;
    case MpMsgType::Command:
    case MpMsgType::CommandResult:
    case MpMsgType::Snapshot:
    case MpMsgType::MatchStart:
    case MpMsgType::MatchAborted:
      SendError(c->client_id, "game messages not handled by signaling server");
      break;
    case MpMsgType::Welcome:
    case MpMsgType::LobbyState:
    case MpMsgType::Error:
    case MpMsgType::PeerLeft:
    case MpMsgType::IceConfig:
      SendError(c->client_id, "unexpected message");
      break;
    default:
      SendError(c->client_id, "unexpected message");
      break;
  }
}

void
SignalingServer::ReadClient(ClientConn *c) {
  if (c == nullptr || c->fd == NetSocket::kInvalid) return;
  uint8_t buf[4096];
  for (;;) {
    int n = NetSocket::RecvSome(c->fd, buf, sizeof(buf));
    if (n > 0) {
      if (c->inbuf.size()
          + static_cast<size_t>(n) > WebSocket::kMaxHandshakeBytes
              + kMaxInbuf) {
        NetSocket::Close(&c->fd);
        c->inbuf.clear();
        return;
      }
      c->inbuf.insert(c->inbuf.end(), buf, buf + n);
      continue;
    }
    if (n == 0) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      return;
    }
    if (n == -1) break; /* would block */
    NetSocket::Close(&c->fd);
    c->inbuf.clear();
    return;
  }

  if (!c->ws_open) {
    std::string sec_key;
    std::string hs_err;
    bool done = WebSocket::TryParseServerHandshake(&c->inbuf, &sec_key,
        &hs_err);
    if (!done) return; /* need more */
    if (sec_key.empty()) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      return;
    }
    std::string resp = WebSocket::MakeServerHandshakeResponse(sec_key);
    if (c->outbuf.size() + resp.size() > kMaxOutbuf) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      return;
    }
    c->outbuf.insert(c->outbuf.end(), resp.begin(), resp.end());
    c->ws_open = true;
  }

  /* Decode WS frames into app_inbuf. */
  for (;;) {
    WebSocket::DecodedMessage msg;
    std::vector<uint8_t> control;
    std::string ws_err;
    int r = c->ws_asm.Consume(&c->inbuf, /*expect_masked=*/true, &msg,
        &control, &ws_err);
    if (!control.empty()) {
      if (c->outbuf.size() + control.size() <= kMaxOutbuf) {
        c->outbuf.insert(c->outbuf.end(), control.begin(), control.end());
      } else {
        NetSocket::Close(&c->fd);
        c->inbuf.clear();
        return;
      }
    }
    if (r < 0) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      c->app_inbuf.clear();
      return;
    }
    if (r == 0) break;
    if (msg.is_control) {
      if (msg.opcode == static_cast<uint8_t>(WebSocket::Opcode::Close)) {
        NetSocket::Close(&c->fd);
        c->inbuf.clear();
        c->app_inbuf.clear();
        return;
      }
      continue;
    }
    if (msg.payload.size() > kMaxFrame
        || c->app_inbuf.size() + msg.payload.size() > kMaxInbuf) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      c->app_inbuf.clear();
      return;
    }
    c->app_inbuf.insert(c->app_inbuf.end(), msg.payload.begin(),
        msg.payload.end());
  }

  /* Decode MpProtocol frames from app_inbuf. */
  const size_t max_payload = (kMaxFrame > 12) ? (kMaxFrame - 12) : 0;
  for (;;) {
    MpMsgType type = MpMsgType::Hello;
    std::vector<uint8_t> payload;
    std::string err;
    bool got = MpProtocol::TryDecodeFrame(&c->app_inbuf, &type, &payload, &err,
        max_payload);
    if (!err.empty()) {
      SendError(c->client_id, err);
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      c->app_inbuf.clear();
      return;
    }
    if (!got) break;
    HandleFrame(c, type, payload);
    if (c->fd == NetSocket::kInvalid) return;
  }
}

void
SignalingServer::Poll(uint64_t /*now_ms*/) {
  if (listen_fd_ == NetSocket::kInvalid) return;
  AcceptClients();

  std::vector<uint32_t> ids;
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    ids.push_back(it->first);
  }

  for (size_t i = 0; i < ids.size(); i++) {
    std::map<uint32_t, ClientConn>::iterator it = clients_.find(ids[i]);
    if (it == clients_.end()) continue;
    ReadClient(&it->second);
    if (it->second.fd == NetSocket::kInvalid) {
      CloseClient(ids[i]);
    }
  }

  ids.clear();
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    ids.push_back(it->first);
  }
  for (size_t i = 0; i < ids.size(); i++) {
    std::map<uint32_t, ClientConn>::iterator it = clients_.find(ids[i]);
    if (it == clients_.end()) continue;
    FlushClient(&it->second);
    if (it->second.fd == NetSocket::kInvalid) {
      CloseClient(ids[i]);
    }
  }
}

}  // namespace freeserf
