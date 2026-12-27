/*
 * * host-session.h - Authoritative host-side match session (no sockets)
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
#ifndef SRC_HOST_SESSION_H_
#define SRC_HOST_SESSION_H_

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "src/game.h"
#include "src/multiplayer-protocol.h"

namespace freeserf {

class HostSession {
 public:
  static const uint32_t kBroadcastSlot = 0xFFFFFFFFu;

  struct OutgoingFrame {
    uint32_t slot;
    std::vector<uint8_t> frame;
    OutgoingFrame() : slot(0) {}
    OutgoingFrame(uint32_t slot_, const std::vector<uint8_t> &frame_)
      : slot(slot_), frame(frame_) {}
  };

  HostSession();

  bool Start(PGame game, const MpLobbyState &lobby, std::string *error);
  bool IsStarted() const { return lobby_.started != 0; }
  PGame GetGame() const { return match_game_; }

  void HandlePeerFrame(uint32_t slot, MpMsgType type,
                       const std::vector<uint8_t> &payload,
                       uint64_t now_ms,
                       std::vector<OutgoingFrame> *out);
  void Poll(uint64_t now_ms, std::vector<OutgoingFrame> *out,
            bool force_snapshot = false, bool allow_snapshot = true);

  static MpCommandResult ExecuteCommand(int actor_player,
                                        const MpPlayerCommand &cmd,
                                        PGame game);

 private:
  PGame match_game_;
  MpLobbyState lobby_;
  uint32_t snapshot_seq_;
  uint64_t last_snapshot_ms_;
};

}  // namespace freeserf

#endif  // SRC_HOST_SESSION_H_
