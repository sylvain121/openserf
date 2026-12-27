/*
 * ai_state_destroy_useless.cc - AI demolish useless buildings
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
#include "src/building.h"
#include "src/map.h"

AIStateDestroyUseless::AIStateDestroyUseless()
  : building_progress_tracker_() {}

void
AIStateDestroyUseless::update(AI *ai, Game *game,
                               Player *player, int tick_diff) {
  (void)ai;
  (void)tick_diff;

  /* First pass: check incomplete buildings for progress stalls.
     If a building hasn't progressed in 15000 ticks (~5 min at 2x speed),
     demolish it to free up a building slot for retrying elsewhere.
     Increased from 3000 to 15000 to avoid premature demolition of
     slow-progress buildings (long resource delivery chains). */
  const int STALL_THRESHOLD_TICKS = 15000;
  
  {
    Game::ListBuildings buildings = game->get_player_buildings(player);
    
    for (Building *building : buildings) {
      if (building->is_done()) continue;
      if (building->is_burning()) continue;
      
      unsigned int idx = building->get_index();
      int current_progress = building->get_progress();
      
      /* Track progress over time */
      if (building_progress_tracker_.find(idx) == building_progress_tracker_.end()) {
        building_progress_tracker_[idx] = {current_progress, 0};
        continue;
      }
      
      auto &tracker = building_progress_tracker_[idx];
      if (current_progress != tracker.first) {
        /* Progress changed, reset stall counter */
        tracker.first = current_progress;
        tracker.second = 0;
      } else {
        /* No progress, increment stall counter */
        tracker.second += tick_diff;
        
        if (tracker.second >= STALL_THRESHOLD_TICKS) {
          /* Building stalled for too long, demolish it */
          MapPos pos = building->get_position();
          Log::Info["ai"] << "DestroyUseless: demolished stalled "
                          << building->get_type() << " at progress "
                          << current_progress << " after "
                          << tracker.second << " ticks";
          game->demolish_building(pos, player);
          building_progress_tracker_.erase(idx);
          return;  /* Only demolish one per tick, avoid iterator invalidation */
        }
      }
    }
  }
  
  /* Clean up tracker for demolished buildings */
  std::vector<unsigned int> to_erase;
  for (auto &entry : building_progress_tracker_) {
    unsigned int idx = entry.first;
    Building *bld = game->get_building(idx);
    if (bld == nullptr || bld->is_burning()) {
      to_erase.push_back(idx);
    }
  }
  for (unsigned int idx : to_erase) {
    building_progress_tracker_.erase(idx);
  }

  /* Second pass: check completed buildings for resource/location issues */
  {
    Game::ListBuildings buildings = game->get_player_buildings(player);
    
    for (Building *building : buildings) {
    if (!building->is_done()) continue;
    if (building->is_burning()) continue;

    Building::Type type = building->get_type();
    MapPos pos = building->get_position();
    PMap map = game->get_map();

    if (type == Building::TypeStonecutter) {
      bool found_stone = false;
      for (unsigned int r = 0; r < 48; r++) {
        MapPos check = map->pos_add_spirally(pos, r);
        Map::Object obj = map->get_obj(check);
        if (obj == Map::ObjectStone ||
            (obj >= Map::ObjectStone0 && obj <= Map::ObjectStone7)) {
          found_stone = true;
          break;
        }
      }
      if (!found_stone) {
        game->demolish_building(pos, player);
        break;
      }
    }

    if (type == Building::TypeFisher) {
      int water = 0;
      for (unsigned int r = 1; r <= 12; r++) {
        MapPos check = map->pos_add_spirally(pos, r);
        if (map->type_up(check) <= Map::TerrainWater3 ||
            map->type_down(check) <= Map::TerrainWater3) {
          water++;
        }
      }
      if (water == 0) {
        game->demolish_building(pos, player);
        break;
      }
    }

    if (type == Building::TypeLumberjack) {
      bool found_tree = false;
      for (unsigned int r = 1; r <= 20; r++) {
        MapPos check = map->pos_add_spirally(pos, r);
        Map::Object obj = map->get_obj(check);
        if ((obj >= Map::ObjectTree0 && obj <= Map::ObjectWaterTree3) ||
            obj == Map::ObjectDeadTree ||
            obj == Map::ObjectNewPine ||
            obj == Map::ObjectNewTree) {
          found_tree = true;
          break;
        }
      }
      if (!found_tree) {
        game->demolish_building(pos, player);
        break;
      }
    }

    if (building->get_flag_index() == 0) continue;
    Flag *flag = game->get_flag(building->get_flag_index());
    if (flag != nullptr && flag->paths() == 0) {
      game->demolish_building(pos, player);
      break;
    }

      /* Only check one building per tick to spread work */
      break;
    }
  }

  kill();
}
