/*
 * * multiplayer-match.cc - Shared multiplayer match creation helpers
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
#include "src/multiplayer-match.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "src/building.h"
#include "src/game.h"
#include "src/random.h"
#include "src/mission.h"

namespace freeserf {

static const Player::Color def_color[] = {
  {0x00, 0xe3, 0xe3},
  {0xcf, 0x63, 0x63},
  {0xdf, 0x7f, 0xef},
  {0xef, 0xef, 0x8f}
};

bool
PlaceAllCastles(PGame g, std::string *error) {
  if (!g) {
    if (error) *error = "No game";
    return false;
  }
  PMap map = g->get_map();
  if (!map) {
    if (error) *error = "No map";
    return false;
  }
  unsigned int tiles = map->geom().tile_count();
  Random rnd;
  int active_players = 0;
  for (unsigned int i = 0; i < GAME_MAX_PLAYER_COUNT; i++) {
    if (g->get_player(i) != nullptr) active_players++;
  }
  int map_span = static_cast<int>(map->geom().cols() + map->geom().rows());
  int base_distance = map_span / (2 * std::max(2, active_players));
  base_distance = std::max(30, std::min(80, base_distance));
  const int distance_weight = 5;

  for (unsigned int i = 0; i < GAME_MAX_PLAYER_COUNT; i++) {
    Player *p = g->get_player(i);
    if (p == nullptr) continue;
    if (p->has_castle()) continue;

    /* Try random positions first, evaluating resource quality */
    bool placed = false;
    MapPos best_pos = 0;
    int best_score = std::numeric_limits<int>::min();

    for (int pass = 0; pass < 2 && !placed; pass++) {
      int min_distance = (pass == 0) ? base_distance : 0;
      for (unsigned int attempt = 0; attempt < 2000; attempt++) {
        unsigned int r = (static_cast<unsigned int>(rnd.random()) << 16)
                       | rnd.random();
        MapPos pos = static_cast<MapPos>(r % tiles);
        if (!g->can_build_castle(pos, p)) continue;
        int min_dist = std::numeric_limits<int>::max();
        for (unsigned int j = 0; j < GAME_MAX_PLAYER_COUNT; j++) {
          if (j == i) continue;
          Player *other = g->get_player(j);
          if (other == nullptr) continue;
          if (!other->has_castle()) continue;
          Building *castle =
              g->get_building(other->get_castle_building_index());
          if (castle == nullptr) continue;
          if (castle->get_type() != Building::TypeCastle) continue;
          MapPos other_pos = castle->get_position();
          int dx = map->dist_x(pos, other_pos);
          int dy = map->dist_y(pos, other_pos);
          int dist = std::abs(dx) + std::abs(dy);
          if (dist < min_dist) min_dist = dist;
        }
        if (min_dist < min_distance) continue;
        int score = g->evaluate_castle_position(pos) +
                    (min_dist * distance_weight);
        if (score > best_score) {
          best_score = score;
          best_pos = pos;
          placed = true;
        }
      }
    }

    /* Exhaustive fallback with resource evaluation */
    for (int pass = 0; pass < 2 && !placed; pass++) {
      int min_distance = (pass == 0) ? base_distance : 0;
      for (MapPos pos = 0; pos < tiles; pos++) {
        if (!g->can_build_castle(pos, p)) continue;
        int min_dist = std::numeric_limits<int>::max();
        for (unsigned int j = 0; j < GAME_MAX_PLAYER_COUNT; j++) {
          if (j == i) continue;
          Player *other = g->get_player(j);
          if (other == nullptr) continue;
          if (!other->has_castle()) continue;
          Building *castle =
              g->get_building(other->get_castle_building_index());
          if (castle == nullptr) continue;
          if (castle->get_type() != Building::TypeCastle) continue;
          MapPos other_pos = castle->get_position();
          int dx = map->dist_x(pos, other_pos);
          int dy = map->dist_y(pos, other_pos);
          int dist = std::abs(dx) + std::abs(dy);
          if (dist < min_dist) min_dist = dist;
        }
        if (min_dist < min_distance) continue;
        int score = g->evaluate_castle_position(pos) +
                    (min_dist * distance_weight);
        if (score > best_score) {
          best_score = score;
          best_pos = pos;
          placed = true;
        }
      }
    }

    if (placed) {
      if (!g->build_castle(best_pos, p)) {
        if (error) *error = "Failed to place castle";
        return false;
      }
    } else {
      if (error) *error = "No castle position for all players";
      return false;
    }
  }
  return true;
}

bool
CreateMatchGame(const MpLobbyState &lobby, PGame *game, std::string *error) {
  if (game == nullptr) {
    if (error) *error = "no game out param";
    return false;
  }
  game->reset();
  MpLobbyState normalized = lobby;
  MpProtocol::RefreshLobbyCounts(&normalized);
  if (!MpProtocol::ValidateLobbyState(normalized)) {
    if (error) *error = "invalid lobby settings";
    return false;
  }
  unsigned int total = 0;
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    const MpLobbySlot &s = normalized.slots[i];
    if (s.controller == static_cast<uint8_t>(MpSlotController::Closed) ||
        s.controller == static_cast<uint8_t>(MpSlotController::Open)) {
      continue;
    }
    if (s.controller == static_cast<uint8_t>(MpSlotController::Human)) {
      bool local_host_slot = (normalized.host_client_id == 0 && i == 0 &&
          s.client_id == 0);
      if (s.client_id == 0 && !local_host_slot) {
        if (error) *error = "human slot not occupied";
        return false;
      }
    }
    total++;
  }
  if (total < 1 || total > GAME_MAX_PLAYER_COUNT) {
    if (error) *error = "invalid player count";
    return false;
  }

  PGameInfo game_info(new GameInfo(Random()));
  game_info->remove_all_players();
  unsigned int map_size = normalized.map_size;
  if (map_size < 3 || map_size > 10) map_size = 7;
  game_info->set_map_size(map_size);
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    const MpLobbySlot &s = normalized.slots[i];
    if (s.controller == static_cast<uint8_t>(MpSlotController::Closed) ||
        s.controller == static_cast<uint8_t>(MpSlotController::Open)) {
      continue;
    }
    bool is_ai = (s.controller == static_cast<uint8_t>(MpSlotController::AI));
    unsigned int face = 12;
    if (is_ai) {
      face = s.ai_face;
      if (face < 1 || face > 11) {
        face = static_cast<unsigned int>((i % 11) + 1);
      }
    }
    unsigned int cidx = s.color;
    if (cidx > 3) cidx = static_cast<unsigned int>(i % 4);
    Player::Color color = def_color[cidx];
    int team = static_cast<int>(s.team);
    if (team < 0 || team > 3) team = static_cast<int>(i % 4);
    game_info->add_player(face, color, 20, 30, 40, team);
  }

  PGame new_game = game_info->instantiate();
  if (!new_game) {
    if (error) *error = "Failed to create game";
    return false;
  }

  /* Ensure teams are applied on actual players in compact order. */
  unsigned int player_index = 0;
  for (size_t i = 0; i < normalized.slots.size(); i++) {
    const MpLobbySlot &s = normalized.slots[i];
    if (s.controller == static_cast<uint8_t>(MpSlotController::Closed) ||
        s.controller == static_cast<uint8_t>(MpSlotController::Open)) {
      continue;
    }
    int team = static_cast<int>(s.team);
    if (team < 0 || team > 3) team = static_cast<int>(i % 4);
    new_game->set_player_team(player_index, team);
    player_index++;
  }

  std::string place_error;
  if (!PlaceAllCastles(new_game, &place_error)) {
    if (error) *error = "Castle placement failed: " + place_error;
    return false;
  }

  *game = new_game;
  return true;
}

}  // namespace freeserf
