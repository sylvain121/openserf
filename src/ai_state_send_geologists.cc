/*
 * ai_state_send_geologists.cc - AI geologist dispatch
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
#include "src/inventory.h"
#include "src/flag.h"

static bool
flag_near_mountains(MapPos pos, PMap map, unsigned int radius) {
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos check = map->pos_add_spirally(pos, r);
    Map::Terrain t = map->type_up(check);
    if (t >= Map::TerrainTundra0 && t <= Map::TerrainSnow0) return true;
  }
  return false;
}

AIStateSendGeologists::AIStateSendGeologists() {}

void
AIStateSendGeologists::update(AI *ai, Game *game,
                              Player *player, int tick_diff) {
  (void)tick_diff;

  if (ai->phase_ < BuildingPhase::PHASE_4_MINERALS) {
    kill();
    return;
  }

  Game::ListInventories inventories = game->get_player_inventories(player);
  if (inventories.empty()) {
    kill();
    return;
  }

  PMap map = game->get_map();
  int sent = 0;

  for (Inventory *inv : inventories) {
    int bld_idx = inv->get_building_index();
    if (bld_idx < 0) continue;
    Building *inv_building = game->get_building(
      static_cast<unsigned int>(bld_idx));
    if (!inv_building) continue;

    MapPos inv_pos = inv_building->get_position();
    for (unsigned int r = 3; r < 120; r++) {
      MapPos pos = map->pos_add_spirally(inv_pos, r);
      if (!map->has_flag(pos)) continue;

      Flag *flag = game->get_flag_at_pos(pos);
      if (flag == nullptr) continue;
      if (flag->get_owner() != player->get_index()) continue;

      if (!flag_near_mountains(pos, map, 8)) continue;

      if (game->send_geologist(flag)) {
        sent++;
        if (sent >= 2) {
          kill();
          return;
        }
      }
    }
  }

  kill();
}
