/*
 * multiplayer-lobby.cc - Pure lobby rules (no sockets, no game)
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
#include "src/multiplayer-lobby.h"

namespace freeserf {

bool
LobbyRules::IsActiveSlot(const MpLobbySlot &slot) {
  return slot.controller == static_cast<uint8_t>(MpSlotController::Human) ||
         slot.controller == static_cast<uint8_t>(MpSlotController::AI);
}

void
LobbyRules::InitLobbyDefaults(MpLobbyState *lobby, const std::string &room_id,
                              bool local_host) {
  if (lobby == nullptr) return;
  lobby->slots.clear();
  lobby->started = 0;
  lobby->host_client_id = 0;
  lobby->room_id = room_id;
  lobby->map_size = 7;
  lobby->human_count = 1;
  lobby->ai_count = 0;
  for (int i = 0; i < 4; i++) {
    MpLobbySlot s;
    s.team = static_cast<uint8_t>(i);
    s.color = static_cast<uint8_t>(i);
    s.ai_face = static_cast<uint8_t>((i % 11) + 1);
    s.client_id = 0;
    s.ready = 0;
    s.name.clear();
    if (i == 0) {
      s.controller = static_cast<uint8_t>(MpSlotController::Human);
      if (local_host) {
        s.name = "Host";
        s.ready = 1;
      }
    } else {
      s.controller = static_cast<uint8_t>(MpSlotController::Open);
    }
    lobby->slots.push_back(s);
  }
  MpProtocol::RefreshLobbyCounts(lobby);
}

void
LobbyRules::EnsureUniqueColors(MpLobbyState *lobby) {
  if (lobby == nullptr) return;
  bool used[4] = {false, false, false, false};
  /* First pass: keep first occurrences for active slots. */
  for (size_t i = 0; i < lobby->slots.size(); i++) {
    MpLobbySlot &s = lobby->slots[i];
    if (!IsActiveSlot(s)) continue;
    uint8_t c = s.color;
    if (c > 3) c = static_cast<uint8_t>(i % 4);
    if (!used[c]) {
      s.color = c;
      used[c] = true;
    }
  }
  /* Second pass: assign unused colors to duplicates/inactive leftovers. */
  for (size_t i = 0; i < lobby->slots.size(); i++) {
    MpLobbySlot &s = lobby->slots[i];
    if (!IsActiveSlot(s)) continue;
    uint8_t c = s.color;
    if (c > 3 || !used[c]) {
      for (uint8_t k = 0; k < 4; k++) {
        if (!used[k]) {
          s.color = k;
          used[k] = true;
          break;
        }
      }
    }
  }
}

bool
LobbyRules::ApplyLobbySettings(MpLobbyState *lobby, int map_size,
                               int human_count, int ai_count,
                               std::string *error) {
  if (lobby == nullptr) {
    if (error) *error = "no lobby";
    return false;
  }
  if (lobby->started) {
    if (error) *error = "match started";
    return false;
  }
  if (map_size < 3 || map_size > 10) {
    if (error) *error = "bad map size";
    return false;
  }
  MpProtocol::RefreshLobbyCounts(lobby);
  if (human_count != static_cast<int>(lobby->human_count) ||
      ai_count != static_cast<int>(lobby->ai_count)) {
    if (error) *error = "stale lobby counts";
    return false;
  }
  lobby->map_size = static_cast<uint8_t>(map_size);
  return true;
}

int
LobbyRules::FindOpenSlot(const MpLobbyState &lobby) {
  for (int i = 0; i < static_cast<int>(lobby.slots.size()) && i < 4; i++) {
    if (lobby.slots[i].controller ==
        static_cast<uint8_t>(MpSlotController::Open)) {
      return i;
    }
  }
  return -1;
}

int
LobbyRules::SlotForClient(const MpLobbyState &lobby, uint32_t client_id) {
  if (client_id == 0) return -1;
  for (int i = 0; i < static_cast<int>(lobby.slots.size()) && i < 4; i++) {
    const MpLobbySlot &s = lobby.slots[i];
    if (s.client_id == client_id &&
        s.controller == static_cast<uint8_t>(MpSlotController::Human)) {
      return i;
    }
  }
  return -1;
}

bool
LobbyRules::ValidateLobbyForStart(const MpLobbyState &lobby,
                                   std::string *error) {
  MpLobbyState normalized = lobby;
  MpProtocol::RefreshLobbyCounts(&normalized);
  if (!MpProtocol::ValidateLobbyState(normalized)) {
    if (error) *error = "invalid lobby";
    return false;
  }
  if (normalized.started != 0) {
    if (error) *error = "already started";
    return false;
  }
  bool has_active = false;
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    const MpLobbySlot &s = normalized.slots[i];
    if (s.controller == static_cast<uint8_t>(MpSlotController::Closed) ||
        s.controller == static_cast<uint8_t>(MpSlotController::Open)) {
      continue;
    }
    has_active = true;
    if (s.controller == static_cast<uint8_t>(MpSlotController::AI)) {
      if (s.ai_face < 1 || s.ai_face > 11) {
        if (error) *error = "invalid ai face";
        return false;
      }
      continue;
    }
    if (s.controller != static_cast<uint8_t>(MpSlotController::Human)) {
      if (error) *error = "invalid slot";
      return false;
    }
    bool local_host_slot = (normalized.host_client_id == 0 && i == 0 &&
        s.client_id == 0);
    if (s.client_id == 0 && !local_host_slot) {
      if (error) *error = "human slot not occupied";
      return false;
    }
    if (s.client_id != 0 && s.client_id != normalized.host_client_id &&
        !s.ready) {
      if (error) *error = "remote human not ready";
      return false;
    }
  }
  if (!has_active) {
    if (error) *error = "no active player";
    return false;
  }
  return true;
}

bool
LobbyRules::SetSlotController(MpLobbyState *lobby, int slot, int controller,
                              std::string *error) {
  if (lobby == nullptr) { if (error) *error = "no lobby"; return false; }
  if (lobby->started) { if (error) *error = "match started"; return false; }
  if (slot < 0 || slot >= 4 ||
      slot >= static_cast<int>(lobby->slots.size())) {
    if (error) *error = "bad slot";
    return false;
  }
  if (controller != static_cast<int>(MpSlotController::Open) &&
      controller != static_cast<int>(MpSlotController::Closed) &&
      controller != static_cast<int>(MpSlotController::AI)) {
    if (error) *error = "bad controller";
    return false;
  }
  MpLobbySlot &s = lobby->slots[slot];
  if (s.controller == static_cast<uint8_t>(MpSlotController::Human)) {
    if (error) *error = "human slot occupied";
    return false;
  }
  if (s.controller == static_cast<uint8_t>(controller)) {
    MpProtocol::RefreshLobbyCounts(lobby);
    return true;
  }
  s.controller = static_cast<uint8_t>(controller);
  s.client_id = 0;
  s.ready = 0;
  if (controller == static_cast<int>(MpSlotController::AI)) {
    s.ready = 1;
    if (s.name.empty()) s.name = "AI";
    if (s.ai_face < 1 || s.ai_face > 11) {
      s.ai_face = static_cast<uint8_t>((slot % 11) + 1);
    }
  } else {
    s.name.clear();
  }
  if (s.team > 3) s.team = static_cast<uint8_t>(slot % 4);
  if (s.color > 3) s.color = static_cast<uint8_t>(slot % 4);
  EnsureUniqueColors(lobby);
  MpProtocol::RefreshLobbyCounts(lobby);
  return true;
}

bool
LobbyRules::SetSlotTeam(MpLobbyState *lobby, int slot, int team,
                        std::string *error) {
  if (lobby == nullptr) { if (error) *error = "no lobby"; return false; }
  if (lobby->started) { if (error) *error = "match started"; return false; }
  if (slot < 0 || slot >= 4 || team < 0 || team > 3) {
    if (error) *error = "bad slot/team";
    return false;
  }
  if (slot >= static_cast<int>(lobby->slots.size()) ||
      !IsActiveSlot(lobby->slots[slot])) {
    if (error) *error = "inactive slot";
    return false;
  }
  lobby->slots[slot].team = static_cast<uint8_t>(team);
  return true;
}

bool
LobbyRules::SetSlotAiFace(MpLobbyState *lobby, int slot, int face,
                          std::string *error) {
  if (lobby == nullptr) { if (error) *error = "no lobby"; return false; }
  if (lobby->started) { if (error) *error = "match started"; return false; }
  if (slot < 0 || slot >= 4 || face < 1 || face > 11) {
    if (error) *error = "bad slot/face";
    return false;
  }
  if (slot >= static_cast<int>(lobby->slots.size())) {
    if (error) *error = "bad slot";
    return false;
  }
  if (lobby->slots[slot].controller !=
      static_cast<uint8_t>(MpSlotController::AI)) {
    if (error) *error = "slot is not AI";
    return false;
  }
  lobby->slots[slot].ai_face = static_cast<uint8_t>(face);
  return true;
}

bool
LobbyRules::SetSlotColor(MpLobbyState *lobby, int slot, int color,
                         std::string *error) {
  if (lobby == nullptr) { if (error) *error = "no lobby"; return false; }
  if (lobby->started) { if (error) *error = "match started"; return false; }
  if (slot < 0 || slot >= 4 || color < 0 || color > 3) {
    if (error) *error = "bad slot/color";
    return false;
  }
  if (slot >= static_cast<int>(lobby->slots.size()) ||
      !IsActiveSlot(lobby->slots[slot])) {
    if (error) *error = "inactive slot";
    return false;
  }
  uint8_t old = lobby->slots[slot].color;
  if (old == static_cast<uint8_t>(color)) return true;
  for (size_t i = 0; i < lobby->slots.size(); i++) {
    if (static_cast<int>(i) == slot) continue;
    if (!IsActiveSlot(lobby->slots[i])) continue;
    if (lobby->slots[i].color == static_cast<uint8_t>(color)) {
      lobby->slots[i].color = old;
      break;
    }
  }
  lobby->slots[slot].color = static_cast<uint8_t>(color);
  return true;
}

int
LobbyRules::PlayerIndexForSlot(const MpLobbyState &lobby, int slot) {
  if (slot < 0 || slot >= static_cast<int>(lobby.slots.size())) return -1;
  if (!IsActiveSlot(lobby.slots[slot])) return -1;
  int idx = 0;
  for (int i = 0; i < slot && i < static_cast<int>(lobby.slots.size()); i++) {
    if (IsActiveSlot(lobby.slots[i])) idx++;
  }
  return idx;
}

int
LobbyRules::SlotForPlayerIndex(const MpLobbyState &lobby, int player_index) {
  if (player_index < 0) return -1;
  int idx = 0;
  for (int i = 0; i < static_cast<int>(lobby.slots.size()); i++) {
    if (!IsActiveSlot(lobby.slots[i])) continue;
    if (idx == player_index) return i;
    idx++;
  }
  return -1;
}

}  // namespace freeserf
