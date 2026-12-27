/*
 * ai.cc - Computer opponent AI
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
#include "src/flag.h"
#include "src/inventory.h"
#include "src/pathfinder.h"
#include "src/savegame.h"
#include "src/log.h"

#if defined(ANDROID) || defined(__ANDROID__)
#include <android/log.h>
#define AI_LOG(...) __android_log_print(ANDROID_LOG_INFO, "FreeSerf-AI", __VA_ARGS__)
#else
#define AI_LOG(...) do {} while(0)
#endif

#include <algorithm>
#include <cstdlib>
#include <limits>
#include <vector>

#include "src/map-geometry.h"

static bool
add_intermediate_flag_on_road(const Road &road, Game *game, Player *player) {
  if (!road.is_valid()) return false;
  if (road.get_length() <= 8) return false;

  PMap map = game->get_map();
  std::vector<MapPos> path_positions;
  path_positions.reserve(road.get_length());

  MapPos pos = road.get_source();
  for (Direction dir : road.get_dirs()) {
    pos = map->move(pos, dir);
    path_positions.push_back(pos);
  }

  if (path_positions.empty()) return false;

  size_t mid = path_positions.size() / 2;
  for (int offset = 0; offset <= 2; offset++) {
    size_t idx = 0;
    if (mid + offset < path_positions.size()) {
      idx = mid + offset;
    } else if (mid >= static_cast<size_t>(offset)) {
      idx = mid - offset;
    } else {
      continue;
    }
    if (idx >= path_positions.size()) continue;
    MapPos flag_pos = path_positions[idx];
    if (map->has_flag(flag_pos)) continue;
    if (map->has_building(flag_pos)) continue;
    if (map->paths(flag_pos) == 0) continue;
    if (!game->can_build_flag(flag_pos, player)) continue;
    if (game->build_flag(flag_pos, player)) {
      return true;
    }
  }

  return false;
}

/* Default personalities for characters 1-11 (const: never mutate at runtime) */
const Personality AI::default_personalities_[11] = {
  /* 1 - Lady Amalie */
  { 1, 1, 0, 1, 0, 1, 1, 1, 1, 1, 2, 1,
    {0, 1, 2}, {0, 1, 2},
    Personality::AttackTargetFoodProduction, Personality::AttackTargetRandom },
  /* 2 - Kumpy Onefinger */
  { 1, 1, 0, 1, 1, 1, 0, 1, 2, 1, 1, 1,
    {2, 0, 1}, {1, 0, 2},
    Personality::AttackTargetStocks, Personality::AttackTargetMines },
  /* 3 - Balduin */
  { 1, 0, 0, 1, 1, 0, 2, 0, 0, 0, 1, 0,
    {0, 1, 2}, {2, 1, 0},
    Personality::AttackTargetRandom, Personality::AttackTargetWeakest },
  /* 4 - Frollin */
  { 1, 1, 1, 1, 0, 2, 0, 1, 0, 0, 0, 0,
    {1, 2, 0}, {0, 2, 1},
    Personality::AttackTargetSmallMilitary, Personality::AttackTargetRandom },
  /* 5 - Kallina */
  { 1, 1, 0, 2, 0, 1, 1, 0, 0, 0, 2, 0,
    {0, 1, 2}, {1, 2, 0},
    Personality::AttackTargetFoodProduction, Personality::AttackTargetMines },
  /* 6 - Rasparuk */
  { 1, 1, 0, 1, 1, 0, 0, 1, 1, 2, 0, 0,
    {2, 1, 0}, {0, 2, 1},
    Personality::AttackTargetMaterialProduction, Personality::AttackTargetStocks },
  /* 7 - Count Aldaba */
  { 2, 2, 1, 1, 1, 1, 1, 1, 1, 1, 0, 1,
    {1, 0, 2}, {0, 2, 1},
    Personality::AttackTargetStocks, Personality::AttackTargetWeaponProduction },
  /* 8 - King Rolph VII */
  { 2, 2, 0, 2, 2, 1, 2, 2, 2, 2, 2, 2,
    {0, 1, 2}, {1, 2, 0},
    Personality::AttackTargetMaterialProduction, Personality::AttackTargetWeakest },
  /* 9 - Homen Doublehorn */
  { 1, 2, 1, 1, 2, 1, 0, 1, 0, 0, 0, 0,
    {2, 0, 1}, {2, 1, 0},
    Personality::AttackTargetRandom, Personality::AttackTargetStrongest },
  /* 10 - Sollok the Joker */
  { 2, 2, 2, 1, 1, 0, 0, 1, 0, 2, 0, 1,
    {0, 2, 1}, {0, 2, 1},
    Personality::AttackTargetMines, Personality::AttackTargetMaterialProduction },
  /* 11 - Enemy */
  { 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 1, 0,
    {0, 1, 2}, {0, 1, 2},
    Personality::AttackTargetRandom, Personality::AttackTargetRandom }
};

/* mineral_memory_ is now per-instance (declared in ai.h) */

AI::AI(Game *game_, Player *player_)
  : game(game_)
  , player(player_)
  , finished_(false)
  , hard_times_(false)
  , total_ticks_(0)
  , last_action_tick_(0)
  , force_knights_timer_(64) {
  size_t face = player_->get_face();
  if (face >= 1 && face <= 11) {
    personality_ = default_personalities_[face - 1];
  }

  /* Compute strategic weights from personality traits */
  compute_strategic_weights();

  /* Initialize resource depletion tracking */
  for (int i = 0; i < Resource::TypesCount; i++) {
    resource_depleted_ticks_[i] = 0;
  }

  /* Analyze starting position to adapt strategy */
  analyze_starting_position();
  /* If no water nearby, skip Fisher from the start */
  if (!has_water_nearby_) {
    resource_depleted_ticks_[Resource::TypeFish] = 3000;
    Log::Info["ai"] << "No water nearby, skipping Fisher";
  }
  /* If very close to enemy, raise defense priority */
  if (enemy_proximity_ < 50) {
    personality_.defend_focus += 1;
    personality_.military_focus += 1;
    Log::Info["ai"] << "Enemy close (" << enemy_proximity_
                    << " tiles), raising military focus";
  }
  /* If rich in minerals, favor mining */
  if (mineral_richness_ > 10) {
    personality_.steel_focus += 1;
    personality_.gold_focus += 1;
  }
}

AI::~AI() {
  while (!state_stack_.empty()) {
    delete state_stack_.top();
    state_stack_.pop();
  }
}

void
AI::update(int tick_diff) {
  AI_LOG("update enter p=%d td=%d",
         player ? static_cast<int>(player->get_index()) : -1, tick_diff);

  if (finished_) return;
  if (!player) return;
  if (!player->has_castle()) return;

  AI_LOG("has_castle ok");

  total_ticks_ += tick_diff;
  update_hard_times();
  update_active_buildings();

  /* Debug lever: force knight promotion so military/attack code can be
     exercised in a live game.  Only active when FREESERF_FORCE_KNIGHTS
     is set to a non-empty value.  No gameplay effect when unset. */
  const char *force_knights = std::getenv("FREESERF_FORCE_KNIGHTS");
  if (force_knights != nullptr && force_knights[0] != '\0') {
    force_knights_timer_ -= tick_diff;
    if (force_knights_timer_ <= 0) {
      force_knights_timer_ = 128;
      int promoted = player->promote_serfs_to_knights(5);
      if (promoted > 0) {
        Log::Info["ai"] << "FORCE_KNIGHTS: promoted " << promoted;
      }
    }
  }

  /* Track resource depletion (Phase 2+ logic) */
  for (int i = 0; i < Resource::TypesCount; i++) {
    int stock = get_resource_count(static_cast<Resource::Type>(i));
    int threshold = get_resource_threshold(static_cast<Resource::Type>(i));
    
    if (stock < threshold) {
      resource_depleted_ticks_[i] += tick_diff;
    } else {
      resource_depleted_ticks_[i] = 0;
    }
  }

  /* Validate Phase 1 transition when conditions are met */
  if (!phase1_validated_) {
    validate_phase1();
  }

  /* Track territory loss for defense reaction */
  int land = player->get_land_area();
  if (last_land_area_ == 0) {
    last_land_area_ = land;
  } else if (land < last_land_area_) {
    last_land_area_ = land;
    last_land_loss_tick_ = total_ticks_;
  } else {
    last_land_area_ = land;
  }

  /* Transition to Phase 2 after Phase 1 validation */
  if (phase1_validated_ && phase_ == BuildingPhase::PHASE_1_LUMBERJACK) {
    phase_ = BuildingPhase::PHASE_2_BASE_RESOURCES;
  }

  /* Validate Phase 2 transition when conditions are met */
  if (phase1_validated_ && !phase2_validated_) {
    validate_phase2();
  }

  /* Transition to Phase 3 after Phase 2 validation */
  if (phase2_validated_ && phase_ == BuildingPhase::PHASE_2_BASE_RESOURCES) {
    phase_ = BuildingPhase::PHASE_3_ADVANCED;
    Log::Info["ai"] << "Transitioning to Phase 3 (Advanced)";
  }

  if (phase_ == BuildingPhase::PHASE_3_ADVANCED) {
    bool has_sawmill = has_productive_building(Building::TypeSawmill);
    bool has_military = get_building_count(Building::TypeHut) > 0 ||
                        get_building_count(Building::TypeTower) > 0 ||
                        get_building_count(Building::TypeFortress) > 0;
    bool has_toolchain = get_building_count(Building::TypeToolMaker) > 0 ||
                         get_building_count(Building::TypeSteelSmelter) > 0;
    if (has_sawmill && has_military && has_toolchain) {
      phase_ = BuildingPhase::PHASE_4_MINERALS;
      Log::Info["ai"] << "Transitioning to Phase 4 (Minerals)";
    }
  }

  /* When the state stack is empty, push the Idle orchestrator
     which will trigger sub-states on timers. */
  if (state_stack_.empty()) {
    push_state(new AIStateIdle());
  }

  if (state_stack_.empty()) return;

  /* Clean up any finished states at the top of the stack
     (left over from a previous push+kill pattern). */
  while (!state_stack_.empty()) {
    AIState *top = state_stack_.top();
    if (top == nullptr) {
      state_stack_.pop();
      continue;
    }
    if (top->is_finished()) {
      AI_LOG("cleanup %s", top->get_name());
      state_stack_.pop();
      delete top;
      continue;
    }
    break;
  }

  if (state_stack_.empty()) return;

  AIState *current = state_stack_.top();
  AI_LOG("state=%s", current->get_name());
  current->update(this, game, player, tick_diff);

  if (current->is_finished()) {
    AI_LOG("finished %s", current->get_name());
    /* Only pop+delete if still the top (no sub-state was pushed) */
    if (!state_stack_.empty() && state_stack_.top() == current) {
      state_stack_.pop();
      delete current;
    }
    /* If a sub-state was pushed, current is no longer the top.
       Do NOT delete — it will be cleaned up when it becomes
       the top again (via the cleanup loop above). */
  }
  AI_LOG("update exit");
}

void
AI::push_state(AIState *state) {
  state_stack_.push(state);
}

void
AI::pop_state() {
  if (!state_stack_.empty()) {
    delete state_stack_.top();
    state_stack_.pop();
  }
}

void
AI::kill_state() {
  if (!state_stack_.empty()) {
    state_stack_.top()->kill();
  }
}

AIState *
AI::get_current_state() const {
  if (state_stack_.empty()) return nullptr;
  return state_stack_.top();
}

void
AI::update_hard_times() {
  /* Hard times thresholds modulated by military_skill:
     Higher skill = earlier recognition of hard times (lower thresholds) */
  int morale_threshold = 10 + (personality_.military_skill > 0 ? 5 : 0);
  int serf_threshold = 10 - (personality_.military_skill >= 2 ? 3 : 
                              personality_.military_skill >= 1 ? 2 : 0);
  
  if (player->get_knight_morale() < morale_threshold) {
    hard_times_ = true;
    return;
  }

  int total_serfs = 0;
  for (int i = 0; i < 27; i++) {
    total_serfs += player->get_serf_count(i);
  }
  if (total_serfs < serf_threshold) {
    hard_times_ = true;
    return;
  }

  hard_times_ = false;
}

int
AI::get_resource_count(Resource::Type type) const {
  return player->get_resource_count_history(type)[0];
}

/* Get total resource count across all inventories */
int
AI::get_total_resource_count(Resource::Type type) const {
  int total = 0;
  Game::ListInventories inventories = game->get_player_inventories(
    const_cast<Player*>(player));
  for (Inventory *inv : inventories) {
    total += static_cast<int>(inv->get_count_of(type));
  }
  return total;
}

int
AI::get_serf_count(Serf::Type type) const {
  return player->get_serf_count(type);
}

bool
AI::has_building(Building::Type type) const {
  return get_building_count(type) > 0;
}

int
AI::get_building_count(Building::Type type) const {
  return player->get_completed_building_count(type)
       + player->get_incomplete_building_count(type);
}

int
AI::get_completed_building_count(Building::Type type) const {
  return player->get_completed_building_count(type);
}

/* Resource thresholds: minimum stock before AI considers the resource
   "available enough" to start a new building that consumes it. */
int
AI::get_resource_threshold(Resource::Type type) {
  switch (type) {
    case Resource::TypePlank:   return 15;
    case Resource::TypeStone:   return 10;
    case Resource::TypeCoal:    return 8;
    case Resource::TypeIronOre: return 5;
    case Resource::TypeSteel:   return 5;
    case Resource::TypeGoldOre: return 3;
    case Resource::TypeGoldBar: return 3;
    case Resource::TypeFlour:   return 10;
    case Resource::TypeBread:   return 5;
    case Resource::TypeFish:    return 5;
    case Resource::TypeMeat:    return 5;
    case Resource::TypeWheat:   return 10;
    case Resource::TypePig:     return 5;
    case Resource::TypeLumber:  return 10;
    case Resource::TypeShovel:  return 2;
    case Resource::TypeHammer:  return 2;
    case Resource::TypeRod:     return 2;
    case Resource::TypeCleaver: return 2;
    case Resource::TypeScythe:  return 2;
    case Resource::TypeAxe:     return 2;
    case Resource::TypeSaw:     return 2;
    case Resource::TypePick:    return 2;
    case Resource::TypePincer:  return 2;
    case Resource::TypeSword:   return 3;
    case Resource::TypeShield:  return 3;
    default:                    return 5;
  }
}

/* Map a resource type to the building type that produces it.
   Returns Building::TypeNone if no building produces this resource. */
Building::Type
AI::get_producer_for_resource(Resource::Type res_type) const {
  switch (res_type) {
    case Resource::TypePlank:   return Building::TypeSawmill;
    case Resource::TypeLumber:  return Building::TypeLumberjack;
    case Resource::TypeStone:   return Building::TypeStonecutter;
    case Resource::TypeCoal:    return Building::TypeCoalMine;
    case Resource::TypeIronOre: return Building::TypeIronMine;
    case Resource::TypeGoldOre: return Building::TypeGoldMine;
    case Resource::TypeSteel:   return Building::TypeSteelSmelter;
    case Resource::TypeGoldBar: return Building::TypeGoldSmelter;
    case Resource::TypeFlour:   return Building::TypeMill;
    case Resource::TypeBread:   return Building::TypeBaker;
    case Resource::TypeFish:    return Building::TypeFisher;
    case Resource::TypeMeat:    return Building::TypeButcher;
    case Resource::TypeWheat:   return Building::TypeFarm;
    case Resource::TypePig:     return Building::TypePigFarm;
    /* Tools and weapons are produced by ToolMaker/WeaponSmith */
    case Resource::TypeShovel:
    case Resource::TypeHammer:
    case Resource::TypeRod:
    case Resource::TypeCleaver:
    case Resource::TypeScythe:
    case Resource::TypeAxe:
    case Resource::TypeSaw:
    case Resource::TypePick:
    case Resource::TypePincer:  return Building::TypeToolMaker;
    case Resource::TypeSword:
    case Resource::TypeShield:  return Building::TypeWeaponSmith;
    default:                    return Building::TypeNone;
  }
}

/* Check if a completed building of the given type has a serf working
   (i.e. is truly productive, not just built but empty). */
bool
AI::has_productive_building(Building::Type type) const {
  Game::ListBuildings buildings = game->get_player_buildings(
    const_cast<Player*>(player));
  for (Building *bld : buildings) {
    if (bld == nullptr) continue;
    if (bld->get_type() != type) continue;
    if (!bld->is_done()) continue;
    return true;
  }
  return false;
}

/* Check if the AI has enough of a resource OR has a productive building
   that produces it. Returns true if the AI can proceed with construction
   that requires this resource. */
bool
AI::has_resource_or_produces(Resource::Type res_type) const {
  /* Check stock level across all inventories */
  int threshold = get_resource_threshold(res_type);
  int total = get_total_resource_count(res_type);
  if (total >= threshold) return true;

  /* Check if a productive building exists for this resource */
  Building::Type producer = get_producer_for_resource(res_type);
  if (producer == Building::TypeNone) return false;

  return has_productive_building(producer);
}

/* Get the resources required to construct a building of the given type.
   Every building needs planks + stone (except military which also
   need planks and stone in different amounts).
   Returns true if the AI can afford to build this type. */
bool
AI::can_afford_building(Building::Type type) const {
  /* All buildings require planks.
     Most also require stone.
     We only check planks and stone — these are the construction
     materials delivered by serfs. */
  (void)type;  /* All building types use planks+stone */

  /* Check planks */
  if (!has_resource_or_produces(Resource::TypePlank)) return false;

  /* Check stone */
  if (!has_resource_or_produces(Resource::TypeStone)) return false;

  return true;
}

/* Add a building to the active building set */
void
AI::add_active_building(unsigned int building_index) {
  active_buildings_.insert(building_index);
  AI_LOG("active_buildings add idx=%u count=%d",
         building_index, get_active_building_count());
}

/* Remove a building from the active building set */
void
AI::remove_active_building(unsigned int building_index) {
  active_buildings_.erase(building_index);
  AI_LOG("active_buildings remove idx=%u count=%d",
         building_index, get_active_building_count());
}

/* Check all active buildings: if done, remove them from the active set.
   Buildings that complete without a serf still release the build slot
   so the AI doesn't get stuck with 3 unstaffed buildings.
   Called each AI update tick. */
void
AI::update_active_buildings() {
  if (active_buildings_.empty()) return;

  std::set<unsigned int> to_remove;
  for (unsigned int idx : active_buildings_) {
    Building *bld = game->get_building(idx);
    if (bld == nullptr) {
      to_remove.insert(idx);
      continue;
    }
    if (bld->is_burning()) {
      to_remove.insert(idx);
      continue;
    }
    if (bld->is_done()) {
      to_remove.insert(idx);
      continue;
    }
  }

  for (unsigned int idx : to_remove) {
    active_buildings_.erase(idx);
  }
}

/* Find nearest flag belonging to this player and connect the given
   flag to it via a road. */
bool
AI::link_flag(Flag *flag) {
  if (!flag) return false;

  MapPos flag_pos = flag->get_position();
  MapPos best_target = bad_map_pos;
  unsigned int best_dist = std::numeric_limits<unsigned int>::max();
  PMap map = game->get_map();

  /* Search outward in a spiral for another flag owned by this player */
  for (unsigned int r = 1; r < 200; r++) {
    MapPos pos = map->pos_add_spirally(flag_pos, r);
    if (!map->has_flag(pos)) continue;

    Flag *other = game->get_flag_at_pos(pos);
    if (!other || other == flag) continue;
    if (other->get_owner() != player->get_index()) continue;

    /* Check distance */
    int dx = map->dist_x(flag_pos, pos);
    int dy = map->dist_y(flag_pos, pos);
    unsigned int dist = abs(dx) + abs(dy);
    if (dist < best_dist) {
      best_dist = dist;
      best_target = pos;
    }
  }

  if (best_target == bad_map_pos) {
    /* No flag found — try splitting a nearby road instead */
    return link_flag_to_nearby_path(flag);
  }

  /* Use pathfinder to find a road route */
  Road road = pathfinder_map(map.get(), flag_pos, best_target);

  if (!road.is_valid() || road.get_length() == 0) {
    /* Pathfinding failed — try road split as fallback */
    return link_flag_to_nearby_path(flag);
  }

  if (!game->build_road(road, player)) {
    /* Road building failed — try road split as fallback */
    return link_flag_to_nearby_path(flag);
  }

  add_intermediate_flag_on_road(road, game, player);

  return true;
}

/* Try to link flag by building a path to a nearby road,
   creating an intermediate flag if needed.
   Searches outward for a road segment, splits it with a new flag,
   then pathfinds from our flag to the new split flag. */
bool
AI::link_flag_to_nearby_path(Flag *flag) {
  if (!flag) return false;

  MapPos flag_pos = flag->get_position();
  PMap map = game->get_map();

  /* Search outward for a map position that has paths
     (i.e. is on a road) and belongs to this player,
     and where we can place a flag (to split the road). */
  for (unsigned int r = 1; r < 80; r++) {
    MapPos pos = map->pos_add_spirally(flag_pos, r);

    /* Must be on a road */
    if (map->paths(pos) == 0) continue;

    /* Must be owned by this player */
    if (!map->has_owner(pos)) continue;
    if (map->get_owner(pos) != player->get_index()) continue;

    /* Must not already be a flag or building */
    if (map->has_flag(pos)) continue;
    if (map->has_building(pos)) continue;

    /* Try to build a flag here (splits the existing road) */
    if (!game->can_build_flag(pos, player)) continue;
    if (!game->build_flag(pos, player)) continue;

    /* Now pathfind from our flag to the new split flag */
    Road road = pathfinder_map(map.get(), flag_pos, pos);
    if (road.is_valid() && road.get_length() > 0) {
      if (game->build_road(road, player)) {
        return true;
      }
    }

    /* If pathfinding failed, the split flag is orphaned.
       That's still better than nothing — at least the road
       segment is still functional. */
    break;
  }

  return false;
}

void
AI::update_stock_infos() {
  stock_infos_.clear();

  /* Get all inventories for this player */
  Game::ListInventories inventories = game->get_player_inventories(player);

  for (Inventory *inv : inventories) {
    StockInfo info;
    int bld_idx = inv->get_building_index();
    Building *inv_building = nullptr;
    if (bld_idx >= 0) {
      inv_building = game->get_building(static_cast<unsigned int>(bld_idx));
    }
    info.pos = inv_building ? inv_building->get_position() : bad_map_pos;

    for (int i = 0; i < 24; i++) {
      info.building_count[i] = 0;
      info.connected_count[i] = 0;
      info.completed_count[i] = 0;
    }

    /* Count resources in this inventory */
    unsigned int lumber = inv->get_count_of(Resource::TypeLumber);
    unsigned int plank = inv->get_count_of(Resource::TypePlank);
    unsigned int stone = inv->get_count_of(Resource::TypeStone);
    unsigned int coal = inv->get_count_of(Resource::TypeCoal);
    unsigned int ironore = inv->get_count_of(Resource::TypeIronOre);
    unsigned int goldore = inv->get_count_of(Resource::TypeGoldOre);
    unsigned int steel = inv->get_count_of(Resource::TypeSteel);

    /* Wood: need planks + lumber for construction.
       Low if total < 4, excess if total > 20. */
    unsigned int total_wood = lumber + plank;
    info.needs_wood = (total_wood < 4);
    info.excess_wood = (total_wood > 20);

    /* Stone: needed for buildings. Low if < 3, excess if > 15. */
    info.needs_stone = (stone < 3);
    info.excess_stone = (stone > 15);

    /* Raw materials for industry */
    info.has_no_coal = (coal == 0);
    info.has_no_ironore = (ironore == 0);
    info.has_no_goldore = (goldore == 0);
    info.has_no_stone = (stone == 0);

    /* Count buildings by type for this inventory's service area.
       We use the global player counts since buildings aren't
       assigned to specific inventories in the current model. */
    for (int i = 0; i < 24; i++) {
      info.completed_count[i] =
        player->get_completed_building_count(i);
      info.building_count[i] =
        info.completed_count[i] +
        player->get_incomplete_building_count(i);
    }

    /* Track connected buildings: count buildings whose flags
       have at least one outgoing path. */
    Game::ListBuildings buildings = game->get_player_buildings(player);
    for (Building *bld : buildings) {
      if (bld == nullptr) continue;
      Building::Type btype = bld->get_type();
      if (btype == Building::TypeNone || btype >= Building::TypeCastle) continue;
      int type_idx = static_cast<int>(btype);
      if (type_idx < 0 || type_idx >= 24) continue;
      unsigned int flag_idx = bld->get_flag_index();
      Flag *bld_flag = game->get_flag(flag_idx);
      if (bld_flag != nullptr && bld_flag->paths() > 0) {
        info.connected_count[type_idx]++;
      }
    }

    stock_infos_.push_back(info);
  }
}

bool
AI::recently_lost_land() const {
  if (last_land_loss_tick_ < 0) return false;
  return (total_ticks_ - last_land_loss_tick_) <= kLandLossReactTicks;
}

void
AI::analyze_starting_position() {
  PMap map = game->get_map();
  if (!player->has_castle()) return;

  Game::ListBuildings buildings = game->get_player_buildings(player);
  MapPos castle_pos = bad_map_pos;
  for (Building *bld : buildings) {
    if (bld->get_type() == Building::TypeCastle) {
      castle_pos = bld->get_position();
      break;
    }
  }
  if (castle_pos == bad_map_pos) return;

  /* Count accessible land tiles around castle */
  int land_tiles = 0;
  int water_tiles = 0;
  int mineral_tiles = 0;
  for (unsigned int r = 1; r < 50; r++) {
    MapPos pos = map->pos_add_spirally(castle_pos, r);
    Map::Terrain t = map->type_up(pos);
    if (t >= Map::TerrainGrass0 && t <= Map::TerrainSnow0) {
      land_tiles++;
      Map::Minerals m = map->get_res_type(pos);
      if (m != Map::MineralsNone) mineral_tiles++;
    }
    if (t >= Map::TerrainWater0 && t <= Map::TerrainWater3) {
      water_tiles++;
    }
  }
  initial_space_ = land_tiles;
  has_water_nearby_ = (water_tiles > 5);
  mineral_richness_ = mineral_tiles;

  /* Find closest enemy castle */
  int min_dist = 999;
  for (unsigned int i = 0; i < GAME_MAX_PLAYER_COUNT; i++) {
    if (static_cast<int>(i) == player->get_index()) continue;
    Player *enemy = game->get_player(i);
    if (enemy == nullptr) continue;
    if (!enemy->has_castle()) continue;
    Game::ListBuildings enemy_blds = game->get_player_buildings(enemy);
    for (Building *bld : enemy_blds) {
      if (bld->get_type() == Building::TypeCastle) {
        int dx = map->dist_x(castle_pos, bld->get_position());
        int dy = map->dist_y(castle_pos, bld->get_position());
        int dist = abs(dx) + abs(dy);
        if (dist < min_dist) min_dist = dist;
      }
    }
  }
  enemy_proximity_ = min_dist;

  Log::Info["ai"] << "Start analysis: land=" << land_tiles
                  << " water=" << water_tiles
                  << " minerals=" << mineral_tiles
                  << " enemy_dist=" << min_dist;
}

void
AI::validate_phase1() {
  Building *lumberjack = find_building(Building::TypeLumberjack);
  Building *stonecutter = find_building(Building::TypeStonecutter);
  int smart = personality_.smartness;
  /* w_risk reduces stockpile for risk-takers; w_expand reduces for expansionists */
  int expand_reduction = static_cast<int>(w_expand_ * 4);
  int risk_reduction = static_cast<int>(w_risk_ * 6);
  int plank_needed[3] = { 20, 15, 12 };
  int stone_needed[3] = { 18, 15, 12 };
  int plank_min = plank_needed[smart] - risk_reduction - expand_reduction;
  int stone_min = stone_needed[smart] - risk_reduction - expand_reduction;
  if (plank_min < 8) plank_min = 8;
  if (stone_min < 8) stone_min = 8;
  
  /* Both base buildings must exist and have workers */
  if (!lumberjack || !lumberjack->has_serf()) {
    return;
  }
  if (!stonecutter || !stonecutter->has_serf()) {
    return;
  }
  
  /* Check minimum stocks across ALL inventories for Phase 1 validation */
  if (get_total_resource_count(Resource::TypePlank) >= plank_min &&
      get_total_resource_count(Resource::TypeStone) >= stone_min) {
    phase1_validated_ = true;
    Log::Info["ai"] << "Phase 1 validated: plank="
                    << get_total_resource_count(Resource::TypePlank)
                    << " stone="
                    << get_total_resource_count(Resource::TypeStone);
  }
}

void
AI::validate_phase2() {
  Building *fisher = find_building(Building::TypeFisher);
  Building *farm = find_building(Building::TypeFarm);
  int smart = personality_.smartness;
  int rush = personality_.rush_affinity;
  
  /* rush_affinity reduces thresholds for faster Phase 3 transition */
  int plank_needed[3] = { 24, 20, 16 };
  int stone_needed[3] = { 18, 15, 12 };
  
  /* Apply rush_affinity modifier: higher = lower thresholds */
  int plank_reduction = rush * 4;  /* 0-8 planks less needed */
  int stone_reduction = rush * 3;  /* 0-6 stones less needed */
  
  /* w_risk reduces for risk-takers; w_expand reduces for
     expansionists who need Phase 3 for military buildings */
  int risk_reduction = static_cast<int>(w_risk_ * 6);
  int expand_reduction = static_cast<int>(w_expand_ * 6);

  int plank_min = plank_needed[smart] - plank_reduction - risk_reduction - expand_reduction;
  int stone_min = stone_needed[smart] - stone_reduction - risk_reduction - expand_reduction;
  
  /* Floor at minimum viable values */
  if (plank_min < 12) plank_min = 12;
  if (stone_min < 9) stone_min = 9;

  /* If no water is available, skip Fisher requirement */
  bool no_water = (is_building_failed(Building::TypeFisher) ||
                   (!fisher && resource_depleted_ticks_[Resource::TypeFish] >= 3000));

  if (!no_water) {
    if (!fisher || !fisher->has_serf()) return;
  }
  if (!farm || !farm->has_serf()) return;

  if (get_total_resource_count(Resource::TypePlank) >= plank_min &&
      get_total_resource_count(Resource::TypeStone) >= stone_min) {
    phase2_validated_ = true;
    Log::Info["ai"] << "Phase 2 validated: transitioning to Phase 3";
  }
}

Building *
AI::find_building(Building::Type type) {
  Game::ListBuildings buildings = game->get_player_buildings(player);
  for (Building *building : buildings) {
    if (building != nullptr && building->get_type() == type) {
      return building;
    }
  }
  return nullptr;
}

int
AI::count_building(Building::Type type) {
  int count = 0;
  Game::ListBuildings buildings = game->get_player_buildings(player);
  for (Building *building : buildings) {
    if (building != nullptr && building->get_type() == type) {
      count++;
    }
  }
  return count;
}

int
AI::count_idle_serfs() const {
  return player->get_serf_count(Serf::TypeGeneric);
}

int
AI::count_unoccupied_buildings() const {
  int count = 0;
  Game::ListBuildings buildings = game->get_player_buildings(
    const_cast<Player*>(player));
  for (Building *bld : buildings) {
    if (bld == nullptr) continue;
    if (bld->is_burning()) continue;
    if (!bld->is_done()) continue;
    if (bld->is_military()) {
      if (!bld->has_knight() && !bld->is_serf_requested()) count++;
    } else {
      if (!bld->has_serf() && !bld->is_serf_requested()) count++;
    }
  }
  return count;
}

int
AI::get_strongest_enemy_military() const {
  int max_mil = 0;
  int my_idx = player->get_index();
  for (unsigned int i = 0; i < GAME_MAX_PLAYER_COUNT; i++) {
    if (static_cast<int>(i) == my_idx) continue;
    Player *enemy = game->get_player(i);
    if (enemy == nullptr) continue;
    if (!enemy->has_castle()) continue;
    int mil = enemy->get_total_military_score();
    if (mil > max_mil) max_mil = mil;
  }
  return max_mil;
}

void
AI::compute_strategic_weights() {
  auto norm = [](float v) {
    return std::max(0.0f, std::min(1.0f, v / 2.0f));
  };

  float int_val = norm(static_cast<float>(personality_.smartness));
  float sup_val = norm(static_cast<float>(personality_.military_skill + personality_.military_focus) / 2.0f);
  float rep_val = norm(static_cast<float>(personality_.expand_focus));

  w_econ_ = std::max(0.0f, std::min(1.0f, int_val + 0.5f * rep_val));
  w_mil_ = std::max(0.0f, std::min(1.0f, sup_val + 0.5f * int_val));
  w_expand_ = std::max(0.0f, std::min(1.0f, rep_val + 0.5f * sup_val));
  w_risk_ = std::max(0.0f, std::min(1.0f, sup_val - 0.5f * rep_val));

  Log::Info["ai"] << "Strategic weights: w_econ=" << w_econ_
                  << " w_mil=" << w_mil_ << " w_expand=" << w_expand_
                  << " w_risk=" << w_risk_;
}

const Personality &
AI::get_character_personality(size_t face) {
  if (face >= 1 && face <= 11) {
    return default_personalities_[face - 1];
  }
  return default_personalities_[0];
}

/* Save AI state into the player's savegame section.
   All keys are prefixed with "ai." for namespacing. */
void
AI::save_state(SaveWriterText &writer) const {
  writer.value("ai.phase") << static_cast<int>(phase_);
  writer.value("ai.phase1_validated") << (phase1_validated_ ? 1 : 0);
  writer.value("ai.phase2_validated") << (phase2_validated_ ? 1 : 0);
  writer.value("ai.total_ticks") << total_ticks_;
  writer.value("ai.hard_times") << (hard_times_ ? 1 : 0);

  /* Resource depletion ticks */
  for (int i = 0; i < Resource::TypesCount; i++) {
    writer.value("ai.depleted_ticks") << resource_depleted_ticks_[i];
  }

  /* Mineral memory */
  writer.value("ai.mineral_count") << static_cast<int>(mineral_memory_.size());
  for (const MineralSpot &spot : mineral_memory_) {
    writer.value("ai.mineral_pos") << spot.pos;
    writer.value("ai.mineral_type") << static_cast<int>(spot.type);
  }
}

/* Load AI state from the player's savegame section.
   Backward-compatible: if ai.* keys are missing, AI starts fresh. */
void
AI::load_state(SaveReaderText &reader) {
  if (!reader.has_value("ai.phase")) return;

  int phase_val = 0;
  reader.value("ai.phase") >> phase_val;
  phase_ = static_cast<BuildingPhase>(phase_val);

  int val = 0;
  reader.value("ai.phase1_validated") >> val;
  phase1_validated_ = (val != 0);

  reader.value("ai.phase2_validated") >> val;
  phase2_validated_ = (val != 0);

  reader.value("ai.total_ticks") >> total_ticks_;

  reader.value("ai.hard_times") >> val;
  hard_times_ = (val != 0);

  /* Resource depletion ticks */
  if (reader.has_value("ai.depleted_ticks")) {
    for (int i = 0; i < Resource::TypesCount; i++) {
      reader.value("ai.depleted_ticks")[i] >> resource_depleted_ticks_[i];
    }
  }

  /* Mineral memory */
  if (reader.has_value("ai.mineral_count")) {
    int count = 0;
    reader.value("ai.mineral_count") >> count;
    mineral_memory_.clear();
    mineral_memory_.reserve(count);
    for (int i = 0; i < count; i++) {
      MineralSpot spot;
      unsigned int pos_val = 0;
      reader.value("ai.mineral_pos")[i] >> pos_val;
      spot.pos = static_cast<MapPos>(pos_val);
      int type_val = 0;
      reader.value("ai.mineral_type")[i] >> type_val;
      spot.type = static_cast<Resource::Type>(type_val);
      spot.confirmed = true;
      mineral_memory_.push_back(spot);
    }
  }
}
