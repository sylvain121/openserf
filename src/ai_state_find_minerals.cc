/*
 * ai_state_find_minerals.cc - AI mineral prospecting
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

static Building::Type
mineral_to_mine_type(Map::Minerals mineral) {
  switch (mineral) {
    case Map::MineralsCoal:  return Building::TypeCoalMine;
    case Map::MineralsIron:  return Building::TypeIronMine;
    case Map::MineralsGold:  return Building::TypeGoldMine;
    case Map::MineralsStone: return Building::TypeStoneMine;
    default:                 return Building::TypeNone;
  }
}

static Resource::Type
mineral_to_resource(Map::Minerals mineral) {
  switch (mineral) {
    case Map::MineralsCoal:  return Resource::TypeCoal;
    case Map::MineralsIron:  return Resource::TypeIronOre;
    case Map::MineralsGold:  return Resource::TypeGoldOre;
    case Map::MineralsStone: return Resource::TypeStone;
    default:                 return Resource::TypeNone;
  }
}

AIStateFindMinerals::AIStateFindMinerals() {}

void
AIStateFindMinerals::update(AI *ai, Game *game,
                             Player *player, int tick_diff) {
  (void)tick_diff;

  /* Only build mines in Phase 4+ (confirmed minerals) */
  if (ai->phase_ < BuildingPhase::PHASE_4_MINERALS) {
    kill();
    return;
  }

  PMap map = game->get_map();
  Game::ListInventories inventories = game->get_player_inventories(player);

  for (Inventory *inv : inventories) {
    int bld_idx = inv->get_building_index();
    if (bld_idx < 0) continue;
    Building *inv_building = game->get_building(
      static_cast<unsigned int>(bld_idx));
    if (!inv_building) continue;
    MapPos inv_pos = inv_building->get_position();

    /* Search for minerals near this inventory using spiral pattern */
    int max_radius = 300 + (ai->get_personality().smartness * 50);
    for (unsigned int r = 5; r < static_cast<unsigned int>(max_radius); r++) {
      MapPos pos = map->pos_add_spirally(inv_pos, r);

      bool confirmed = false;
      for (const AI::MineralSpot &s : ai->mineral_memory_) {
        if (s.pos == pos && s.confirmed) {
          confirmed = true;
          break;
        }
      }

      if (!confirmed) {
        if (ai->get_personality().smartness == 0) {
          Map::Minerals mineral = map->get_res_type(pos);
          if (mineral == Map::MineralsNone) continue;
          AI::MineralSpot tmp;
          tmp.pos = pos;
          tmp.confirmed = true;
          tmp.type = mineral_to_resource(mineral);
          ai->mineral_memory_.push_back(tmp);
          confirmed = true;
        } else {
          continue;
        }
      }

      Map::Minerals mineral = map->get_res_type(pos);
      if (mineral == Map::MineralsNone) continue;

      /* Build a flag at the mineral spot for geologist/miner access */
      bool had_flag = map->has_flag(pos);
      if (!had_flag && game->can_build_flag(pos, player)) {
        game->build_flag(pos, player);
      }

      /* Try to build a mine adjacent to the flag.
         Building at mine_pos creates flag at move_down_right(mine_pos).
         We want the mine's flag at `pos`, so mine_pos = move_up_left(pos).
         Respect the active building site cap and register built mines
         so the AI tracks them for dependency checks. */
      Building::Type mine_type = mineral_to_mine_type(mineral);
      if (mine_type != Building::TypeNone && ai->can_start_building()) {
        MapPos mine_pos = map->move_up_left(pos);
        if (game->can_build_building(mine_pos, mine_type, player)) {
          game->build_building(mine_pos, mine_type, player);
          /* Register the mine in active_buildings_ so the AI knows
             about it for dependency checks and site cap tracking */
          Building *built = game->get_building_at_pos(mine_pos);
          if (built != nullptr) {
            ai->add_active_building(built->get_index());
          }
        }
      }

      /* Link the flag to the road network */
      if (!had_flag) {
        Flag *flag = game->get_flag_at_pos(pos);
        if (flag != nullptr) {
          /* Check if flag already has path (linked by mine building) */
          if (flag->paths() == 0) {
            ai->link_flag(flag);
          }
        }
      }

      /* Memorize this spot */
      AI::MineralSpot spot;
      spot.pos = pos;
      spot.confirmed = true;
      spot.type = mineral_to_resource(mineral);
      ai->mineral_memory_.push_back(spot);
    }
  }

  kill();
}
