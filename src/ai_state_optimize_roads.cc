/*
 * ai_state_optimize_roads.cc - AI road optimization
 *
 * Copyright (C) 2024  FreeSerf contributors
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

#include "src/ai.h"
#include "src/ai_state.h"
#include "src/game.h"
#include "src/player.h"
#include "src/map.h"

static bool
add_intermediate_flag_on_path(MapPos start, Direction dir, Game *game,
                              Player *player) {
  PMap map = game->get_map();
  MapPos pos = start;
  int steps = 0;

  while (steps < 16) {
    if (!map->has_path(pos, dir)) break;
    pos = map->move(pos, dir);
    steps++;
    if (map->has_flag(pos)) break;
  }

  if (steps <= 8) return false;

  int mid = steps / 2;
  pos = start;
  for (int i = 0; i < mid; i++) {
    pos = map->move(pos, dir);
  }

  if (map->has_flag(pos)) return false;
  if (map->has_building(pos)) return false;
  if (!game->can_build_flag(pos, player)) return false;

  return game->build_flag(pos, player);
}

AIStateOptimizeRoads::AIStateOptimizeRoads() {}

void
AIStateOptimizeRoads::update(AI *ai, Game *game,
                             Player *player, int tick_diff) {
  (void)ai;
  (void)tick_diff;

  PMap map = game->get_map();
  const MapGeometry &geom = map->geom();
  for (MapPos pos : geom) {
    if (!map->has_flag(pos)) continue;
    Flag *flag = game->get_flag_at_pos(pos);
    if (flag == nullptr) continue;
    if (flag->get_owner() != player->get_index()) continue;

    for (int dir = 0; dir < 6; dir++) {
      Direction direction = static_cast<Direction>(dir);
      if (!flag->has_path(direction)) continue;
      if (flag->length_category(direction) < 3) continue;
      if (add_intermediate_flag_on_path(pos, direction, game, player)) {
        kill();
        return;
      }
    }
  }

  kill();
}
