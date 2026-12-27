/*
 * ai_state_build_building.cc - AI building placement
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
#include "src/map-geometry.h"
#include "src/flag.h"

#include <cstdlib>
#include <cstring>

#include "src/log.h"

/* Check if a map position touches water (either up or down terrain) */
static bool
has_water_at(MapPos pos, PMap map) {
  return (map->type_up(pos) <= Map::TerrainWater3 ||
          map->type_down(pos) <= Map::TerrainWater3);
}

/* Count nearby enemy buildings (spiral search) */
static int
count_enemy_buildings_nearby(MapPos pos, PMap map, Game *game,
                             unsigned int player_index, unsigned int radius) {
  int count = 0;
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos p = map->pos_add_spirally(pos, r);
    if (!map->has_building(p)) continue;
    
    Building *bld = game->get_building_at_pos(p);
    if (bld == nullptr || bld->get_owner() == player_index) continue;
    if (bld->is_burning()) continue;
    
    /* Count enemy buildings */
    count++;
  }
  return count;
}

/* Count water tiles within `radius` spiral steps of `pos` */
static int
count_water_nearby(MapPos pos, PMap map, unsigned int radius) {
  int count = 0;
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos p = map->pos_add_spirally(pos, r);
    if (has_water_at(p, map)) {
      count++;
    }
  }
  return count;
}

/* Count living trees (all species) within `radius` spiral steps */
static int
count_trees_nearby(MapPos pos, PMap map, unsigned int radius) {
  int count = 0;
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos p = map->pos_add_spirally(pos, r);
    Map::Object obj = map->get_obj(p);
    if ((obj >= Map::ObjectTree0 && obj <= Map::ObjectWaterTree3) ||
        obj == Map::ObjectDeadTree ||
        obj == Map::ObjectNewPine ||
        obj == Map::ObjectNewTree) {
      count++;
    }
  }
  return count;
}

/* Count the player's own buildings of a specific type within `radius` steps */
static int
count_buildings_of_type_nearby(MapPos pos, Building::Type type,
                               PMap map, Game *game,
                               unsigned int player_index,
                               unsigned int radius) {
  int count = 0;
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos p = map->pos_add_spirally(pos, r);
    if (!map->has_building(p)) continue;
    Building *bld = game->get_building_at_pos(p);
    if (bld == nullptr || bld->get_owner() != player_index) continue;
    if (bld->is_burning()) continue;
    if (bld->get_type() == type) {
      count++;
    }
  }
  return count;
}

/* Count stone boulders within `radius` spiral steps */
static int
count_stone_nearby(MapPos pos, PMap map, unsigned int radius) {
  int count = 0;
  for (unsigned int r = 1; r <= radius; r++) {
    MapPos p = map->pos_add_spirally(pos, r);
    Map::Object obj = map->get_obj(p);
    if ((obj >= Map::ObjectStone0 && obj <= Map::ObjectSandstone1) ||
        obj == Map::ObjectStone || obj == Map::ObjectSandstone3) {
      count++;
    }
  }
  return count;
}

/* Map building type to mineral type for mine placement */
static Map::Minerals
mine_type_to_mineral(Building::Type type) {
  switch (type) {
    case Building::TypeCoalMine:  return Map::MineralsCoal;
    case Building::TypeIronMine:  return Map::MineralsIron;
    case Building::TypeGoldMine:  return Map::MineralsGold;
    case Building::TypeStoneMine: return Map::MineralsStone;
    default:                      return Map::MineralsNone;
  }
}

/* Score a candidate building position based on building type and
   strategic weights. Higher score = better location. */
static int
score_position(MapPos pos, Building::Type type, PMap map,
               Game *game = nullptr, const Player *player = nullptr,
               AI *ai = nullptr) {
  MapPos flag_pos = map->move_down_right(pos);

  switch (type) {
    case Building::TypeFisher: {
      /* Fisher needs water nearby */
      int water_count = count_water_nearby(flag_pos, map, 12);
      if (water_count == 0) return -100000;
      return water_count * 8;
    }

    case Building::TypeBoatbuilder:
      /* Boatbuilder needs water nearby */
      return count_water_nearby(flag_pos, map, 6) * 6;

    case Building::TypeLumberjack:
      /* Prefer areas with many trees */
      return count_trees_nearby(pos, map, 15) * 2;

    case Building::TypeForester:
      /* Forester needs open space (few trees) */
      return -count_trees_nearby(pos, map, 15) * 3;

    case Building::TypeStonecutter:
      /* Prefer areas with stone boulders */
      return count_stone_nearby(pos, map, 20) * 2;

    case Building::TypeSawmill:
      /* Sawmill benefits from being near lumber supply */
      return count_trees_nearby(pos, map, 18) * 2;

    case Building::TypeFarm: {
      /* Farm prefers flat, open terrain and water nearby for irrigation */
      int water_count = count_water_nearby(flag_pos, map, 8);
      /* Prefer locations away from too many trees */
      int tree_count = count_trees_nearby(pos, map, 12);
      return water_count * 3 - tree_count * 1;
    }

    case Building::TypeMill: {
      /* Mill should be near a Farm (wheat input).
         w_econ boosts proximity bonus for efficient logistics. */
      int score = 2;
      float w_econ = (ai != nullptr) ? ai->get_weight_econ() : 0.5f;
      if (game != nullptr) {
        int farm_count = count_buildings_of_type_nearby(
            pos, Building::TypeFarm, map, game, player->get_index(), 20);
        score += farm_count * static_cast<int>(8 * (0.5f + w_econ));
      }
      return score;
    }

    case Building::TypeBaker: {
      /* Baker should be near a Mill (flour input).
         w_econ boosts supply-chain proximity priority. */
      int score = 1;
      float w_econ = (ai != nullptr) ? ai->get_weight_econ() : 0.5f;
      if (game != nullptr) {
        int mill_count = count_buildings_of_type_nearby(
            pos, Building::TypeMill, map, game, player->get_index(), 20);
        score += mill_count * static_cast<int>(8 * (0.5f + w_econ));
        int farm_count = count_buildings_of_type_nearby(
            pos, Building::TypeFarm, map, game, player->get_index(), 25);
        score += farm_count * static_cast<int>(3 * (0.5f + w_econ));
      }
      return score;
    }

    case Building::TypePigFarm: {
      /* Pig farm prefers open space with few trees, near a Farm.
         w_econ rewards efficient input proximity. */
      int tree_count = count_trees_nearby(pos, map, 12);
      int score = 10 - tree_count * 1;
      float w_econ = (ai != nullptr) ? ai->get_weight_econ() : 0.5f;
      if (game != nullptr) {
        int farm_count = count_buildings_of_type_nearby(
            pos, Building::TypeFarm, map, game, player->get_index(), 20);
        score += farm_count * static_cast<int>(6 * (0.5f + w_econ));
      }
      return score;
    }

    case Building::TypeButcher: {
      /* Butcher should be near a PigFarm (pig input).
         w_econ strengthens input-proximity placement. */
      int score = 1;
      float w_econ = (ai != nullptr) ? ai->get_weight_econ() : 0.5f;
      if (game != nullptr) {
        int pigfarm_count = count_buildings_of_type_nearby(
            pos, Building::TypePigFarm, map, game, player->get_index(), 20);
        score += pigfarm_count * static_cast<int>(8 * (0.5f + w_econ));
      }
      return score;
    }

    case Building::TypeSteelSmelter: {
      /* Steel smelter prefers central location (no terrain preference) */
      return 3;
    }

    case Building::TypeToolMaker: {
      /* Tool maker has no terrain preference */
      return 2;
    }

    case Building::TypeWeaponSmith: {
      /* Weapon smith has no terrain preference */
      return 2;
    }

    case Building::TypeGoldSmelter: {
      /* Gold smelter has no terrain preference */
      return 2;
    }

    case Building::TypeStock: {
      /* Stock (warehouse) prefers central location with good connectivity */
      return 3;
    }

    case Building::TypeCoalMine:
    case Building::TypeIronMine:
    case Building::TypeGoldMine:
    case Building::TypeStoneMine: {
      /* Prefer positions with matching mineral deposit */
      Map::Minerals want = mine_type_to_mineral(type);
      Map::Minerals have = map->get_res_type(pos);
      return (have == want) ? 20 : 0;
    }

    case Building::TypeHut:
    case Building::TypeTower:
    case Building::TypeFortress: {
      /* Military buildings: prefer frontier locations with nearby enemies.
         Strategic weights modulate placement style:
         - w_expand: push toward frontier (more enemy-proximity bonus)
         - w_mil: prefer defensible positions near enemy
         - w_risk: forward positions (higher enemy bonus regardless of safety) */
      int score = 5;  /* Base score */
      
      if (game != nullptr && player != nullptr) {
        AI *aip = (ai != nullptr) ? ai : nullptr;
        float w_expand = aip ? aip->get_weight_expand() : 0.5f;
        float w_mil = aip ? aip->get_weight_mil() : 0.5f;
        float w_risk = aip ? aip->get_weight_risk() : 0.5f;
        int enemy_mult = 5 + static_cast<int>(w_expand * 3 + w_mil * 2);
        /* Bonus for nearby enemy buildings */
        int enemies = count_enemy_buildings_nearby(
            pos, map, const_cast<Game*>(game), player->get_index(), 20);
        score += enemies * enemy_mult;
        /* Risk bonus: w_risk adds a flat bonus for forward positions
           (positions with at least 1 nearby enemy) */
        if (enemies > 0) {
          score += static_cast<int>(w_risk * 8);
        }
      }
      
      return score;
    }

    default:
      return 0;
  }
}

AIStateBuildBuilding::AIStateBuildBuilding(Building::Type type)
  : type_(type)
  , searching_(false)
  , built_(false)
  , built_linked_(false)
  , built_pos_(bad_map_pos)
  , building_index_(0)
  , tracked_(false) {}

void
AIStateBuildBuilding::update(AI *ai, Game *game,
                              Player *player, int tick_diff) {
  (void)tick_diff;

  if (!searching_) {
    searching_ = true;
    Log::Info["ai"] << "BuildBuilding: type=" << type_;
    PMap map = game->get_map();
    Game::ListInventories inventories = game->get_player_inventories(player);

    if (inventories.empty()) { kill(); return; }

    Inventory *inv = inventories.front();
    int bld_idx = inv->get_building_index();
    if (bld_idx < 0) { kill(); return; }
    Building *inv_building = game->get_building(
      static_cast<unsigned int>(bld_idx));
    if (!inv_building) { kill(); return; }
    MapPos inv_pos = inv_building->get_position();

    /* Search outward in a spiral, scoring each valid position.
       Build at the best-scoring position. */
    MapPos best_pos = bad_map_pos;
    int best_score = -999999;
    unsigned int first_valid_r = 0;

    int max_radius = 120 + (ai->get_personality().smartness * 40);
    for (unsigned int r = 2; r < static_cast<unsigned int>(max_radius); r++) {
      MapPos pos = map->pos_add_spirally(inv_pos, r);

      if (!game->can_build_building(pos, type_, player)) continue;

      if (first_valid_r == 0) {
        first_valid_r = r;
      }

       int score = score_position(pos, type_, map, game, player, ai);
       if (score > best_score) {
         best_score = score;
         best_pos = pos;
       }
    }

    /* For environment-dependent buildings, require suitable location */
    if (best_pos != bad_map_pos) {
      if (type_ == Building::TypeFisher && best_score <= 0) {
        Log::Info["ai"] << "BuildBuilding: no water for Fisher, marking failed";
        ai->mark_building_failed(Building::TypeFisher);
        kill();
        return;
      }

      if (game->build_building(best_pos, type_, player)) {
        built_pos_ = best_pos;
        built_ = true;

        /* Find the building we just placed and track it */
        PMap map2 = game->get_map();
        if (map2->has_building(best_pos)) {
          Building *bld = game->get_building_at_pos(best_pos);
          if (bld != nullptr) {
            building_index_ = bld->get_index();
            ai->add_active_building(building_index_);
            tracked_ = true;
            Log::Info["ai"] << "BuildBuilding: placed type=" << type_
                            << " idx=" << building_index_;
          }
        }
      }
    }

    if (!built_) {
      Log::Info["ai"] << "BuildBuilding: no valid position for type=" << type_
                      << ", marking failed";
      ai->mark_building_failed(type_);
      kill();
      return;
    }
  }

  if (built_ && !built_linked_) {
    built_linked_ = true;
    /* Connect the building's flag to the road network */
    PMap map = game->get_map();
    MapPos flag_pos = map->move_down_right(built_pos_);
    Flag *flag = game->get_flag_at_pos(flag_pos);

    if (flag != nullptr) {
      ai->link_flag(flag);
    }

    kill();
    return;
  }

  kill();
}
