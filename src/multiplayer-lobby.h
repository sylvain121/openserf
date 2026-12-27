/*
 * multiplayer-lobby.h - Pure lobby rules (no sockets, no game)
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
#ifndef SRC_MULTIPLAYER_LOBBY_H_
#define SRC_MULTIPLAYER_LOBBY_H_

#include <cstddef>
#include <cstdint>
#include <string>

#include "src/multiplayer-protocol.h"

namespace freeserf {

class LobbyRules {
 public:
  static void InitLobbyDefaults(MpLobbyState *lobby, const std::string &room_id,
                                bool local_host);
  static void EnsureUniqueColors(MpLobbyState *lobby);
  static bool ApplyLobbySettings(MpLobbyState *lobby, int map_size,
                                 int human_count, int ai_count,
                                 std::string *error);
  static int FindOpenSlot(const MpLobbyState &lobby);
  static int SlotForClient(const MpLobbyState &lobby, uint32_t client_id);
  static bool ValidateLobbyForStart(const MpLobbyState &lobby,
                                    std::string *error);
  static bool SetSlotController(MpLobbyState *lobby, int slot, int controller,
                                std::string *error);
  static bool SetSlotTeam(MpLobbyState *lobby, int slot, int team,
                          std::string *error);
  static bool SetSlotAiFace(MpLobbyState *lobby, int slot, int face,
                            std::string *error);
  static bool SetSlotColor(MpLobbyState *lobby, int slot, int color,
                           std::string *error);
  /* Map lobby slot index to compact Game player index (-1 if inactive). */
  static int PlayerIndexForSlot(const MpLobbyState &lobby, int slot);
  /* Inverse mapping; returns -1 if not found. */
  static int SlotForPlayerIndex(const MpLobbyState &lobby, int player_index);
  static bool IsActiveSlot(const MpLobbySlot &slot);
};

}  // namespace freeserf

#endif  // SRC_MULTIPLAYER_LOBBY_H_
