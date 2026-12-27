/*
 * * webrtc-bridge.h - WebRTC data-channel bridge (Emscripten/JS)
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
#ifndef SRC_WEBRTC_BRIDGE_H_
#define SRC_WEBRTC_BRIDGE_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "src/multiplayer-protocol.h"

namespace freeserf {

class WebRtcBridge {
 public:
  enum EventType {
    EventLocalDescription = 1,  // code: 1=offer, 2=answer; data: SDP
    EventIceCandidate = 2,      // data: JSON candidat
    EventDataChannelOpen = 3,
    EventDataChannelClosed = 4,
    EventMessage = 5,           // data: octets bruts
    EventError = 6,             // data: message
    EventPeerState = 7,         // code: état
    EventBufferedLow = 8
  };
  struct Event {
    int type;
    int handle;
    int code;
    std::string data;
    Event() : type(0), handle(0), code(0) {}
  };
  WebRtcBridge();
  ~WebRtcBridge();
  static bool IsSupported();
  static uint64_t ConfiguredTimeoutMs();  // 0 si absent/invalide
  bool Init();
  void Shutdown();
  void SetIceServers(const std::vector<MpIceServer> &servers);
  bool CreatePeer(int handle, bool is_host);
  bool CreateOffer(int handle);
  bool CreateAnswer(int handle);
  bool SetRemoteDescription(int handle, bool is_offer, const std::string &sdp);
  bool AddIceCandidate(int handle, const std::string &candidate_json);
  bool Send(int handle, const uint8_t *data, size_t len);
  double BufferedAmount(int handle) const;
  void ClosePeer(int handle);
  bool PollEvent(Event *out);

 private:
  bool initialized_;
};

}  // namespace freeserf

#endif  // SRC_WEBRTC_BRIDGE_H_
