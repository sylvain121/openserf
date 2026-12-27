/*
 * * webrtc-bridge-stub.cc - WebRTC bridge stub (non-Emscripten)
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
#include "src/webrtc-bridge.h"

namespace freeserf {

WebRtcBridge::WebRtcBridge() : initialized_(false) {}

WebRtcBridge::~WebRtcBridge() {
  Shutdown();
}

bool
WebRtcBridge::IsSupported() {
  return false;
}

uint64_t
WebRtcBridge::ConfiguredTimeoutMs() {
  return 0;
}

bool
WebRtcBridge::Init() {
  initialized_ = false;
  return false;
}

void
WebRtcBridge::Shutdown() {
  initialized_ = false;
}

void
WebRtcBridge::SetIceServers(const std::vector<MpIceServer> & /*servers*/) {
}

bool
WebRtcBridge::CreatePeer(int /*handle*/, bool /*is_host*/) {
  return false;
}

bool
WebRtcBridge::CreateOffer(int /*handle*/) {
  return false;
}

bool
WebRtcBridge::CreateAnswer(int /*handle*/) {
  return false;
}

bool
WebRtcBridge::SetRemoteDescription(int /*handle*/, bool /*is_offer*/,
                                   const std::string & /*sdp*/) {
  return false;
}

bool
WebRtcBridge::AddIceCandidate(int /*handle*/,
                              const std::string & /*candidate_json*/) {
  return false;
}

bool
WebRtcBridge::Send(int /*handle*/, const uint8_t * /*data*/, size_t /*len*/) {
  return false;
}

double
WebRtcBridge::BufferedAmount(int /*handle*/) const {
  return 0.0;
}

void
WebRtcBridge::ClosePeer(int /*handle*/) {
}

bool
WebRtcBridge::PollEvent(Event * /*out*/) {
  return false;
}

}  // namespace freeserf
