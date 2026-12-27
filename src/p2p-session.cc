/*
 * * p2p-session.cc - P2P/WebRTC session (host/guest) for multiplayer transport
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
#include "src/p2p-session.h"

#include <algorithm>
#include <cstring>

namespace freeserf {

P2pSession::Event::Event()
  : type(EventType::Error), client_id(0), slot(0),
    frame_type(MpMsgType::Hello), signal_kind(0) {}

P2pSession::P2pSession()
  : role_(Role::None), bridge_inited_(false), self_client_id_(0),
    host_client_id_(0), next_handle_(1), next_transfer_id_(1) {}

P2pSession::~P2pSession() {
  CloseAll();
}

bool
P2pSession::IsSupported() {
  return WebRtcBridge::IsSupported();
}

P2pSession::Role
P2pSession::GetRole() const {
  return role_;
}

bool
P2pSession::EnsureBridge(std::string *error) {
  if (bridge_inited_) return true;
  if (!WebRtcBridge::IsSupported()) {
    if (error) *error = "webrtc not supported";
    return false;
  }
  if (!bridge_.Init()) {
    if (error) *error = "webrtc init failed";
    return false;
  }
  bridge_inited_ = true;
  return true;
}

int
P2pSession::AllocHandle() {
  if (next_handle_ <= 0) next_handle_ = 1;
  int h = next_handle_++;
  if (next_handle_ <= 0) next_handle_ = 1;
  return h;
}

P2pSession::Peer *
P2pSession::FindPeerByClient(uint32_t client_id) {
  std::map<uint32_t, int>::iterator it = handle_by_client_.find(client_id);
  if (it == handle_by_client_.end()) return NULL;
  return FindPeerByHandle(it->second);
}

const P2pSession::Peer *
P2pSession::FindPeerByClient(uint32_t client_id) const {
  std::map<uint32_t, int>::const_iterator it =
      handle_by_client_.find(client_id);
  if (it == handle_by_client_.end()) return NULL;
  std::map<int, Peer>::const_iterator pit = peers_by_handle_.find(it->second);
  if (pit == peers_by_handle_.end()) return NULL;
  return &pit->second;
}

P2pSession::Peer *
P2pSession::FindPeerByHandle(int handle) {
  std::map<int, Peer>::iterator it = peers_by_handle_.find(handle);
  if (it == peers_by_handle_.end()) return NULL;
  return &it->second;
}

P2pSession::Peer *
P2pSession::FindPeerBySlot(uint8_t slot) {
  std::map<uint8_t, int>::iterator it = handle_by_slot_.find(slot);
  if (it == handle_by_slot_.end()) return NULL;
  return FindPeerByHandle(it->second);
}

const P2pSession::Peer *
P2pSession::FindPeerBySlot(uint8_t slot) const {
  std::map<uint8_t, int>::const_iterator it = handle_by_slot_.find(slot);
  if (it == handle_by_slot_.end()) return NULL;
  std::map<int, Peer>::const_iterator pit = peers_by_handle_.find(it->second);
  if (pit == peers_by_handle_.end()) return NULL;
  return &pit->second;
}

void
P2pSession::PushEvent(const Event &ev) {
  events_.push_back(ev);
}

void
P2pSession::PushError(uint32_t client_id, uint8_t slot,
                      const std::string &msg) {
  Event ev;
  ev.type = EventType::Error;
  ev.client_id = client_id;
  ev.slot = slot;
  ev.data = msg;
  PushEvent(ev);
}

void
P2pSession::ClosePeerInternal(int handle, bool emit_closed,
                              const std::string &reason) {
  std::map<int, Peer>::iterator it = peers_by_handle_.find(handle);
  if (it == peers_by_handle_.end()) return;
  Peer peer = it->second;
  peers_by_handle_.erase(it);
  handle_by_client_.erase(peer.client_id);
  if (role_ == Role::Host) {
    std::map<uint8_t, int>::iterator sit = handle_by_slot_.find(peer.slot);
    if (sit != handle_by_slot_.end() && sit->second == handle) {
      handle_by_slot_.erase(sit);
    }
  }
  if (bridge_inited_) {
    bridge_.ClosePeer(handle);
  }
  if (!reason.empty()) {
    PushError(peer.client_id, peer.slot, reason);
  }
  if (emit_closed) {
    Event ev;
    ev.type = EventType::PeerClosed;
    ev.client_id = peer.client_id;
    ev.slot = peer.slot;
    PushEvent(ev);
  }
}

bool
P2pSession::QueueControl(Peer *peer, const std::vector<uint8_t> &frame,
                         std::string *error) {
  if (peer == NULL) {
    if (error) *error = "no peer";
    return false;
  }
  if (!peer->open) {
    if (error) *error = "peer not open";
    return false;
  }
  if (frame.empty() || frame.size() > kMpMaxFrame) {
    if (error) *error = "invalid frame";
    return false;
  }
  size_t next = peer->control_bytes + frame.size();
  if (next > kMaxControlQueueBytes) {
    std::string msg = "p2p control queue overflow";
    int handle = peer->handle;
    ClosePeerInternal(handle, true, msg);
    if (error) *error = msg;
    return false;
  }
  peer->control_queue.push_back(frame);
  peer->control_bytes += frame.size();
  return true;
}

bool
P2pSession::StartHost(uint32_t self_client_id,
                      const std::vector<MpIceServer> &ice,
                      std::string *error) {
  if (role_ != Role::None) {
    if (error) *error = "p2p session already started";
    return false;
  }
  if (!EnsureBridge(error)) return false;
  bridge_.SetIceServers(ice);
  role_ = Role::Host;
  self_client_id_ = self_client_id;
  host_client_id_ = self_client_id;
  return true;
}

bool
P2pSession::AddHostPeer(uint32_t client_id, uint8_t slot,
                        std::string *error) {
  if (role_ != Role::Host) {
    if (error) *error = "not host";
    return false;
  }
  if (client_id == 0) {
    if (error) *error = "invalid client id";
    return false;
  }
  if (FindPeerByClient(client_id) != NULL) {
    if (error) *error = "peer already exists";
    return false;
  }
  if (FindPeerBySlot(slot) != NULL) {
    if (error) *error = "slot already mapped";
    return false;
  }
  int handle = AllocHandle();
  if (!bridge_.CreatePeer(handle, true)) {
    if (error) *error = "create peer failed";
    return false;
  }
  Peer p;
  p.handle = handle;
  p.client_id = client_id;
  p.slot = slot;
  p.open = false;
  p.closing = false;
  p.control_bytes = 0;
  peers_by_handle_[handle] = p;
  handle_by_client_[client_id] = handle;
  handle_by_slot_[slot] = handle;
  if (!bridge_.CreateOffer(handle)) {
    ClosePeerInternal(handle, false, "create offer failed");
    if (error) *error = "create offer failed";
    return false;
  }
  return true;
}

bool
P2pSession::StartGuest(uint32_t self_client_id, uint32_t host_client_id,
                       const std::vector<MpIceServer> &ice,
                       std::string *error) {
  if (role_ != Role::None) {
    if (error) *error = "p2p session already started";
    return false;
  }
  if (host_client_id == 0) {
    if (error) *error = "invalid host client id";
    return false;
  }
  if (!EnsureBridge(error)) return false;
  bridge_.SetIceServers(ice);
  int handle = AllocHandle();
  if (!bridge_.CreatePeer(handle, false)) {
    if (error) *error = "create peer failed";
    return false;
  }
  Peer p;
  p.handle = handle;
  p.client_id = host_client_id;
  p.slot = 0;
  p.open = false;
  p.closing = false;
  p.control_bytes = 0;
  role_ = Role::Guest;
  self_client_id_ = self_client_id;
  host_client_id_ = host_client_id;
  peers_by_handle_[handle] = p;
  handle_by_client_[host_client_id] = handle;
  return true;
}

bool
P2pSession::ValidateSignal(const MpSignalMessage &msg,
                           std::string *error) const {
  if (msg.payload.empty() || msg.payload.size() > kMaxSignalPayload) {
    if (error) *error = "invalid signal payload";
    return false;
  }
  MpSignalKind kind = static_cast<MpSignalKind>(msg.kind);
  if (kind != MpSignalKind::Offer &&
      kind != MpSignalKind::Answer &&
      kind != MpSignalKind::IceCandidate) {
    if (error) *error = "unknown signal kind";
    return false;
  }
  if (role_ == Role::Host) {
    if (msg.to_client_id != self_client_id_) {
      if (error) *error = "signal not for host";
      return false;
    }
    if (kind == MpSignalKind::Offer) {
      if (error) *error = "host does not accept offers";
      return false;
    }
    if (FindPeerByClient(msg.from_client_id) == NULL) {
      if (error) *error = "unknown signal peer";
      return false;
    }
  } else if (role_ == Role::Guest) {
    if (msg.from_client_id != host_client_id_) {
      if (error) *error = "signal not from host";
      return false;
    }
    if (msg.to_client_id != self_client_id_) {
      if (error) *error = "signal not for guest";
      return false;
    }
    if (kind == MpSignalKind::Answer) {
      if (error) *error = "guest does not accept answers";
      return false;
    }
    if (FindPeerByClient(host_client_id_) == NULL) {
      if (error) *error = "guest peer not ready";
      return false;
    }
  } else {
    if (error) *error = "p2p session not started";
    return false;
  }
  return true;
}

bool
P2pSession::HandleSignal(const MpSignalMessage &msg, std::string *error) {
  std::string err;
  if (!ValidateSignal(msg, &err)) {
    if (error) *error = err;
    return false;
  }
  MpSignalKind kind = static_cast<MpSignalKind>(msg.kind);
  Peer *peer = NULL;
  if (role_ == Role::Host) {
    peer = FindPeerByClient(msg.from_client_id);
  } else {
    peer = FindPeerByClient(host_client_id_);
  }
  if (peer == NULL) {
    if (error) *error = "unknown peer";
    return false;
  }

  if (kind == MpSignalKind::Offer) {
    /* guest only (validated) */
    if (!bridge_.SetRemoteDescription(peer->handle, true, msg.payload)) {
      if (error) *error = "set remote offer failed";
      return false;
    }
    if (!bridge_.CreateAnswer(peer->handle)) {
      if (error) *error = "create answer failed";
      return false;
    }
    return true;
  }

  if (kind == MpSignalKind::Answer) {
    /* host only (validated) */
    if (!bridge_.SetRemoteDescription(peer->handle, false, msg.payload)) {
      if (error) *error = "set remote answer failed";
      return false;
    }
    return true;
  }

  /* IceCandidate */
  if (!bridge_.AddIceCandidate(peer->handle, msg.payload)) {
    if (error) *error = "add ice candidate failed";
    return false;
  }
  return true;
}

bool
P2pSession::SendGuestFrame(const std::vector<uint8_t> &frame,
                           std::string *error) {
  if (role_ != Role::Guest) {
    if (error) *error = "not guest";
    return false;
  }
  Peer *peer = FindPeerByClient(host_client_id_);
  if (peer == NULL) {
    if (error) *error = "no host peer";
    return false;
  }
  return QueueControl(peer, frame, error);
}

void
P2pSession::QueueBroadcastSnapshot(const std::vector<uint8_t> &frame) {
  if (role_ != Role::Host) return;
  if (frame.empty() || frame.size() > kMpMaxFrame) return;
  std::shared_ptr<const std::vector<uint8_t> > snap(
      new std::vector<uint8_t>(frame));
  for (std::map<int, Peer>::iterator it = peers_by_handle_.begin();
       it != peers_by_handle_.end(); ++it) {
    Peer &peer = it->second;
    if (!peer.open) continue;
    if (peer.transfer.active) {
      /* Active transfer in progress; keep current pending if any, else set.
       * Spec: "si actif, attendre" - do not replace active; store as pending
       * only if there isn't one, otherwise replace pending (coalesce). */
      peer.pending_snapshot = snap;
      continue;
    }
    peer.pending_snapshot = snap;
  }
}

void
P2pSession::QueueToSlot(uint8_t slot, const std::vector<uint8_t> &frame) {
  if (role_ != Role::Host) return;
  Peer *peer = FindPeerBySlot(slot);
  if (peer == NULL || !peer->open) return;
  std::string err;
  QueueControl(peer, frame, &err);
}

bool
P2pSession::WantHostSnapshot() const {
  if (role_ != Role::Host) return false;
  for (std::map<int, Peer>::const_iterator it = peers_by_handle_.begin();
       it != peers_by_handle_.end(); ++it) {
    const Peer &peer = it->second;
    if (peer.open && !peer.pending_snapshot) {
      return true;
    }
  }
  return false;
}

bool
P2pSession::IsGuestOpen() const {
  if (role_ != Role::Guest) return false;
  const Peer *peer = FindPeerByClient(host_client_id_);
  return (peer != NULL && peer->open);
}

void
P2pSession::RemovePeer(uint32_t client_id) {
  std::map<uint32_t, int>::iterator it = handle_by_client_.find(client_id);
  if (it == handle_by_client_.end()) return;
  int handle = it->second;
  ClosePeerInternal(handle, false, "");
}

bool
P2pSession::PopEvent(Event *out) {
  if (out == NULL || events_.empty()) return false;
  *out = events_.front();
  events_.pop_front();
  return true;
}

void
P2pSession::CloseAll() {
  std::vector<int> handles;
  for (std::map<int, Peer>::iterator it = peers_by_handle_.begin();
       it != peers_by_handle_.end(); ++it) {
    handles.push_back(it->first);
  }
  for (size_t i = 0; i < handles.size(); i++) {
    ClosePeerInternal(handles[i], false, "");
  }
  peers_by_handle_.clear();
  handle_by_client_.clear();
  handle_by_slot_.clear();
  events_.clear();
  role_ = Role::None;
  if (bridge_inited_) {
    bridge_.Shutdown();
    bridge_inited_ = false;
  }
}

void
P2pSession::HandleBridgeMessage(Peer *peer, const std::string &data) {
  if (peer == NULL) return;
  std::vector<uint8_t> frame_out;
  std::string err;
  const uint8_t *bytes = reinterpret_cast<const uint8_t*>(data.data());
  int r = peer->reasm.Push(bytes, data.size(), &frame_out, &err);
  if (r == 0) {
    return;
  }
  if (r < 0) {
    int handle = peer->handle;
    std::string msg = err.empty() ? "p2p chunk error" : err;
    ClosePeerInternal(handle, true, msg);
    return;
  }

  /* Complete frame: must decode as exactly one MpProtocol frame. */
  std::vector<uint8_t> inbuf = frame_out;
  MpMsgType type = MpMsgType::Hello;
  std::vector<uint8_t> payload;
  std::string derr;
  bool got = MpProtocol::TryDecodeFrame(&inbuf, &type, &payload, &derr,
                                        kMpMaxFrame);
  if (!got || !derr.empty() || !inbuf.empty()) {
    int handle = peer->handle;
    std::string msg = derr.empty() ? "invalid p2p frame" : derr;
    if (got && !inbuf.empty()) msg = "extra data after p2p frame";
    ClosePeerInternal(handle, true, msg);
    return;
  }

  Event ev;
  ev.type = EventType::Frame;
  ev.client_id = peer->client_id;
  ev.slot = peer->slot;
  ev.frame_type = type;
  ev.data.clear();
  if (!payload.empty()) {
    ev.data.assign(reinterpret_cast<const char*>(payload.data()),
                   payload.size());
  }
  PushEvent(ev);
}

void
P2pSession::DrainBridge() {
  if (!bridge_inited_) return;
  WebRtcBridge::Event bev;
  while (bridge_.PollEvent(&bev)) {
    Peer *peer = FindPeerByHandle(bev.handle);
    if (peer == NULL) {
      continue;
    }
    switch (bev.type) {
      case WebRtcBridge::EventLocalDescription: {
        Event ev;
        ev.type = EventType::Signal;
        ev.client_id = peer->client_id;
        ev.slot = peer->slot;
        ev.signal_kind = (bev.code == 2)
            ? static_cast<uint8_t>(MpSignalKind::Answer)
            : static_cast<uint8_t>(MpSignalKind::Offer);
        ev.data = bev.data;
        PushEvent(ev);
        break;
      }
      case WebRtcBridge::EventIceCandidate: {
        Event ev;
        ev.type = EventType::Signal;
        ev.client_id = peer->client_id;
        ev.slot = peer->slot;
        ev.signal_kind = static_cast<uint8_t>(MpSignalKind::IceCandidate);
        ev.data = bev.data;
        PushEvent(ev);
        break;
      }
      case WebRtcBridge::EventDataChannelOpen: {
        peer->open = true;
        Event ev;
        ev.type = EventType::PeerOpen;
        ev.client_id = peer->client_id;
        ev.slot = peer->slot;
        PushEvent(ev);
        break;
      }
      case WebRtcBridge::EventDataChannelClosed: {
        int handle = peer->handle;
        ClosePeerInternal(handle, true, "");
        break;
      }
      case WebRtcBridge::EventMessage: {
        /* HandleBridgeMessage may close peer. */
        HandleBridgeMessage(peer, bev.data);
        break;
      }
      case WebRtcBridge::EventError: {
        int handle = peer->handle;
        std::string msg = bev.data.empty() ? "webrtc error" : bev.data;
        ClosePeerInternal(handle, true, msg);
        break;
      }
      case WebRtcBridge::EventPeerState: {
        /* Informational; close on failed/closed states defensively. */
        if (bev.code == 4 /* failed */ || bev.code == 5 /* closed */) {
          int handle = peer->handle;
          ClosePeerInternal(handle, true, "peer connection closed");
        }
        break;
      }
      case WebRtcBridge::EventBufferedLow: {
        if (peer != NULL) {
          peer->blocked = false;
        }
        break;
      }
      default:
        break;
    }
  }
}

bool
P2pSession::StartTransfer(Peer *peer,
    const std::shared_ptr<const std::vector<uint8_t> > &frame) {
  if (peer == NULL || !frame || frame->empty()) return false;
  if (frame->size() > kMpMaxFrame) return false;
  peer->transfer.frame = frame;
  peer->transfer.offset = 0;
  peer->transfer.transfer_id = next_transfer_id_++;
  if (next_transfer_id_ == 0) next_transfer_id_ = 1;
  peer->transfer.active = true;
  return true;
}

void
P2pSession::PumpPeer(Peer *peer, uint64_t /*now_ms*/) {
  if (peer == NULL || !peer->open) return;
  if (!bridge_inited_) return;

  size_t budget = kChunksPerTick;
  while (budget > 0) {
    if (!peer->open) return;

    double buffered = bridge_.BufferedAmount(peer->handle);
    if (peer->blocked) {
      if (buffered <= static_cast<double>(kBufferedLowWater)) {
        peer->blocked = false;
      } else {
        return;
      }
    }
    if (buffered > static_cast<double>(kMaxBufferedAmount)) {
      peer->blocked = true;
      return;
    }

    if (!peer->transfer.active) {
      if (!peer->control_queue.empty()) {
        std::shared_ptr<const std::vector<uint8_t> > frame(
            new std::vector<uint8_t>(peer->control_queue.front()));
        peer->control_bytes -= peer->control_queue.front().size();
        peer->control_queue.pop_front();
        if (!StartTransfer(peer, frame)) {
          int handle = peer->handle;
          ClosePeerInternal(handle, true, "invalid outgoing frame");
          return;
        }
      } else if (peer->pending_snapshot) {
        std::shared_ptr<const std::vector<uint8_t> > snap =
            peer->pending_snapshot;
        peer->pending_snapshot.reset();
        if (!StartTransfer(peer, snap)) {
          int handle = peer->handle;
          ClosePeerInternal(handle, true, "invalid snapshot frame");
          return;
        }
      } else {
        return;
      }
    }

    if (!peer->transfer.active || !peer->transfer.frame) return;
    const std::vector<uint8_t> &frame = *peer->transfer.frame;
    if (peer->transfer.offset > frame.size()) {
      int handle = peer->handle;
      ClosePeerInternal(handle, true, "p2p transfer offset invalid");
      return;
    }

    size_t remaining = frame.size() - peer->transfer.offset;
    size_t payload_len = remaining;
    if (payload_len > P2pChunk::kMaxPayloadBytes) {
      payload_len = P2pChunk::kMaxPayloadBytes;
    }

    P2pChunk::Header h;
    h.transfer_id = peer->transfer.transfer_id;
    h.total_len = static_cast<uint32_t>(frame.size());
    h.offset = static_cast<uint32_t>(peer->transfer.offset);
    h.flags = 0;
    if (peer->transfer.offset == 0) {
      h.flags = static_cast<uint8_t>(h.flags | P2pChunk::kFlagFirst);
    }
    if (peer->transfer.offset + payload_len == frame.size()) {
      h.flags = static_cast<uint8_t>(h.flags | P2pChunk::kFlagLast);
    }

    std::vector<uint8_t> chunk;
    P2pChunk::WriteHeader(h, &chunk);
    if (payload_len > 0) {
      size_t off = peer->transfer.offset;
      chunk.insert(chunk.end(),
                   frame.begin() + static_cast<std::ptrdiff_t>(off),
                   frame.begin() +
                       static_cast<std::ptrdiff_t>(off + payload_len));
    }

    if (!bridge_.Send(peer->handle, &chunk[0], chunk.size())) {
      int handle = peer->handle;
      ClosePeerInternal(handle, true, "p2p send failed");
      return;
    }

    peer->transfer.offset += payload_len;
    if (peer->transfer.offset == frame.size()) {
      peer->transfer.active = false;
      peer->transfer.frame.reset();
      peer->transfer.offset = 0;
    }

    budget--;
  }
}

void
P2pSession::Poll(uint64_t now_ms) {
  if (!bridge_inited_) return;
  DrainBridge();

  /* Snapshot peer handles first to avoid iterator invalidation on close. */
  std::vector<int> handles;
  for (std::map<int, Peer>::iterator it = peers_by_handle_.begin();
       it != peers_by_handle_.end(); ++it) {
    handles.push_back(it->first);
  }
  for (size_t i = 0; i < handles.size(); i++) {
    std::map<int, Peer>::iterator it = peers_by_handle_.find(handles[i]);
    if (it == peers_by_handle_.end()) continue;
    PumpPeer(&it->second, now_ms);
  }
}

}  // namespace freeserf
