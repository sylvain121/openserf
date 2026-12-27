/*
 * * webrtc-bridge-emscripten.cc - WebRTC bridge (Emscripten/JS)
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

#ifdef __EMSCRIPTEN__

#include <emscripten/emscripten.h>

#include <cstring>
#include <vector>

extern "C" {
int freeserf_webrtc_supported(void);
int freeserf_webrtc_init(void);
void freeserf_webrtc_shutdown(void);
void freeserf_webrtc_clear_ice_servers(void);
void freeserf_webrtc_add_ice_server(const char *url, const char *user,
                                    const char *cred);
int freeserf_webrtc_create_peer(int handle, int is_host);
int freeserf_webrtc_create_offer(int handle);
int freeserf_webrtc_create_answer(int handle);
int freeserf_webrtc_set_remote_description(int handle, int is_offer,
                                           const char *sdp);
int freeserf_webrtc_add_ice_candidate(int handle, const char *json);
int freeserf_webrtc_send(int handle, const uint8_t *data, int len);
double freeserf_webrtc_buffered_amount(int handle);
void freeserf_webrtc_close_peer(int handle);
int freeserf_webrtc_pop_event(int *out_type, int *out_handle,
                              int *out_code, int *out_len);
int freeserf_webrtc_read_event_data(uint8_t *dst, int cap);
double freeserf_webrtc_config_timeout_ms(void);
}

namespace freeserf {

static const size_t kMaxBridgeEventData = 256 * 1024;

WebRtcBridge::WebRtcBridge() : initialized_(false) {}

WebRtcBridge::~WebRtcBridge() {
  Shutdown();
}

bool
WebRtcBridge::IsSupported() {
  return freeserf_webrtc_supported() != 0;
}

uint64_t
WebRtcBridge::ConfiguredTimeoutMs() {
  double v = freeserf_webrtc_config_timeout_ms();
  if (!(v > 0.0) || v > 600000.0) {
    return 0;
  }
  return static_cast<uint64_t>(v);
}

bool
WebRtcBridge::Init() {
  if (initialized_) return true;
  if (freeserf_webrtc_init() == 0) {
    initialized_ = false;
    return false;
  }
  initialized_ = true;
  return true;
}

void
WebRtcBridge::Shutdown() {
  if (initialized_) {
    freeserf_webrtc_shutdown();
  }
  initialized_ = false;
}

void
WebRtcBridge::SetIceServers(const std::vector<MpIceServer> &servers) {
  if (!initialized_) return;
  freeserf_webrtc_clear_ice_servers();
  for (size_t i = 0; i < servers.size(); i++) {
    freeserf_webrtc_add_ice_server(servers[i].url.c_str(),
                                   servers[i].username.c_str(),
                                   servers[i].credential.c_str());
  }
}

bool
WebRtcBridge::CreatePeer(int handle, bool is_host) {
  if (!initialized_ || handle <= 0) return false;
  return freeserf_webrtc_create_peer(handle, is_host ? 1 : 0) != 0;
}

bool
WebRtcBridge::CreateOffer(int handle) {
  if (!initialized_ || handle <= 0) return false;
  return freeserf_webrtc_create_offer(handle) != 0;
}

bool
WebRtcBridge::CreateAnswer(int handle) {
  if (!initialized_ || handle <= 0) return false;
  return freeserf_webrtc_create_answer(handle) != 0;
}

bool
WebRtcBridge::SetRemoteDescription(int handle, bool is_offer,
                                   const std::string &sdp) {
  if (!initialized_ || handle <= 0) return false;
  return freeserf_webrtc_set_remote_description(handle, is_offer ? 1 : 0,
                                                sdp.c_str()) != 0;
}

bool
WebRtcBridge::AddIceCandidate(int handle,
                              const std::string &candidate_json) {
  if (!initialized_ || handle <= 0) return false;
  return freeserf_webrtc_add_ice_candidate(handle, candidate_json.c_str()) != 0;
}

bool
WebRtcBridge::Send(int handle, const uint8_t *data, size_t len) {
  if (!initialized_ || handle <= 0 || data == NULL || len == 0) return false;
  if (len > 0x7fffffff) return false;
  return freeserf_webrtc_send(handle, data, static_cast<int>(len)) != 0;
}

double
WebRtcBridge::BufferedAmount(int handle) const {
  if (!initialized_ || handle <= 0) return 0.0;
  return freeserf_webrtc_buffered_amount(handle);
}

void
WebRtcBridge::ClosePeer(int handle) {
  if (!initialized_ || handle <= 0) return;
  freeserf_webrtc_close_peer(handle);
}

bool
WebRtcBridge::PollEvent(Event *out) {
  if (out == NULL || !initialized_) return false;
  int type = 0;
  int handle = 0;
  int code = 0;
  int len = 0;
  if (freeserf_webrtc_pop_event(&type, &handle, &code, &len) == 0) {
    return false;
  }
  out->type = type;
  out->handle = handle;
  out->code = code;
  out->data.clear();
  if (len < 0) {
    return true;
  }
  size_t sz = static_cast<size_t>(len);
  if (sz == 0) {
    /* consume empty payload if any */
    freeserf_webrtc_read_event_data(NULL, 0);
    return true;
  }
  if (sz > kMaxBridgeEventData) {
    /* Discard oversized event payload cleanly. */
    freeserf_webrtc_read_event_data(NULL, 0);
    out->type = EventError;
    out->data = "webrtc event too large";
    return true;
  }
  std::vector<uint8_t> tmp(sz);
  int got = freeserf_webrtc_read_event_data(&tmp[0], static_cast<int>(sz));
  if (got < 0) {
    out->type = EventError;
    out->data = "webrtc event read failed";
    return true;
  }
  out->data.assign(reinterpret_cast<const char*>(&tmp[0]),
                   static_cast<size_t>(got));
  return true;
}

}  // namespace freeserf

#endif  /* __EMSCRIPTEN__ */
