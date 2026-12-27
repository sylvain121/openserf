/*
 * * multiplayer-client.cc - Multiplayer client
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
#include "src/multiplayer-client.h"

#include <sstream>
#ifdef __EMSCRIPTEN__
#include <emscripten/emscripten.h>
#endif

namespace freeserf {

static const size_t kMaxOutbuf = kMpMaxOutbuf;

#ifndef __EMSCRIPTEN__

MultiplayerClient::MultiplayerClient()
  : state_(State::Disconnected),
    client_id_(0),
    local_player_index_(0),
    match_started_(false),
    has_snapshot_(false),
    snapshot_seq_(0),
    has_ice_config_(false),
    fd_(NetSocket::kInvalid),
    net_inited_(false),
    ws_open_(false),
    ws_port_(0) {}

MultiplayerClient::~MultiplayerClient() {
  Close();
}

bool
MultiplayerClient::Connect(const std::string &host, uint16_t port,
                           const std::string &name, int timeout_ms,
                           std::string *error) {
  Close();
  if (!NetSocket::GlobalInit(error)) return false;
  net_inited_ = true;
  fd_ = NetSocket::Connect(host, port, timeout_ms, error);
  if (fd_ == NetSocket::kInvalid) {
    state_ = State::Error;
    last_error_ = error ? *error : "connect failed";
    NetSocket::GlobalCleanup();
    net_inited_ = false;
    return false;
  }
  name_ = name;
  ws_host_ = host;
  ws_port_ = port;
  ws_open_ = false;
  ws_asm_.Reset();
  ws_key_ = WebSocket::Base64Encode(WebSocket::RandomBytes(16));
  std::string req = WebSocket::MakeClientHandshakeRequest(ws_host_, ws_port_,
      "/", ws_key_);
  outbuf_.insert(outbuf_.end(), req.begin(), req.end());
  /* Queue Hello as app frame to be sent after WS handshake completes. */
  pending_app_frames_.push_back(MpProtocol::EncodeHello(name_));
  state_ = State::Connecting;
  Flush();
  return fd_ != NetSocket::kInvalid;
}

void
MultiplayerClient::Close() {
  if (fd_ != NetSocket::kInvalid) {
    NetSocket::Close(&fd_);
  }
  inbuf_.clear();
  app_inbuf_.clear();
  outbuf_.clear();
  pending_app_frames_.clear();
  ws_open_ = false;
  ws_key_.clear();
  ws_asm_.Reset();
  state_ = State::Disconnected;
  client_id_ = 0;
  local_player_index_ = 0;
  match_started_ = false;
  has_snapshot_ = false;
  snapshot_seq_ = 0;
  snapshot_text_.clear();
  lobby_ = MpLobbyState();
  command_results_.clear();
  signals_.clear();
  peers_left_.clear();
  match_aborted_.clear();
  ice_servers_.clear();
  has_ice_config_ = false;
  name_.clear();
  last_error_.clear();
  if (net_inited_) {
    NetSocket::GlobalCleanup();
    net_inited_ = false;
  }
}

bool
MultiplayerClient::IsConnected() const {
  return fd_ != NetSocket::kInvalid && state_ != State::Disconnected &&
         state_ != State::Error;
}

void
MultiplayerClient::QueueFrame(const std::vector<uint8_t> &frame) {
  if (fd_ == NetSocket::kInvalid) return;
  if (frame.empty() || frame.size() > kMpMaxFrame) {
    last_error_ = "frame too large/invalid";
    NetSocket::Close(&fd_);
    state_ = State::Error;
    outbuf_.clear();
    pending_app_frames_.clear();
    return;
  }
  if (!ws_open_) {
    size_t queued_bytes = 0;
    for (size_t i = 0; i < pending_app_frames_.size(); i++) {
      queued_bytes += pending_app_frames_[i].size();
    }
    if (pending_app_frames_.size() >= 64 ||
        queued_bytes + frame.size() > kMaxOutbuf) {
      last_error_ = "pending frame queue overflow";
      NetSocket::Close(&fd_);
      state_ = State::Error;
      outbuf_.clear();
      pending_app_frames_.clear();
      return;
    }
    pending_app_frames_.push_back(frame);
    return;
  }
  std::vector<uint8_t> ws = WebSocket::EncodeFrame(
      static_cast<uint8_t>(WebSocket::Opcode::Binary),
      &frame[0], frame.size(), /*mask=*/true);
  if (ws.empty() || ws.size() > kMaxOutbuf ||
      outbuf_.size() + ws.size() > kMaxOutbuf) {
    last_error_ = "outbuf overflow";
    NetSocket::Close(&fd_);
    state_ = State::Error;
    outbuf_.clear();
    pending_app_frames_.clear();
    return;
  }
  outbuf_.insert(outbuf_.end(), ws.begin(), ws.end());
}

void
MultiplayerClient::Flush() {
  if (fd_ == NetSocket::kInvalid) return;
  while (!outbuf_.empty()) {
    int n = NetSocket::SendSome(fd_, outbuf_.data(), outbuf_.size());
    if (n > 0) {
      outbuf_.erase(outbuf_.begin(), outbuf_.begin() + n);
      continue;
    }
    if (n == -1) break;
    last_error_ = "send failed";
    NetSocket::Close(&fd_);
    state_ = State::Error;
    outbuf_.clear();
    return;
  }
}

void
MultiplayerClient::Read() {
  if (fd_ == NetSocket::kInvalid) return;
  uint8_t buf[4096];
  for (;;) {
    int n = NetSocket::RecvSome(fd_, buf, sizeof(buf));
    if (n > 0) {
      if (inbuf_.size() + static_cast<size_t>(n) > WebSocket::kMaxHandshakeBytes
          + kMpMaxFrame + 128) {
        last_error_ = "inbuf overflow";
        NetSocket::Close(&fd_);
        state_ = State::Error;
        inbuf_.clear();
        return;
      }
      inbuf_.insert(inbuf_.end(), buf, buf + n);
      continue;
    }
    if (n == 0) {
      last_error_ = "server closed";
      NetSocket::Close(&fd_);
      state_ = State::Disconnected;
      inbuf_.clear();
      return;
    }
    if (n == -1) break;
    last_error_ = "recv failed";
    NetSocket::Close(&fd_);
    state_ = State::Error;
    inbuf_.clear();
    return;
  }

  if (!ws_open_) {
    std::string s(inbuf_.begin(), inbuf_.end());
    size_t header_end = s.find("\r\n\r\n");
    if (header_end == std::string::npos) {
      if (inbuf_.size() > WebSocket::kMaxHandshakeBytes) {
        last_error_ = "handshake too large";
        NetSocket::Close(&fd_);
        state_ = State::Error;
        inbuf_.clear();
      }
      return;
    }
    std::string resp = s.substr(0, header_end + 4);
    std::string err;
    if (!WebSocket::ParseClientHandshakeResponse(resp, ws_key_, &err)) {
      last_error_ = err.empty() ? "bad websocket handshake" : err;
      NetSocket::Close(&fd_);
      state_ = State::Error;
      inbuf_.clear();
      return;
    }
    inbuf_.erase(inbuf_.begin(),
        inbuf_.begin() + static_cast<std::ptrdiff_t>(header_end + 4));
    ws_open_ = true;
    /* Flush pending app frames as masked WS binary frames. */
    for (size_t i = 0; i < pending_app_frames_.size(); i++) {
      std::vector<uint8_t> &f = pending_app_frames_[i];
      std::vector<uint8_t> ws = WebSocket::EncodeFrame(
          static_cast<uint8_t>(WebSocket::Opcode::Binary),
          f.empty() ? NULL : &f[0], f.size(), /*mask=*/true);
      if (outbuf_.size() + ws.size() > kMaxOutbuf) {
        last_error_ = "outbuf overflow";
        NetSocket::Close(&fd_);
        state_ = State::Error;
        outbuf_.clear();
        return;
      }
      outbuf_.insert(outbuf_.end(), ws.begin(), ws.end());
    }
    pending_app_frames_.clear();
    state_ = State::HelloSent;
  }

  /* Decode WS frames into app_inbuf. */
  for (;;) {
    WebSocket::DecodedMessage msg;
    std::vector<uint8_t> control;
    std::string ws_err;
    int r = ws_asm_.Consume(&inbuf_, /*expect_masked=*/false, &msg, &control,
        &ws_err);
    if (!control.empty()) {
      if (outbuf_.size() + control.size() <= kMaxOutbuf) {
        outbuf_.insert(outbuf_.end(), control.begin(), control.end());
      } else {
        last_error_ = "outbuf overflow";
        NetSocket::Close(&fd_);
        state_ = State::Error;
        return;
      }
    }
    if (r < 0) {
      last_error_ = ws_err.empty() ? "websocket error" : ws_err;
      NetSocket::Close(&fd_);
      state_ = State::Error;
      inbuf_.clear();
      app_inbuf_.clear();
      return;
    }
    if (r == 0) break;
    if (msg.is_control) {
      if (msg.opcode == static_cast<uint8_t>(WebSocket::Opcode::Close)) {
        last_error_ = "server closed";
        NetSocket::Close(&fd_);
        state_ = State::Disconnected;
        inbuf_.clear();
        app_inbuf_.clear();
        return;
      }
      continue;
    }
    if (app_inbuf_.size() + msg.payload.size() > kMpMaxFrame + 64) {
      last_error_ = "message too large";
      NetSocket::Close(&fd_);
      state_ = State::Error;
      return;
    }
    app_inbuf_.insert(app_inbuf_.end(), msg.payload.begin(), msg.payload.end());
  }

  for (;;) {
    MpMsgType type = MpMsgType::Hello;
    std::vector<uint8_t> payload;
    std::string err;
    bool got = MpProtocol::TryDecodeFrame(&app_inbuf_, &type, &payload, &err);
    if (!err.empty()) {
      last_error_ = err;
      NetSocket::Close(&fd_);
      state_ = State::Error;
      inbuf_.clear();
      app_inbuf_.clear();
      return;
    }
    if (!got) break;
    HandleFrame(type, payload);
    if (fd_ == NetSocket::kInvalid) return;
  }
}

void
MultiplayerClient::Poll(uint64_t /*now_ms*/) {
  if (fd_ == NetSocket::kInvalid) return;
  Flush();
  if (fd_ == NetSocket::kInvalid) return;
  Read();
  if (fd_ == NetSocket::kInvalid) return;
  Flush();
}

#else  /* __EMSCRIPTEN__ */

struct MultiplayerClient::WsCtx {
  MultiplayerClient *owner;
  EMSCRIPTEN_WEBSOCKET_T ws;
  WsCtx() : owner(nullptr), ws(0) {}
};

static std::string MakeWsUrl(const std::string &host, uint16_t port) {
  // Accept explicit ws:// or wss:// URL prefix if provided.
  if (host.find("ws://") == 0 || host.find("wss://") == 0) {
    return host;
  }
  bool secure = false;
#ifdef __EMSCRIPTEN__
  // In browsers, use wss:// when page is served over HTTPS.
  secure = (EM_ASM_INT({
    if (typeof location !== 'undefined'
        && location.protocol === 'https:') return 1;
    return 0;
  }) != 0);
#endif
  std::string host_part = host;
  /* Bracket bare IPv6 literals (e.g. ::1). */
  if (!host_part.empty() && host_part[0] != '['
      && host_part.find(':') != std::string::npos) {
    host_part = "[" + host_part + "]";
  }
  std::ostringstream url;
  url << (secure ? "wss://" : "ws://") << host_part << ":" << port << "/";
  return url.str();
}

MultiplayerClient::MultiplayerClient()
  : state_(State::Disconnected),
    client_id_(0),
    local_player_index_(0),
    match_started_(false),
    has_snapshot_(false),
    snapshot_seq_(0),
    has_ice_config_(false),
    ws_ctx_(nullptr),
    ws_open_(false) {}

MultiplayerClient::~MultiplayerClient() {
  Close();
}

void
MultiplayerClient::DetachWs() {
  WsCtx *ctx = ws_ctx_;
  ws_ctx_ = nullptr;
  ws_open_ = false;
  if (ctx == nullptr) return;
  ctx->owner = nullptr;
  if (ctx->ws > 0) {
    emscripten_websocket_set_onopen_callback(ctx->ws, nullptr, nullptr);
    emscripten_websocket_set_onerror_callback(ctx->ws, nullptr, nullptr);
    emscripten_websocket_set_onclose_callback(ctx->ws, nullptr, nullptr);
    emscripten_websocket_set_onmessage_callback(ctx->ws, nullptr, nullptr);
    emscripten_websocket_close(ctx->ws, 1000, "close");
    emscripten_websocket_delete(ctx->ws);
    ctx->ws = 0;
  }
  delete ctx;
}

EM_BOOL
MultiplayerClient::OnOpen(int /*eventType*/,
    const EmscriptenWebSocketOpenEvent * /*e*/, void *userData) {
  WsCtx *ctx = static_cast<WsCtx*>(userData);
  MultiplayerClient *self = (ctx != nullptr) ? ctx->owner : nullptr;
  if (self == nullptr || ctx == nullptr) return EM_TRUE;
  self->ws_open_ = true;
  /* Send queued app frames (Hello first). Any failure tears down safely. */
  for (size_t i = 0; i < self->pending_app_frames_.size(); i++) {
    const std::vector<uint8_t> &f = self->pending_app_frames_[i];
    if (f.empty() || f.size() > kMpMaxFrame) {
      self->last_error_ = "frame too large/invalid";
      self->state_ = State::Error;
      self->ws_open_ = false;
      self->pending_app_frames_.clear();
      self->DetachWs();
      return EM_TRUE;
    }
    EMSCRIPTEN_RESULT r = emscripten_websocket_send_binary(
        ctx->ws, const_cast<uint8_t*>(&f[0]),
        static_cast<uint32_t>(f.size()));
    if (r != EMSCRIPTEN_RESULT_SUCCESS) {
      self->last_error_ = "websocket send failed";
      self->state_ = State::Error;
      self->ws_open_ = false;
      self->pending_app_frames_.clear();
      self->DetachWs();
      return EM_TRUE;
    }
  }
  self->pending_app_frames_.clear();
  self->state_ = State::HelloSent;
  return EM_TRUE;
}

EM_BOOL
MultiplayerClient::OnError(int /*eventType*/,
    const EmscriptenWebSocketErrorEvent * /*e*/, void *userData) {
  WsCtx *ctx = static_cast<WsCtx*>(userData);
  MultiplayerClient *self = (ctx != nullptr) ? ctx->owner : nullptr;
  if (self == nullptr || ctx == nullptr) return EM_TRUE;
  if (self->state_ != State::Error) {
    self->last_error_ = "websocket error";
  }
  self->state_ = State::Error;
  self->ws_open_ = false;
  self->DetachWs();
  return EM_TRUE;
}

EM_BOOL
MultiplayerClient::OnClose(int /*eventType*/,
    const EmscriptenWebSocketCloseEvent * /*e*/, void *userData) {
  WsCtx *ctx = static_cast<WsCtx*>(userData);
  MultiplayerClient *self = (ctx != nullptr) ? ctx->owner : nullptr;
  if (self == nullptr || ctx == nullptr) return EM_TRUE;
  if (self->state_ != State::Error) {
    self->last_error_ = "server closed";
    self->state_ = State::Disconnected;
  }
  self->ws_open_ = false;
  self->DetachWs();
  return EM_TRUE;
}

EM_BOOL
MultiplayerClient::OnMessage(int /*eventType*/,
    const EmscriptenWebSocketMessageEvent *e, void *userData) {
  WsCtx *ctx = static_cast<WsCtx*>(userData);
  MultiplayerClient *self = (ctx != nullptr) ? ctx->owner : nullptr;
  if (self == nullptr || ctx == nullptr || e == nullptr) return EM_TRUE;
  if (e->isText) return EM_TRUE; /* unexpected */
  if (e->numBytes == 0 || e->data == nullptr) return EM_TRUE;
  if (self->app_inbuf_.size() + e->numBytes > kMpMaxFrame + 64) {
    self->last_error_ = "message too large";
    self->state_ = State::Error;
    self->ws_open_ = false;
    self->DetachWs();
    return EM_TRUE;
  }
  self->app_inbuf_.insert(self->app_inbuf_.end(), e->data,
      e->data + e->numBytes);

  for (;;) {
    MpMsgType type = MpMsgType::Hello;
    std::vector<uint8_t> payload;
    std::string err;
    bool got = MpProtocol::TryDecodeFrame(&self->app_inbuf_, &type, &payload,
        &err);
    if (!err.empty()) {
      self->last_error_ = err;
      self->state_ = State::Error;
      self->ws_open_ = false;
      self->DetachWs();
      return EM_TRUE;
    }
    if (!got) break;
    self->HandleFrame(type, payload);
    if (self->ws_ctx_ == nullptr) return EM_TRUE; /* detached during handling */
  }
  return EM_TRUE;
}

bool
MultiplayerClient::Connect(const std::string &host, uint16_t port,
                           const std::string &name, int /*timeout_ms*/,
                           std::string *error) {
  Close();
  name_ = name;
  std::string url_s = MakeWsUrl(host, port);

  WsCtx *ctx = new WsCtx();
  ctx->owner = this;

  EmscriptenWebSocketCreateAttributes attr;
  emscripten_websocket_init_create_attributes(&attr);
  attr.url = url_s.c_str();
  attr.protocols = NULL;
  attr.createOnMainThread = EM_TRUE;

  ctx->ws = emscripten_websocket_new(&attr);
  if (ctx->ws <= 0) {
    delete ctx;
    ws_ctx_ = nullptr;
    last_error_ = "websocket create failed";
    state_ = State::Error;
    if (error) *error = last_error_;
    return false;
  }
  ws_ctx_ = ctx;
  ws_open_ = false;
  emscripten_websocket_set_onopen_callback(ctx->ws, ctx,
      &MultiplayerClient::OnOpen);
  emscripten_websocket_set_onerror_callback(ctx->ws, ctx,
      &MultiplayerClient::OnError);
  emscripten_websocket_set_onclose_callback(ctx->ws, ctx,
      &MultiplayerClient::OnClose);
  emscripten_websocket_set_onmessage_callback(ctx->ws, ctx,
      &MultiplayerClient::OnMessage);

  /* Queue Hello; will be sent on open. */
  pending_app_frames_.push_back(MpProtocol::EncodeHello(name_));
  state_ = State::Connecting;
  last_error_.clear();
  return true;
}

void
MultiplayerClient::Close() {
  DetachWs();
  app_inbuf_.clear();
  pending_app_frames_.clear();
  state_ = State::Disconnected;
  client_id_ = 0;
  local_player_index_ = 0;
  match_started_ = false;
  has_snapshot_ = false;
  snapshot_seq_ = 0;
  snapshot_text_.clear();
  lobby_ = MpLobbyState();
  command_results_.clear();
  signals_.clear();
  peers_left_.clear();
  match_aborted_.clear();
  ice_servers_.clear();
  has_ice_config_ = false;
  name_.clear();
  last_error_.clear();
}

bool
MultiplayerClient::IsConnected() const {
  return ws_ctx_ != nullptr && ws_open_ && state_ != State::Disconnected
      && state_ != State::Error;
}

void
MultiplayerClient::QueueFrame(const std::vector<uint8_t> &frame) {
  WsCtx *ctx = ws_ctx_;
  if (ctx == nullptr || ctx->ws <= 0) return;
  if (frame.empty() || frame.size() > kMpMaxFrame) {
    last_error_ = "frame too large/invalid";
    state_ = State::Error;
    ws_open_ = false;
    pending_app_frames_.clear();
    DetachWs();
    return;
  }
  if (!ws_open_) {
    size_t queued_bytes = 0;
    for (size_t i = 0; i < pending_app_frames_.size(); i++) {
      queued_bytes += pending_app_frames_[i].size();
    }
    if (pending_app_frames_.size() >= 64 ||
        queued_bytes + frame.size() > kMaxOutbuf) {
      last_error_ = "pending frame queue overflow";
      state_ = State::Error;
      ws_open_ = false;
      pending_app_frames_.clear();
      DetachWs();
      return;
    }
    pending_app_frames_.push_back(frame);
    return;
  }
  EMSCRIPTEN_RESULT r = emscripten_websocket_send_binary(
      ctx->ws, const_cast<uint8_t*>(&frame[0]),
      static_cast<uint32_t>(frame.size()));
  if (r != EMSCRIPTEN_RESULT_SUCCESS) {
    last_error_ = "websocket send failed";
    state_ = State::Error;
    ws_open_ = false;
    DetachWs();
  }
}

void
MultiplayerClient::Flush() {
  /* no-op: browser websocket sends immediately */
}

void
MultiplayerClient::Poll(uint64_t /*now_ms*/) {
  /* no-op: callbacks deliver messages */
}

#endif /* __EMSCRIPTEN__ */

void
MultiplayerClient::FeedRemoteFrame(MpMsgType type,
                                   const std::vector<uint8_t> &payload) {
  HandleFrame(type, payload);
}

void
MultiplayerClient::HandleFrame(MpMsgType type,
                               const std::vector<uint8_t> &payload) {
  switch (type) {
    case MpMsgType::Welcome: {
      uint32_t cid = 0;
      if (MpProtocol::DecodeWelcome(payload, &cid)) {
        client_id_ = cid;
        state_ = State::ReadyLobby;
      }
      break;
    }
    case MpMsgType::LobbyState: {
      MpLobbyState st;
      if (MpProtocol::DecodeLobbyState(payload, &st)) {
        lobby_ = st;
      }
      break;
    }
    case MpMsgType::MatchStart: {
      uint32_t idx = 0;
      MpLobbyState st;
      if (MpProtocol::DecodeMatchStart(payload, &idx, &st)) {
        local_player_index_ = idx;
        lobby_ = st;
        match_started_ = true;
        state_ = State::InMatch;
      }
      break;
    }
    case MpMsgType::Snapshot: {
      uint32_t seq = 0;
      std::string text;
      if (MpProtocol::DecodeSnapshot(payload, &seq, &text)) {
        snapshot_seq_ = seq;
        snapshot_text_ = text;
        has_snapshot_ = true;
      }
      break;
    }
    case MpMsgType::CommandResult: {
      MpCommandResult r;
      if (MpProtocol::DecodeCommandResult(payload, &r)) {
        command_results_.push_back(r);
      }
      break;
    }
    case MpMsgType::Error: {
      std::string msg;
      if (MpProtocol::DecodeError(payload, &msg)) {
        last_error_ = msg;
      }
      break;
    }
    case MpMsgType::Signal: {
      MpSignalMessage msg;
      if (MpProtocol::DecodeSignal(payload, &msg)) {
        signals_.push_back(msg);
      }
      break;
    }
    case MpMsgType::PeerLeft: {
      uint32_t cid = 0;
      if (MpProtocol::DecodePeerLeft(payload, &cid)) {
        peers_left_.push_back(cid);
      }
      break;
    }
    case MpMsgType::MatchAborted: {
      std::string reason;
      if (MpProtocol::DecodeMatchAborted(payload, &reason)) {
        match_aborted_.push_back(reason);
      }
      break;
    }
    case MpMsgType::IceConfig: {
      std::vector<MpIceServer> servers;
      if (MpProtocol::DecodeIceConfig(payload, &servers)) {
        ice_servers_ = servers;
        has_ice_config_ = true;
      }
      break;
    }
    default:
      break;
  }
}

bool
MultiplayerClient::CanQueue() const {
#ifndef __EMSCRIPTEN__
  return fd_ != NetSocket::kInvalid && state_ != State::Disconnected &&
         state_ != State::Error;
#else
  return ws_ctx_ != nullptr && state_ != State::Disconnected &&
         state_ != State::Error;
#endif
}

bool
MultiplayerClient::SendReady(bool ready) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeReady(ready));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendCommand(const MpPlayerCommand &cmd) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeCommand(cmd));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbySetSlot(uint8_t slot, uint8_t controller,
                                    uint8_t team, uint8_t ai_face) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbySetSlot(slot, controller, team, ai_face));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbySetTeam(uint8_t slot, uint8_t team) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbySetTeam(slot, team));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbySetAiFace(uint8_t slot, uint8_t face) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbySetAiFace(slot, face));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbyStart() {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbyStart());
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendCreateRoom() {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeCreateRoom());
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendJoinRoom(const std::string &room_id) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeJoinRoom(room_id));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbySetSettings(uint8_t map_size, uint8_t human_count,
    uint8_t ai_count) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbySetSettings(map_size, human_count,
      ai_count));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::SendLobbySetColor(uint8_t slot, uint8_t color) {
  if (!CanQueue()) return false;
  QueueFrame(MpProtocol::EncodeLobbySetColor(slot, color));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::TakeLatestSnapshot(uint32_t *seq, std::string *text) {
  if (!has_snapshot_) return false;
  if (seq) *seq = snapshot_seq_;
  if (text) *text = snapshot_text_;
  has_snapshot_ = false;
  return true;
}

bool
MultiplayerClient::PopCommandResult(MpCommandResult *result) {
  if (command_results_.empty()) return false;
  *result = command_results_.front();
  command_results_.pop_front();
  return true;
}

bool
MultiplayerClient::SendSignal(uint32_t to_client_id, MpSignalKind kind,
                              const std::string &payload) {
  if (!CanQueue()) return false;
  if (payload.size() > kMpMaxSignalPayload) return false;
  MpSignalMessage msg;
  msg.from_client_id = client_id_;
  msg.to_client_id = to_client_id;
  msg.kind = static_cast<uint8_t>(kind);
  msg.payload = payload;
  QueueFrame(MpProtocol::EncodeSignal(msg));
  Flush();
  return CanQueue();
}

bool
MultiplayerClient::PopSignal(MpSignalMessage *out) {
  if (out == nullptr || signals_.empty()) return false;
  *out = signals_.front();
  signals_.pop_front();
  return true;
}

bool
MultiplayerClient::PopPeerLeft(uint32_t *client_id) {
  if (client_id == nullptr || peers_left_.empty()) return false;
  *client_id = peers_left_.front();
  peers_left_.pop_front();
  return true;
}

bool
MultiplayerClient::PopMatchAborted(std::string *reason) {
  if (reason == nullptr || match_aborted_.empty()) return false;
  *reason = match_aborted_.front();
  match_aborted_.pop_front();
  return true;
}

}  // namespace freeserf
