/*
 * * multiplayer-protocol.cc - Multiplayer wire protocol and command schema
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
#include "src/multiplayer-protocol.h"

#include <cstring>
#include <sstream>

#include "src/building.h"
#include "src/inventory.h"
#include "src/player.h"

namespace freeserf {

void MpBufferWriter::u8(uint8_t v) { buf.push_back(v); }

void MpBufferWriter::u16(uint16_t v) {
  buf.push_back(static_cast<uint8_t>(v & 0xff));
  buf.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}

void MpBufferWriter::u32(uint32_t v) {
  for (int i = 0; i < 4; i++) {
    buf.push_back(static_cast<uint8_t>((v >> (8 * i)) & 0xff));
  }
}

void MpBufferWriter::i32(int32_t v) {
  u32(static_cast<uint32_t>(v));
}

void MpBufferWriter::str(const std::string &s) {
  uint32_t n = static_cast<uint32_t>(s.size());
  u32(n);
  buf.insert(buf.end(), s.begin(), s.end());
}

void MpBufferWriter::bytes(const std::vector<uint8_t> &b) {
  u32(static_cast<uint32_t>(b.size()));
  buf.insert(buf.end(), b.begin(), b.end());
}

MpBufferReader::MpBufferReader(const uint8_t *data_, size_t size_)
  : data(data_), size(size_), pos(0), ok(true) {}

bool MpBufferReader::remaining(size_t n) const {
  return ok && (pos + n <= size);
}

uint8_t MpBufferReader::u8() {
  if (!remaining(1)) { ok = false; return 0; }
  return data[pos++];
}

uint16_t MpBufferReader::u16() {
  if (!remaining(2)) { ok = false; return 0; }
  uint16_t v = static_cast<uint16_t>(data[pos]) |
               (static_cast<uint16_t>(data[pos + 1]) << 8);
  pos += 2;
  return v;
}

uint32_t MpBufferReader::u32() {
  if (!remaining(4)) { ok = false; return 0; }
  uint32_t v = 0;
  for (int i = 0; i < 4; i++) {
    v |= static_cast<uint32_t>(data[pos + i]) << (8 * i);
  }
  pos += 4;
  return v;
}

int32_t MpBufferReader::i32() {
  return static_cast<int32_t>(u32());
}

std::string MpBufferReader::str(size_t max_len) {
  uint32_t n = u32();
  if (!ok || n > max_len || !remaining(n)) {
    ok = false;
    return std::string();
  }
  std::string s(reinterpret_cast<const char*>(data + pos),
                reinterpret_cast<const char*>(data + pos + n));
  pos += n;
  return s;
}

std::vector<uint8_t> MpBufferReader::bytes(size_t max_len) {
  uint32_t n = u32();
  if (!ok || n > max_len || !remaining(n)) {
    ok = false;
    return std::vector<uint8_t>();
  }
  std::vector<uint8_t> b(data + pos, data + pos + n);
  pos += n;
  return b;
}

std::vector<uint8_t>
MpProtocol::EncodeFrame(MpMsgType type, const std::vector<uint8_t> &payload) {
  MpBufferWriter w;
  w.u32(kMpMagic);
  w.u16(kMpVersion);
  w.u16(static_cast<uint16_t>(type));
  w.u32(static_cast<uint32_t>(payload.size()));
  w.buf.insert(w.buf.end(), payload.begin(), payload.end());
  return w.buf;
}

bool
MpProtocol::TryDecodeFrame(std::vector<uint8_t> *inbuf,
                           MpMsgType *type,
                           std::vector<uint8_t> *payload,
                           std::string *error,
                           size_t max_payload) {
  if (inbuf == nullptr || type == nullptr || payload == nullptr) {
    if (error) *error = "invalid arguments";
    return false;
  }
  const size_t header_size = 12; /* magic+ver+type+len */
  if (inbuf->size() < header_size) {
    return false;
  }
  MpBufferReader r(inbuf->data(), inbuf->size());
  uint32_t magic = r.u32();
  uint16_t ver = r.u16();
  uint16_t mtype = r.u16();
  uint32_t len = r.u32();
  if (!r.ok) {
    return false;
  }
  if (magic != kMpMagic) {
    if (error) *error = "bad magic";
    inbuf->clear();
    return false;
  }
  if (ver != kMpVersion) {
    if (error) *error = "unsupported protocol version";
    inbuf->clear();
    return false;
  }
  if (len > max_payload) {
    if (error) *error = "frame too large";
    inbuf->clear();
    return false;
  }
  if (inbuf->size() < header_size + len) {
    return false;
  }
  *type = static_cast<MpMsgType>(mtype);
  payload->assign(inbuf->begin() + header_size,
                  inbuf->begin() + header_size + len);
  inbuf->erase(inbuf->begin(), inbuf->begin() + header_size + len);
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeHello(const std::string &name) {
  MpBufferWriter w;
  w.str(name);
  return EncodeFrame(MpMsgType::Hello, w.buf);
}

bool
MpProtocol::DecodeHello(const std::vector<uint8_t> &payload,
    std::string *name) {
  MpBufferReader r(payload.data(), payload.size());
  *name = r.str(kMpMaxNameLen);
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeWelcome(uint32_t client_id) {
  MpBufferWriter w;
  w.u32(client_id);
  return EncodeFrame(MpMsgType::Welcome, w.buf);
}

bool
MpProtocol::DecodeWelcome(const std::vector<uint8_t> &payload,
                          uint32_t *client_id) {
  MpBufferReader r(payload.data(), payload.size());
  *client_id = r.u32();
  return r.ok && r.pos == payload.size();
}

static void EncodeSlot(MpBufferWriter *w, const MpLobbySlot &s) {
  w->u8(s.controller);
  w->u8(s.team);
  w->u8(s.ai_face);
  w->u8(s.ready);
  w->u32(s.client_id);
  w->u8(s.color);
  w->str(s.name);
}

static bool DecodeSlot(MpBufferReader *r, MpLobbySlot *s) {
  s->controller = r->u8();
  s->team = r->u8();
  s->ai_face = r->u8();
  s->ready = r->u8();
  s->client_id = r->u32();
  s->color = r->u8();
  s->name = r->str(kMpMaxNameLen);
  return r->ok;
}

void
MpProtocol::RefreshLobbyCounts(MpLobbyState *state) {
  if (state == nullptr) return;
  unsigned int humans = 0;
  unsigned int ai = 0;
  for (size_t i = 0; i < state->slots.size(); i++) {
    uint8_t c = state->slots[i].controller;
    if (c == static_cast<uint8_t>(MpSlotController::Human)) {
      humans++;
    } else if (c == static_cast<uint8_t>(MpSlotController::AI)) {
      ai++;
    }
  }
  state->human_count = static_cast<uint8_t>(humans);
  state->ai_count = static_cast<uint8_t>(ai);
}

std::vector<uint8_t>
MpProtocol::EncodeLobbyState(const MpLobbyState &state) {
  MpLobbyState normalized = state;
  RefreshLobbyCounts(&normalized);
  MpBufferWriter w;
  w.u8(normalized.started);
  w.u32(normalized.host_client_id);
  w.str(normalized.room_id);
  w.u8(normalized.map_size);
  w.u8(normalized.human_count);
  w.u8(normalized.ai_count);
  w.u8(static_cast<uint8_t>(normalized.slots.size()));
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    EncodeSlot(&w, normalized.slots[i]);
  }
  return EncodeFrame(MpMsgType::LobbyState, w.buf);
}

bool
MpProtocol::DecodeLobbyState(const std::vector<uint8_t> &payload,
                             MpLobbyState *state) {
  MpBufferReader r(payload.data(), payload.size());
  state->started = r.u8();
  state->host_client_id = r.u32();
  state->room_id = r.str(kMpMaxRoomIdLen);
  state->map_size = r.u8();
  state->human_count = r.u8();
  state->ai_count = r.u8();
  uint8_t count = r.u8();
  if (!r.ok || count > 4) return false;
  state->slots.clear();
  for (uint8_t i = 0; i < count; i++) {
    MpLobbySlot s;
    if (!DecodeSlot(&r, &s)) return false;
    state->slots.push_back(s);
  }
  if (!r.ok || r.pos != payload.size()) return false;
  unsigned int humans = 0;
  unsigned int ai = 0;
  for (size_t i = 0; i < state->slots.size(); i++) {
    uint8_t c = state->slots[i].controller;
    if (c == static_cast<uint8_t>(MpSlotController::Human)) {
      humans++;
    } else if (c == static_cast<uint8_t>(MpSlotController::AI)) {
      ai++;
    }
  }
  if (state->human_count != static_cast<uint8_t>(humans) ||
      state->ai_count != static_cast<uint8_t>(ai)) {
    return false;
  }
  RefreshLobbyCounts(state);
  return ValidateLobbyState(*state);
}

std::vector<uint8_t>
MpProtocol::EncodeReady(bool ready) {
  MpBufferWriter w;
  w.u8(ready ? 1 : 0);
  return EncodeFrame(MpMsgType::SetReady, w.buf);
}

bool
MpProtocol::DecodeReady(const std::vector<uint8_t> &payload, bool *ready) {
  MpBufferReader r(payload.data(), payload.size());
  uint8_t v = r.u8();
  *ready = (v != 0);
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeMatchStart(uint32_t player_index,
                             const MpLobbyState &state) {
  MpLobbyState normalized = state;
  RefreshLobbyCounts(&normalized);
  MpBufferWriter w;
  w.u32(player_index);
  w.u8(normalized.started);
  w.u32(normalized.host_client_id);
  w.str(normalized.room_id);
  w.u8(normalized.map_size);
  w.u8(normalized.human_count);
  w.u8(normalized.ai_count);
  w.u8(static_cast<uint8_t>(normalized.slots.size()));
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    EncodeSlot(&w, normalized.slots[i]);
  }
  return EncodeFrame(MpMsgType::MatchStart, w.buf);
}

bool
MpProtocol::DecodeMatchStart(const std::vector<uint8_t> &payload,
                             uint32_t *player_index,
                             MpLobbyState *state) {
  MpBufferReader r(payload.data(), payload.size());
  *player_index = r.u32();
  state->started = r.u8();
  state->host_client_id = r.u32();
  state->room_id = r.str(kMpMaxRoomIdLen);
  state->map_size = r.u8();
  state->human_count = r.u8();
  state->ai_count = r.u8();
  uint8_t count = r.u8();
  if (!r.ok || count > 4) return false;
  state->slots.clear();
  for (uint8_t i = 0; i < count; i++) {
    MpLobbySlot s;
    if (!DecodeSlot(&r, &s)) return false;
    state->slots.push_back(s);
  }
  if (!r.ok || r.pos != payload.size()) return false;
  unsigned int humans = 0;
  unsigned int ai = 0;
  for (size_t i = 0; i < state->slots.size(); i++) {
    uint8_t c = state->slots[i].controller;
    if (c == static_cast<uint8_t>(MpSlotController::Human)) {
      humans++;
    } else if (c == static_cast<uint8_t>(MpSlotController::AI)) {
      ai++;
    }
  }
  if (state->human_count != static_cast<uint8_t>(humans) ||
      state->ai_count != static_cast<uint8_t>(ai)) {
    return false;
  }
  RefreshLobbyCounts(state);
  return ValidateLobbyState(*state);
}

std::vector<uint8_t>
MpProtocol::EncodeSnapshot(uint32_t seq, const std::string &snapshot_text) {
  MpBufferWriter w;
  w.u32(seq);
  w.str(snapshot_text);
  return EncodeFrame(MpMsgType::Snapshot, w.buf);
}

bool
MpProtocol::DecodeSnapshot(const std::vector<uint8_t> &payload,
                           uint32_t *seq,
                           std::string *snapshot_text) {
  MpBufferReader r(payload.data(), payload.size());
  *seq = r.u32();
  *snapshot_text = r.str(kMpMaxFrame);
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeCommand(const MpPlayerCommand &cmd) {
  MpBufferWriter w;
  w.u32(cmd.request_id);
  w.u8(cmd.type);
  w.i32(cmd.x);
  w.i32(cmd.y);
  w.i32(cmd.arg1);
  w.i32(cmd.arg2);
  w.i32(cmd.arg3);
  w.i32(cmd.arg4);
  w.bytes(cmd.bytes);
  return EncodeFrame(MpMsgType::Command, w.buf);
}

bool
MpProtocol::DecodeCommand(const std::vector<uint8_t> &payload,
                          MpPlayerCommand *cmd) {
  MpBufferReader r(payload.data(), payload.size());
  cmd->request_id = r.u32();
  cmd->type = r.u8();
  cmd->x = r.i32();
  cmd->y = r.i32();
  cmd->arg1 = r.i32();
  cmd->arg2 = r.i32();
  cmd->arg3 = r.i32();
  cmd->arg4 = r.i32();
  cmd->bytes = r.bytes(4096);
  return r.ok && r.pos == payload.size() && ValidateCommand(*cmd);
}

std::vector<uint8_t>
MpProtocol::EncodeCommandResult(const MpCommandResult &res) {
  MpBufferWriter w;
  w.u32(res.request_id);
  w.u8(res.ok);
  w.i32(res.reason);
  return EncodeFrame(MpMsgType::CommandResult, w.buf);
}

bool
MpProtocol::DecodeCommandResult(const std::vector<uint8_t> &payload,
                                MpCommandResult *res) {
  MpBufferReader r(payload.data(), payload.size());
  res->request_id = r.u32();
  res->ok = r.u8();
  res->reason = r.i32();
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeError(const std::string &message) {
  MpBufferWriter w;
  w.str(message);
  return EncodeFrame(MpMsgType::Error, w.buf);
}

bool
MpProtocol::DecodeError(const std::vector<uint8_t> &payload,
                        std::string *message) {
  MpBufferReader r(payload.data(), payload.size());
  *message = r.str(1024);
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeLobbySetSlot(uint8_t slot, uint8_t controller,
                               uint8_t team, uint8_t ai_face) {
  MpBufferWriter w;
  w.u8(slot);
  w.u8(controller);
  w.u8(team);
  w.u8(ai_face);
  return EncodeFrame(MpMsgType::LobbySetSlot, w.buf);
}

bool
MpProtocol::DecodeLobbySetSlot(const std::vector<uint8_t> &payload,
                               uint8_t *slot, uint8_t *controller,
                               uint8_t *team, uint8_t *ai_face) {
  MpBufferReader r(payload.data(), payload.size());
  *slot = r.u8();
  *controller = r.u8();
  *team = r.u8();
  *ai_face = r.u8();
  if (!r.ok || r.pos != payload.size()) return false;
  if (*slot > 3) return false;
  if (*controller != static_cast<uint8_t>(MpSlotController::Open) &&
      *controller != static_cast<uint8_t>(MpSlotController::AI) &&
      *controller != static_cast<uint8_t>(MpSlotController::Closed)) {
    return false;
  }
  if (*team > 3) return false;
  if (*ai_face < 1 || *ai_face > 11) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeLobbySetTeam(uint8_t slot, uint8_t team) {
  MpBufferWriter w;
  w.u8(slot);
  w.u8(team);
  return EncodeFrame(MpMsgType::LobbySetTeam, w.buf);
}

bool
MpProtocol::DecodeLobbySetTeam(const std::vector<uint8_t> &payload,
                               uint8_t *slot, uint8_t *team) {
  MpBufferReader r(payload.data(), payload.size());
  *slot = r.u8();
  *team = r.u8();
  if (!r.ok || r.pos != payload.size()) return false;
  if (*slot > 3 || *team > 3) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeLobbySetAiFace(uint8_t slot, uint8_t face) {
  MpBufferWriter w;
  w.u8(slot);
  w.u8(face);
  return EncodeFrame(MpMsgType::LobbySetAiFace, w.buf);
}

bool
MpProtocol::DecodeLobbySetAiFace(const std::vector<uint8_t> &payload,
                                 uint8_t *slot, uint8_t *face) {
  MpBufferReader r(payload.data(), payload.size());
  *slot = r.u8();
  *face = r.u8();
  if (!r.ok || r.pos != payload.size()) return false;
  if (*slot > 3 || *face < 1 || *face > 11) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeLobbyStart() {
  MpBufferWriter w;
  return EncodeFrame(MpMsgType::LobbyStart, w.buf);
}

bool
MpProtocol::DecodeLobbyStart(const std::vector<uint8_t> &payload) {
  return payload.empty();
}

std::vector<uint8_t>
MpProtocol::EncodeCreateRoom() {
  MpBufferWriter w;
  return EncodeFrame(MpMsgType::CreateRoom, w.buf);
}

bool
MpProtocol::DecodeCreateRoom(const std::vector<uint8_t> &payload) {
  return payload.empty();
}

std::vector<uint8_t>
MpProtocol::EncodeJoinRoom(const std::string &room_id) {
  MpBufferWriter w;
  w.str(room_id);
  return EncodeFrame(MpMsgType::JoinRoom, w.buf);
}

bool
MpProtocol::DecodeJoinRoom(const std::vector<uint8_t> &payload,
    std::string *room_id) {
  MpBufferReader r(payload.data(), payload.size());
  *room_id = r.str(kMpMaxRoomIdLen);
  if (!r.ok || r.pos != payload.size()) return false;
  if (room_id->empty()) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeLobbySetSettings(uint8_t map_size, uint8_t human_count,
                                   uint8_t ai_count) {
  MpBufferWriter w;
  w.u8(map_size);
  w.u8(human_count);
  w.u8(ai_count);
  return EncodeFrame(MpMsgType::LobbySetSettings, w.buf);
}

bool
MpProtocol::DecodeLobbySetSettings(const std::vector<uint8_t> &payload,
                                   uint8_t *map_size,
                                   uint8_t *human_count,
                                   uint8_t *ai_count) {
  MpBufferReader r(payload.data(), payload.size());
  *map_size = r.u8();
  *human_count = r.u8();
  *ai_count = r.u8();
  if (!r.ok || r.pos != payload.size()) return false;
  if (*map_size < 3 || *map_size > 10) return false;
  if (*human_count < 1 || *human_count > 4) return false;
  if (*ai_count > 4 - *human_count) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeLobbySetColor(uint8_t slot, uint8_t color) {
  MpBufferWriter w;
  w.u8(slot);
  w.u8(color);
  return EncodeFrame(MpMsgType::LobbySetColor, w.buf);
}

bool
MpProtocol::DecodeLobbySetColor(const std::vector<uint8_t> &payload,
                                uint8_t *slot, uint8_t *color) {
  MpBufferReader r(payload.data(), payload.size());
  *slot = r.u8();
  *color = r.u8();
  if (!r.ok || r.pos != payload.size()) return false;
  if (*slot > 3 || *color > 3) return false;
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodeSignal(const MpSignalMessage &msg) {
  MpBufferWriter w;
  w.u32(msg.from_client_id);
  w.u32(msg.to_client_id);
  w.u8(msg.kind);
  w.str(msg.payload);
  return EncodeFrame(MpMsgType::Signal, w.buf);
}

bool
MpProtocol::DecodeSignal(const std::vector<uint8_t> &payload,
                         MpSignalMessage *msg) {
  if (msg == nullptr) return false;
  MpBufferReader r(payload.data(), payload.size());
  msg->from_client_id = r.u32();
  msg->to_client_id = r.u32();
  msg->kind = r.u8();
  msg->payload = r.str(kMpMaxSignalPayload);
  if (!r.ok || r.pos != payload.size()) return false;
  if (msg->kind < static_cast<uint8_t>(MpSignalKind::Offer) ||
      msg->kind > static_cast<uint8_t>(MpSignalKind::IceCandidate)) {
    return false;
  }
  return true;
}

std::vector<uint8_t>
MpProtocol::EncodePeerLeft(uint32_t client_id) {
  MpBufferWriter w;
  w.u32(client_id);
  return EncodeFrame(MpMsgType::PeerLeft, w.buf);
}

bool
MpProtocol::DecodePeerLeft(const std::vector<uint8_t> &payload,
                           uint32_t *client_id) {
  if (client_id == nullptr) return false;
  MpBufferReader r(payload.data(), payload.size());
  *client_id = r.u32();
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeMatchAborted(const std::string &reason) {
  MpBufferWriter w;
  w.str(reason);
  return EncodeFrame(MpMsgType::MatchAborted, w.buf);
}

bool
MpProtocol::DecodeMatchAborted(const std::vector<uint8_t> &payload,
                               std::string *reason) {
  if (reason == nullptr) return false;
  MpBufferReader r(payload.data(), payload.size());
  *reason = r.str(64);
  return r.ok && r.pos == payload.size();
}

std::vector<uint8_t>
MpProtocol::EncodeIceConfig(const std::vector<MpIceServer> &servers) {
  MpBufferWriter w;
  uint8_t count = static_cast<uint8_t>(servers.size());
  if (servers.size() > kMpMaxIceServers) count =
      static_cast<uint8_t>(kMpMaxIceServers);
  w.u8(count);
  for (uint8_t i = 0; i < count; i++) {
    w.str(servers[i].url);
    w.str(servers[i].username);
    w.str(servers[i].credential);
  }
  return EncodeFrame(MpMsgType::IceConfig, w.buf);
}

bool
MpProtocol::DecodeIceConfig(const std::vector<uint8_t> &payload,
                            std::vector<MpIceServer> *servers) {
  if (servers == nullptr) return false;
  MpBufferReader r(payload.data(), payload.size());
  uint8_t count = r.u8();
  if (!r.ok || count > kMpMaxIceServers) return false;
  servers->clear();
  for (uint8_t i = 0; i < count; i++) {
    MpIceServer s;
    s.url = r.str(kMpMaxIceUrlLen);
    s.username = r.str(kMpMaxIceCredLen);
    s.credential = r.str(kMpMaxIceCredLen);
    if (!r.ok) return false;
    servers->push_back(s);
  }
  return r.ok && r.pos == payload.size();
}

bool
MpProtocol::ValidateLobbyState(const MpLobbyState &state) {
  if (state.slots.size() != 4) return false;
  if (state.room_id.size() > kMpMaxRoomIdLen) return false;
  if (state.map_size < 3 || state.map_size > 10) return false;
  unsigned int humans = 0;
  unsigned int ai = 0;
  for (size_t i = 0; i < state.slots.size(); i++) {
    const MpLobbySlot &s = state.slots[i];
    if (s.controller > static_cast<uint8_t>(MpSlotController::Closed)) {
      return false;
    }
    if (s.team > 3) return false;
    if (s.ready > 1) return false;
    if (s.color > 3) return false;
    if (s.name.size() > kMpMaxNameLen) return false;
    if (s.ai_face < 1 || s.ai_face > 11) return false;
    if (s.controller == static_cast<uint8_t>(MpSlotController::Human)) {
      humans++;
    } else if (s.controller == static_cast<uint8_t>(MpSlotController::AI)) {
      ai++;
    }
  }
  if (humans < 1) return false;
  if (humans + ai > 4) return false;
  if (state.human_count != static_cast<uint8_t>(humans)) return false;
  if (state.ai_count != static_cast<uint8_t>(ai)) return false;
  return true;
}

bool
MpProtocol::ValidateCommand(const MpPlayerCommand &cmd) {
  if (cmd.type < static_cast<uint8_t>(MpCommandType::BuildFlag) ||
      cmd.type > static_cast<uint8_t>(MpCommandType::PlayerSetting)) {
    return false;
  }
  if (cmd.bytes.size() > 4096) return false;
  return true;
}

bool
ApplyPlayerSetting(Player *player, MpPlayerSetting setting,
                   int index, int value, int flag, std::string *error) {
  if (player == nullptr) {
    if (error) *error = "no player";
    return false;
  }
  auto in_range = [](int v, int lo, int hi) -> bool { return v >= lo
      && v <= hi; };
  /* Numeric setting values are small in-game (sliders/priorities/rates). */
  switch (setting) {
    case MpPlayerSetting::FoodStonemine:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_food_stonemine(value);
      return true;
    case MpPlayerSetting::FoodCoalmine:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_food_coalmine(value);
      return true;
    case MpPlayerSetting::FoodIronmine:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_food_ironmine(value);
      return true;
    case MpPlayerSetting::FoodGoldmine:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_food_goldmine(value);
      return true;
    case MpPlayerSetting::PlanksConstruction:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_planks_construction(value);
      return true;
    case MpPlayerSetting::PlanksBoatbuilder:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_planks_boatbuilder(value);
      return true;
    case MpPlayerSetting::PlanksToolmaker:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_planks_toolmaker(value);
      return true;
    case MpPlayerSetting::SteelToolmaker:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_steel_toolmaker(value);
      return true;
    case MpPlayerSetting::SteelWeaponsmith:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_steel_weaponsmith(value);
      return true;
    case MpPlayerSetting::CoalSteelsmelter:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_coal_steelsmelter(value);
      return true;
    case MpPlayerSetting::CoalGoldsmelter:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_coal_goldsmelter(value);
      return true;
    case MpPlayerSetting::CoalWeaponsmith:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_coal_weaponsmith(value);
      return true;
    case MpPlayerSetting::WheatPigfarm:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_wheat_pigfarm(value);
      return true;
    case MpPlayerSetting::WheatMill:
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_wheat_mill(value);
      return true;
    case MpPlayerSetting::ToolPriority:
      if (index < 0 || index > 8) {
        if (error) *error = "index";
        return false;
      }
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_tool_prio(index, value);
      return true;
    case MpPlayerSetting::FlagPriority:
      if (index < 0 || index > 25) {
        if (error) *error = "index";
        return false;
      }
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_flag_prio(index, value);
      return true;
    case MpPlayerSetting::InventoryPriority:
      if (index < 0 || index > 25) {
        if (error) *error = "index";
        return false;
      }
      if (!in_range(value, 0, 10000)) {
        if (error) *error = "range";
        return false;
      }
      player->set_inventory_prio(index, value);
      return true;
    case MpPlayerSetting::ResetFoodPriority:
      player->reset_food_priority();
      return true;
    case MpPlayerSetting::ResetPlanksPriority:
      player->reset_planks_priority();
      return true;
    case MpPlayerSetting::ResetSteelPriority:
      player->reset_steel_priority();
      return true;
    case MpPlayerSetting::ResetCoalPriority:
      player->reset_coal_priority();
      return true;
    case MpPlayerSetting::ResetWheatPriority:
      player->reset_wheat_priority();
      return true;
    case MpPlayerSetting::ResetToolPriority:
      player->reset_tool_priority();
      return true;
    case MpPlayerSetting::ResetFlagPriority:
      player->reset_flag_priority();
      return true;
    case MpPlayerSetting::ResetInventoryPriority:
      player->reset_inventory_priority();
      return true;
    case MpPlayerSetting::SerfToKnightRate:
      if (!in_range(value, 0, 65535)) {
        if (error) *error = "range";
        return false;
      }
      player->set_serf_to_knight_rate(value);
      return true;
    case MpPlayerSetting::SendStrongest:
      if (value != 0 && value != 1) {
        if (error) *error = "range";
        return false;
      }
      if (value) {
        player->set_send_strongest();
      } else {
        player->drop_send_strongest();
      }
      return true;
    case MpPlayerSetting::CycleKnights:
      player->cycle_knights();
      return true;
    case MpPlayerSetting::KnightOccupation:
      if (index < 0 || index > 3) {
        if (error) *error = "index";
        return false;
      }
      if (flag != 0 && flag != 1) {
        if (error) *error = "range";
        return false;
      }
      if (!in_range(value, -100, 100)) {
        if (error) *error = "range";
        return false;
      }
      player->change_knight_occupation(index, flag, value);
      return true;
    case MpPlayerSetting::CastleKnightsWantedInc:
      player->increase_castle_knights_wanted();
      return true;
    case MpPlayerSetting::CastleKnightsWantedDec:
      player->decrease_castle_knights_wanted();
      return true;
    case MpPlayerSetting::PromoteSerfs:
      if (!in_range(value, 1, 100)) {
        if (error) *error = "range";
        return false;
      }
      return player->promote_serfs_to_knights(value) > 0;
    default:
      if (error) *error = "unknown setting";
      return false;
  }
}

}  // namespace freeserf
