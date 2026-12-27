/*
 * * p2p-session.h - P2P/WebRTC session (host/guest) for multiplayer transport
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
#ifndef SRC_P2P_SESSION_H_
#define SRC_P2P_SESSION_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "src/multiplayer-protocol.h"
#include "src/p2p-chunk.h"
#include "src/webrtc-bridge.h"

namespace freeserf {

class P2pSession {
 public:
  enum class Role { None, Host, Guest };
  enum class EventType { PeerOpen, PeerClosed, Frame, Signal, Error };
  struct Event {
    EventType type;
    uint32_t client_id;    // pair concerné (ou local selon contexte)
    uint8_t slot;          // slot joueur du pair (hôte) / 0 pour invité
    MpMsgType frame_type;  // pour EventType::Frame
    uint8_t signal_kind;   // pour EventType::Signal (MpSignalKind)
    std::string data;     // payload frame, payload signal, ou message d'erreur
    Event();
  };

  static bool IsSupported();

  P2pSession();
  ~P2pSession();

  bool StartHost(uint32_t self_client_id,
                 const std::vector<MpIceServer> &ice, std::string *error);
  bool AddHostPeer(uint32_t client_id, uint8_t slot, std::string *error);
  bool StartGuest(uint32_t self_client_id, uint32_t host_client_id,
                  const std::vector<MpIceServer> &ice, std::string *error);
  bool HandleSignal(const MpSignalMessage &msg, std::string *error);
  bool SendGuestFrame(const std::vector<uint8_t> &frame, std::string *error);
  void QueueBroadcastSnapshot(const std::vector<uint8_t> &frame);
  void QueueToSlot(uint8_t slot, const std::vector<uint8_t> &frame);
  bool WantHostSnapshot() const;
  bool IsGuestOpen() const;
  void RemovePeer(uint32_t client_id);
  void Poll(uint64_t now_ms);
  bool PopEvent(Event *out);
  void CloseAll();
  Role GetRole() const;

 private:
  struct OutgoingTransfer {
    std::shared_ptr<const std::vector<uint8_t> > frame;
    size_t offset;
    uint32_t transfer_id;
    bool active;
    OutgoingTransfer() : offset(0), transfer_id(0), active(false) {}
  };

  struct Peer {
    int handle;
    uint32_t client_id;
    uint8_t slot;
    bool open;
    bool closing;
    P2pChunkReassembler reasm;
    std::deque<std::vector<uint8_t> > control_queue;
    size_t control_bytes;
    std::shared_ptr<const std::vector<uint8_t> > pending_snapshot;
    OutgoingTransfer transfer;
    bool blocked;
    Peer() : handle(0), client_id(0), slot(0), open(false), closing(false),
             control_bytes(0), blocked(false) {}
  };

  static const size_t kMaxControlQueueBytes = 1024 * 1024;
  static const size_t kMaxBufferedAmount = 1024 * 1024;
  static const size_t kBufferedLowWater = 256 * 1024;
  static const size_t kChunksPerTick = 8;
  static const size_t kMaxSignalPayload = 64 * 1024;

  WebRtcBridge bridge_;
  Role role_;
  bool bridge_inited_;
  uint32_t self_client_id_;
  uint32_t host_client_id_;
  int next_handle_;
  uint32_t next_transfer_id_;
  std::map<int, Peer> peers_by_handle_;
  std::map<uint32_t, int> handle_by_client_;
  std::map<uint8_t, int> handle_by_slot_;
  std::deque<Event> events_;

  bool EnsureBridge(std::string *error);
  int AllocHandle();
  Peer *FindPeerByClient(uint32_t client_id);
  const Peer *FindPeerByClient(uint32_t client_id) const;
  Peer *FindPeerByHandle(int handle);
  Peer *FindPeerBySlot(uint8_t slot);
  const Peer *FindPeerBySlot(uint8_t slot) const;
  void PushEvent(const Event &ev);
  void PushError(uint32_t client_id, uint8_t slot, const std::string &msg);
  void ClosePeerInternal(int handle, bool emit_closed,
                         const std::string &reason);
  bool QueueControl(Peer *peer, const std::vector<uint8_t> &frame,
                    std::string *error);
  bool StartTransfer(
      Peer *peer,
      const std::shared_ptr<const std::vector<uint8_t> > &frame);
  void PumpPeer(Peer *peer, uint64_t now_ms);
  void DrainBridge();
  void HandleBridgeMessage(Peer *peer, const std::string &data);
  bool ValidateSignal(const MpSignalMessage &msg, std::string *error) const;
};

}  // namespace freeserf

#endif  // SRC_P2P_SESSION_H_
