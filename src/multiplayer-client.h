/*
 * * multiplayer-client.h - Multiplayer client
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
#ifndef SRC_MULTIPLAYER_CLIENT_H_
#define SRC_MULTIPLAYER_CLIENT_H_

#include <cstdint>
#include <deque>
#include <string>
#include <vector>

#include "src/multiplayer-protocol.h"
#ifndef __EMSCRIPTEN__
#include "src/net-socket.h"
#include "src/net-websocket.h"
#else
#include <emscripten/websocket.h>
#endif

namespace freeserf {

class MultiplayerClient {
 public:
  enum class State {
    Disconnected = 0,
    Connecting,
    Connected,
    HelloSent,
    ReadyLobby,
    InMatch,
    Error,
  };

  MultiplayerClient();
  ~MultiplayerClient();

  bool Connect(const std::string &host, uint16_t port,
               const std::string &name, int timeout_ms, std::string *error);
  void Close();
  void Poll(uint64_t now_ms);

  bool IsConnected() const;
  State GetState() const { return state_; }
  uint32_t GetClientId() const { return client_id_; }
  uint32_t GetLocalPlayerIndex() const { return local_player_index_; }
  bool HasMatchStarted() const { return match_started_; }
  const MpLobbyState &GetLobbyState() const { return lobby_; }
  std::string GetLastError() const { return last_error_; }
  void ClearLastError() { last_error_.clear(); }
  bool InRoom() const { return !lobby_.room_id.empty(); }
  std::string GetRoomId() const { return lobby_.room_id; }
  bool IsHost() const { return InRoom() && client_id_ != 0
      && lobby_.host_client_id == client_id_; }

  bool SendReady(bool ready);
  bool SendCommand(const MpPlayerCommand &cmd);
  bool SendLobbySetSlot(uint8_t slot, uint8_t controller,
                        uint8_t team, uint8_t ai_face);
  bool SendLobbySetTeam(uint8_t slot, uint8_t team);
  bool SendLobbySetAiFace(uint8_t slot, uint8_t face);
  bool SendLobbyStart();
  bool SendCreateRoom();
  bool SendJoinRoom(const std::string &room_id);
  bool SendLobbySetSettings(uint8_t map_size, uint8_t human_count,
      uint8_t ai_count);
  bool SendLobbySetColor(uint8_t slot, uint8_t color);
  bool SendSignal(uint32_t to_client_id, MpSignalKind kind,
      const std::string &payload);

  bool TakeLatestSnapshot(uint32_t *seq, std::string *text);
  bool PopCommandResult(MpCommandResult *result);
  bool PopSignal(MpSignalMessage *out);
  bool PopPeerLeft(uint32_t *client_id);
  bool PopMatchAborted(std::string *reason);
  bool HasIceConfig() const { return has_ice_config_; }
  const std::vector<MpIceServer> &GetIceServers() const { return ice_servers_; }
  void FeedRemoteFrame(MpMsgType type, const std::vector<uint8_t> &payload);

 private:
  bool CanQueue() const;

  State state_;
  uint32_t client_id_;
  uint32_t local_player_index_;
  bool match_started_;
  std::string name_;
  std::string last_error_;
  MpLobbyState lobby_;
  std::vector<uint8_t> app_inbuf_;  // decoded MpProtocol stream bytes
  // queued before WS open
  std::vector<std::vector<uint8_t> > pending_app_frames_;

  bool has_snapshot_;
  uint32_t snapshot_seq_;
  std::string snapshot_text_;

  std::deque<MpCommandResult> command_results_;
  std::deque<MpSignalMessage> signals_;
  std::deque<uint32_t> peers_left_;
  std::deque<std::string> match_aborted_;
  std::vector<MpIceServer> ice_servers_;
  bool has_ice_config_;

#ifndef __EMSCRIPTEN__
  SocketHandle fd_;
  std::vector<uint8_t> inbuf_;      /* raw TCP recv buffer */
  std::vector<uint8_t> outbuf_;     /* raw TCP send buffer */
  bool net_inited_;
  bool ws_open_;
  std::string ws_key_;
  std::string ws_host_;
  uint16_t ws_port_;
  WebSocket::MessageAssembler ws_asm_;

  void Flush();
  void Read();
#else
  struct WsCtx;
  WsCtx *ws_ctx_;
  bool ws_open_;

  static EM_BOOL OnOpen(int eventType, const EmscriptenWebSocketOpenEvent *e,
      void *userData);
  static EM_BOOL OnError(int eventType, const EmscriptenWebSocketErrorEvent *e,
      void *userData);
  static EM_BOOL OnClose(int eventType, const EmscriptenWebSocketCloseEvent *e,
      void *userData);
  static EM_BOOL OnMessage(int eventType,
      const EmscriptenWebSocketMessageEvent *e, void *userData);
  void Flush();
  void DetachWs();
#endif

  void QueueFrame(const std::vector<uint8_t> &frame);
  void HandleFrame(MpMsgType type, const std::vector<uint8_t> &payload);
};

}  // namespace freeserf

#endif  // SRC_MULTIPLAYER_CLIENT_H_
