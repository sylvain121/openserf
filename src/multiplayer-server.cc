/*
 * * multiplayer-server.cc - Local multiplayer host server (WebSocket)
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
#include "src/multiplayer-server.h"

#include <algorithm>
#include <sstream>

#include "src/log.h"
#include "src/multiplayer-match.h"

namespace freeserf {

static const size_t kMaxOutbuf = kMpMaxOutbuf;

MultiplayerServer::MultiplayerServer()
  : listen_fd_(NetSocket::kInvalid),
    bound_port_(0),
    next_client_id_(1),
    net_inited_(false) {
  LobbyRules::InitLobbyDefaults(&lobby_, "LOCAL", true);
}

MultiplayerServer::~MultiplayerServer() {
  Stop();
}

bool
MultiplayerServer::Start(uint16_t port, std::string *error) {
  Stop();
  LobbyRules::InitLobbyDefaults(&lobby_, "LOCAL", true);
  host_session_ = HostSession();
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
MultiplayerServer::Stop() {
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    NetSocket::Close(&it->second.fd);
  }
  clients_.clear();
  if (listen_fd_ != NetSocket::kInvalid) {
    NetSocket::Close(&listen_fd_);
  }
  bound_port_ = 0;
  if (net_inited_) {
    NetSocket::GlobalCleanup();
    net_inited_ = false;
  }
}

void
MultiplayerServer::SetHostName(const std::string &name) {
  if (lobby_.slots.empty()) return;
  lobby_.slots[0].name = name.substr(0, kMpMaxNameLen);
}

static void preserve_local_host_slot(MpLobbyState *lobby) {
  if (lobby == nullptr || lobby->slots.empty()) return;
  MpLobbySlot &s = lobby->slots[0];
  s.controller = static_cast<uint8_t>(MpSlotController::Human);
  s.client_id = 0;
  if (s.name.empty()) s.name = "Host";
  s.ready = 1;
}

bool
MultiplayerServer::SetLobbySettings(int map_size, int human_count, int ai_count,
                                    std::string *error) {
  if (!LobbyRules::ApplyLobbySettings(&lobby_, map_size, human_count, ai_count,
      error)) {
    return false;
  }
  preserve_local_host_slot(&lobby_);
  MpProtocol::RefreshLobbyCounts(&lobby_);
  BroadcastLobbyState();
  return true;
}

bool
MultiplayerServer::SetSlotController(int slot, MpSlotController controller,
                                     std::string *error) {
  if (!LobbyRules::SetSlotController(&lobby_, slot,
                                     static_cast<int>(controller), error)) {
    return false;
  }
  preserve_local_host_slot(&lobby_);
  MpProtocol::RefreshLobbyCounts(&lobby_);
  BroadcastLobbyState();
  return true;
}

bool
MultiplayerServer::SetSlotTeam(int slot, int team, std::string *error) {
  if (!LobbyRules::SetSlotTeam(&lobby_, slot, team, error)) return false;
  BroadcastLobbyState();
  return true;
}

bool
MultiplayerServer::SetSlotAiFace(int slot, int face, std::string *error) {
  if (!LobbyRules::SetSlotAiFace(&lobby_, slot, face, error)) return false;
  BroadcastLobbyState();
  return true;
}

bool
MultiplayerServer::SetSlotColor(int slot, int color, std::string *error) {
  if (!LobbyRules::SetSlotColor(&lobby_, slot, color, error)) return false;
  BroadcastLobbyState();
  return true;
}

void
MultiplayerServer::AcceptClients() {
  if (listen_fd_ == NetSocket::kInvalid) return;
  for (;;) {
    std::string err;
    SocketHandle fd = NetSocket::Accept(listen_fd_, &err);
    if (fd == NetSocket::kInvalid) {
      return;
    }
    ClientConn c;
    c.fd = fd;
    c.client_id = next_client_id_++;
    clients_[c.client_id] = c;
  }
}

void
MultiplayerServer::QueueToClient(ClientConn *c,
    const std::vector<uint8_t> &frame) {
  if (c == nullptr || c->fd == NetSocket::kInvalid) return;
  if (!c->ws_open) return;
  if (frame.empty() || frame.size() > kMpMaxFrame) {
    last_error_ = "protocol frame too large/invalid";
    Log::Error["multiplayer-server"] << last_error_;
    return;
  }
  std::vector<uint8_t> ws = WebSocket::EncodeFrame(
      static_cast<uint8_t>(WebSocket::Opcode::Binary),
      &frame[0], frame.size(), /*mask=*/false);
  if (ws.empty() || ws.size() > kMaxOutbuf) {
    last_error_ = "websocket frame exceeds output cap";
    Log::Error["multiplayer-server"] << last_error_;
    return;
  }
  if (c->outbuf.size() + ws.size() > kMaxOutbuf) {
    /* Bounded backpressure: drop this client rather than grow unbounded. */
    last_error_ = "client outbuf cap exceeded";
    Log::Warn["multiplayer-server"] << last_error_ << " client="
        << c->client_id;
    NetSocket::Close(&c->fd);
    c->outbuf.clear();
    return;
  }
  c->outbuf.insert(c->outbuf.end(), ws.begin(), ws.end());
}

void
MultiplayerServer::SendToClient(uint32_t client_id,
                                const std::vector<uint8_t> &frame) {
  std::map<uint32_t, ClientConn>::iterator it = clients_.find(client_id);
  if (it == clients_.end()) return;
  QueueToClient(&it->second, frame);
}

void
MultiplayerServer::BroadcastFrame(const std::vector<uint8_t> &frame) {
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    QueueToClient(&it->second, frame);
  }
}

void
MultiplayerServer::FlushClient(ClientConn *c) {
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
MultiplayerServer::BroadcastLobbyState() {
  BroadcastFrame(MpProtocol::EncodeLobbyState(lobby_));
}

void
MultiplayerServer::CloseClient(uint32_t client_id,
    const std::string & /*reason*/) {
  std::map<uint32_t, ClientConn>::iterator it = clients_.find(client_id);
  if (it == clients_.end()) return;
  NetSocket::Close(&it->second.fd);
  int slot = it->second.slot_index;
  clients_.erase(it);
  if (slot >= 0 && slot < 4) {
    MpLobbySlot &s = lobby_.slots[slot];
    if (s.client_id == client_id) {
      if (host_session_.IsStarted()) {
        s.client_id = 0;
        s.ready = 0;
      } else {
        s.controller = static_cast<uint8_t>(MpSlotController::Open);
        s.client_id = 0;
        s.ready = 0;
        s.name.clear();
        MpProtocol::RefreshLobbyCounts(&lobby_);
        BroadcastLobbyState();
      }
    }
  }
}

void
MultiplayerServer::HandleHello(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  std::string name;
  if (!MpProtocol::DecodeHello(payload, &name)) {
    SendToClient(c->client_id, MpProtocol::EncodeError("bad hello"));
    NetSocket::Close(&c->fd);
    return;
  }
  if (c->hello_received) return;
  c->hello_received = true;
  c->name = name.substr(0, kMpMaxNameLen);

  /* Always send welcome. */
  SendToClient(c->client_id, MpProtocol::EncodeWelcome(c->client_id));

  if (host_session_.IsStarted() || lobby_.started) {
    SendToClient(c->client_id,
        MpProtocol::EncodeError("match already started"));
    NetSocket::Close(&c->fd);
    return;
  }

  if (c->slot_index < 0) {
    int slot = LobbyRules::FindOpenSlot(lobby_);
    if (slot < 0) {
      SendToClient(c->client_id, MpProtocol::EncodeError("no open slot"));
      NetSocket::Close(&c->fd);
      return;
    }
    c->slot_index = slot;
    MpLobbySlot &s = lobby_.slots[slot];
    s.controller = static_cast<uint8_t>(MpSlotController::Human);
    s.client_id = c->client_id;
    s.ready = 0;
    s.name = c->name;
    if (s.color > 3) s.color = static_cast<uint8_t>(slot % 4);
    if (s.team > 3) s.team = static_cast<uint8_t>(slot % 4);
    LobbyRules::EnsureUniqueColors(&lobby_);
    MpProtocol::RefreshLobbyCounts(&lobby_);
  }
  SendToClient(c->client_id, MpProtocol::EncodeLobbyState(lobby_));
  BroadcastLobbyState();
}

void
MultiplayerServer::HandleReady(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  bool ready = false;
  if (!MpProtocol::DecodeReady(payload, &ready)) return;
  if (host_session_.IsStarted() || lobby_.started) {
    SendToClient(c->client_id,
                 MpProtocol::EncodeError("match already started"));
    return;
  }
  int slot = LobbyRules::SlotForClient(lobby_, c->client_id);
  if (slot < 0) return;
  lobby_.slots[slot].ready = ready ? 1 : 0;
  BroadcastLobbyState();
}

void
MultiplayerServer::RouteOutgoing(const std::vector<HostSession::OutgoingFrame>
    &out) {
  for (size_t i = 0; i < out.size(); i++) {
    const HostSession::OutgoingFrame &f = out[i];
    if (f.slot == HostSession::kBroadcastSlot) {
      for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
           it != clients_.end(); ++it) {
        if (it->second.slot_index >= 0) {
          QueueToClient(&it->second, f.frame);
        }
      }
    } else {
      for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
           it != clients_.end(); ++it) {
        if (it->second.slot_index == static_cast<int>(f.slot)) {
          QueueToClient(&it->second, f.frame);
        }
      }
    }
  }
}

void
MultiplayerServer::HandleCommand(ClientConn *c,
    const std::vector<uint8_t> &payload) {
  MpPlayerCommand cmd;
  if (!MpProtocol::DecodeCommand(payload, &cmd)) {
    MpCommandResult bad;
    bad.request_id = 0;
    bad.ok = 0;
    bad.reason = 100;
    SendToClient(c->client_id, MpProtocol::EncodeCommandResult(bad));
    return;
  }

  int slot = LobbyRules::SlotForClient(lobby_, c->client_id);
  if (slot < 0 || !host_session_.IsStarted()) {
    MpCommandResult res;
    res.request_id = cmd.request_id;
    res.ok = 0;
    res.reason = 101;
    SendToClient(c->client_id, MpProtocol::EncodeCommandResult(res));
    return;
  }

  std::vector<HostSession::OutgoingFrame> out;
  host_session_.HandlePeerFrame(static_cast<uint32_t>(slot), MpMsgType::Command,
                                payload, 0, &out);
  RouteOutgoing(out);
}

void
MultiplayerServer::HandleLobbyControl(ClientConn *c, MpMsgType type,
                                      const std::vector<uint8_t> &payload) {
  if (c == nullptr) return;
  if (host_session_.IsStarted() || lobby_.started) {
    SendToClient(c->client_id,
                 MpProtocol::EncodeError("match already started"));
    return;
  }
  if (type == MpMsgType::LobbySetColor) {
    uint8_t slot = 0, color = 0;
    if (!MpProtocol::DecodeLobbySetColor(payload, &slot, &color)) {
      SendToClient(c->client_id, MpProtocol::EncodeError("bad color"));
      return;
    }
    int my_slot = LobbyRules::SlotForClient(lobby_, c->client_id);
    if (my_slot < 0 || static_cast<uint8_t>(my_slot) != slot) {
      SendToClient(c->client_id, MpProtocol::EncodeError("not your slot"));
      return;
    }
    std::string err;
    if (!LobbyRules::SetSlotColor(&lobby_, slot, color, &err)) {
      SendToClient(c->client_id,
                   MpProtocol::EncodeError(err.empty() ? "bad color" : err));
      return;
    }
    MpProtocol::RefreshLobbyCounts(&lobby_);
    BroadcastLobbyState();
    return;
  }
  SendToClient(c->client_id, MpProtocol::EncodeError("not lobby host"));
}

void
MultiplayerServer::HandleFrame(ClientConn *c, MpMsgType type,
                               const std::vector<uint8_t> &payload) {
  switch (type) {
    case MpMsgType::Hello:
      HandleHello(c, payload);
      break;
    case MpMsgType::SetReady:
      HandleReady(c, payload);
      break;
    case MpMsgType::Command:
      HandleCommand(c, payload);
      break;
    case MpMsgType::CreateRoom:
    case MpMsgType::JoinRoom:
      SendToClient(c->client_id,
          MpProtocol::EncodeError("not dedicated server"));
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
    case MpMsgType::PeerLeft:
    case MpMsgType::MatchAborted:
    case MpMsgType::IceConfig:
      SendToClient(c->client_id, MpProtocol::EncodeError("unexpected message"));
      break;
    default:
      SendToClient(c->client_id, MpProtocol::EncodeError("unexpected message"));
      break;
  }
}

void
MultiplayerServer::ReadClient(ClientConn *c) {
  if (c == nullptr || c->fd == NetSocket::kInvalid) return;
  uint8_t buf[4096];
  for (;;) {
    int n = NetSocket::RecvSome(c->fd, buf, sizeof(buf));
    if (n > 0) {
      if (c->inbuf.size()
          + static_cast<size_t>(n) > WebSocket::kMaxHandshakeBytes + kMpMaxFrame
              + 128) {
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
    if (c->app_inbuf.size() + msg.payload.size() > kMpMaxFrame + 64) {
      NetSocket::Close(&c->fd);
      c->inbuf.clear();
      c->app_inbuf.clear();
      return;
    }
    c->app_inbuf.insert(c->app_inbuf.end(), msg.payload.begin(),
        msg.payload.end());
  }

  /* Decode MpProtocol frames from app_inbuf. */
  for (;;) {
    MpMsgType type = MpMsgType::Hello;
    std::vector<uint8_t> payload;
    std::string err;
    bool got = MpProtocol::TryDecodeFrame(&c->app_inbuf, &type, &payload, &err);
    if (!err.empty()) {
      SendToClient(c->client_id, MpProtocol::EncodeError(err));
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

bool
MultiplayerServer::StartMatch(PGame game, std::string *error) {
  if (!game) {
    if (error) *error = "no game";
    return false;
  }
  std::string err;
  if (!LobbyRules::ValidateLobbyForStart(lobby_, &err)) {
    if (error) *error = err;
    return false;
  }
  if (!host_session_.Start(game, lobby_, &err)) {
    if (error) *error = err;
    return false;
  }
  lobby_.started = 1;
  BroadcastLobbyState();

  /* Send MatchStart to each remote client. */
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    int slot = it->second.slot_index;
    if (slot < 0) continue;
    int player_index = LobbyRules::PlayerIndexForSlot(lobby_, slot);
    if (player_index < 0) continue;
    SendToClient(it->first, MpProtocol::EncodeMatchStart(
        static_cast<uint32_t>(player_index), lobby_));
  }

  std::vector<HostSession::OutgoingFrame> out;
  host_session_.Poll(0, &out, true);
  RouteOutgoing(out);
  for (std::map<uint32_t, ClientConn>::iterator it = clients_.begin();
       it != clients_.end(); ++it) {
    FlushClient(&it->second);
  }
  return true;
}

bool
MultiplayerServer::StartMatchFromLobby(std::string *error) {
  PGame game;
  std::string err;
  if (!CreateMatchGame(lobby_, &game, &err)) {
    if (error) *error = err;
    return false;
  }
  return StartMatch(game, error);
}

void
MultiplayerServer::Poll(PGame /*game*/, uint64_t now_ms) {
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
      CloseClient(ids[i], "closed");
    }
  }

  std::vector<HostSession::OutgoingFrame> out;
  host_session_.Poll(now_ms, &out, false);
  RouteOutgoing(out);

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
      CloseClient(ids[i], "flush failed");
    }
  }
}

}  // namespace freeserf
