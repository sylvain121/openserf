/*
 * ai_state_check_needed_building.cc - AI building need evaluator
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
#include "src/resource.h"
#include "src/log.h"

#include <vector>

/* Get building priority list dynamically reordered based on context.
   Base order emphasises mines + weapons early (before 3-site cap).
   Adjusts priorities based on personality and game state. */
static std::vector<Building::Type>
get_dynamic_priority(AI *ai, Player *player) {
  const Personality &pers = ai->get_personality();
  bool hard_times = ai->is_hard_times();
  int enemy_mil = ai->get_strongest_enemy_military();
  int my_mil = player->get_total_military_score();
  bool losing = (enemy_mil > 0 && my_mil < enemy_mil * 2 / 3);

  if (hard_times) {
    return {
      Building::TypeLumberjack,
      Building::TypeStonecutter,
      Building::TypeFisher,
      Building::TypeFarm,
      Building::TypeHut
    };
  }

  std::vector<Building::Type> list = {
    Building::TypeLumberjack,
    Building::TypeSawmill,
    Building::TypeStonecutter,
    Building::TypeForester,
    Building::TypeFisher,
    Building::TypeFarm,
    Building::TypeHut,
    Building::TypeCoalMine,
    Building::TypeIronMine
  };

  if (losing && pers.military_focus >= 1) {
    list.push_back(Building::TypeTower);
    list.push_back(Building::TypeFortress);
  }

  list.push_back(Building::TypeSteelSmelter);
  list.push_back(Building::TypeWeaponSmith);
  list.push_back(Building::TypeToolMaker);
  list.push_back(Building::TypeStock);

  if (pers.gold_focus >= 1 &&
      ai->get_building_count(Building::TypeGoldMine) == 0) {
    list.push_back(Building::TypeGoldMine);
    list.push_back(Building::TypeGoldSmelter);
  }

  int food_order[3] = {0, 1, 2};
  for (int i = 0; i < 3; i++) {
    for (int j = i + 1; j < 3; j++) {
      if (pers.food_source_priorities[food_order[j]] <
          pers.food_source_priorities[food_order[i]]) {
        int tmp = food_order[i];
        food_order[i] = food_order[j];
        food_order[j] = tmp;
      }
    }
  }
  for (int i = 0; i < 3; i++) {
    switch (food_order[i]) {
      case 0:
        list.push_back(Building::TypeFisher);
        break;
      case 1:
        list.push_back(Building::TypeMill);
        list.push_back(Building::TypeBaker);
        break;
      case 2:
        if (pers.food_focus >= 1) {
          list.push_back(Building::TypePigFarm);
          list.push_back(Building::TypeButcher);
        }
        break;
      default:
        break;
    }
  }

  int mil_order[3] = {0, 1, 2};
  for (int i = 0; i < 3; i++) {
    for (int j = i + 1; j < 3; j++) {
      if (pers.military_building_priorities[mil_order[j]] <
          pers.military_building_priorities[mil_order[i]]) {
        int tmp = mil_order[i];
        mil_order[i] = mil_order[j];
        mil_order[j] = tmp;
      }
    }
  }
  if (!losing || pers.military_focus < 1) {
    for (int i = 0; i < 3; i++) {
      switch (mil_order[i]) {
        case 0:
          list.push_back(Building::TypeHut);
          break;
        case 1:
          list.push_back(Building::TypeTower);
          break;
        case 2:
          list.push_back(Building::TypeFortress);
          break;
        default:
          break;
      }
    }
  }

  if (pers.gold_focus < 1 ||
      ai->get_building_count(Building::TypeGoldMine) > 0) {
    list.push_back(Building::TypeGoldMine);
    list.push_back(Building::TypeGoldSmelter);
  }

  list.push_back(Building::TypeStoneMine);

  /* Strategic weight-based priority boosting.
     High-weight-matching types get extra copies inserted earlier
     so they're found first during the linear scan. */
  float w_econ = ai->get_weight_econ();
  float w_mil = ai->get_weight_mil();
  float w_expand = ai->get_weight_expand();
  float w_risk = ai->get_weight_risk();

  if (w_mil + w_risk > 1.2f) {
    list.push_back(Building::TypeWeaponSmith);
  }
  if (w_econ > 0.6f) {
    list.push_back(Building::TypeSawmill);
    list.push_back(Building::TypeMill);
  }
  if (w_expand > 0.6f) {
    list.push_back(Building::TypeTower);
    list.push_back(Building::TypeHut);
  }

  return list;
}

/* Get the resources required to run a building. */
static void
get_building_input_resources(Building::Type type,
                              Resource::Type *res, int *count) {
  *count = 0;
  switch (type) {
    case Building::TypeSawmill:
      res[(*count)++] = Resource::TypeLumber;
      break;
    case Building::TypeSteelSmelter:
      res[(*count)++] = Resource::TypeCoal;
      res[(*count)++] = Resource::TypeIronOre;
      break;
    case Building::TypeWeaponSmith:
      res[(*count)++] = Resource::TypeSteel;
      res[(*count)++] = Resource::TypeCoal;
      break;
    case Building::TypeToolMaker:
      res[(*count)++] = Resource::TypeSteel;
      res[(*count)++] = Resource::TypePlank;
      break;
    case Building::TypeGoldSmelter:
      res[(*count)++] = Resource::TypeGoldOre;
      res[(*count)++] = Resource::TypeCoal;
      break;
    case Building::TypeMill:
      res[(*count)++] = Resource::TypeWheat;
      break;
    case Building::TypeBaker:
      res[(*count)++] = Resource::TypeFlour;
      break;
    case Building::TypeButcher:
      res[(*count)++] = Resource::TypePig;
      break;
    case Building::TypePigFarm:
      res[(*count)++] = Resource::TypeWheat;
      break;
    default:
      break;
  }
}

AIStateCheckNeededBuilding::AIStateCheckNeededBuilding()
  : current_index_(0) {}

void
AIStateCheckNeededBuilding::update(AI *ai, Game *game,
                                    Player *player, int tick_diff) {
  (void)game;
  (void)tick_diff;

  /* Gate: if we already have max active building sites, wait */
  if (!ai->can_start_building()) {
    Log::Info["ai"] << "CheckNeededBuilding: max active sites ("
                    << ai->get_active_building_count() << "), waiting";
    kill();
    return;
  }

  /* Get dynamic priority list and scan for first needed building */
  std::vector<Building::Type> priority = get_dynamic_priority(ai, player);

  for (Building::Type type : priority) {
    if (!check_building_needed(ai, player, type)) {
      continue;
    }

    /* Check if we can afford the construction materials */
    if (!ai->can_afford_building(type)) {
      if (!ai->has_resource_or_produces(Resource::TypePlank)) {
        Building::Type producer = ai->get_producer_for_resource(
            Resource::TypePlank);
        if (producer != Building::TypeNone &&
            ai->get_building_count(producer) == 0) {
          ai->push_state(new AIStateBuildBuilding(producer));
          kill();
          return;
        }
        if (!ai->has_resource_or_produces(Resource::TypeLumber) &&
            ai->get_building_count(Building::TypeLumberjack) == 0) {
          ai->push_state(new AIStateBuildBuilding(
              Building::TypeLumberjack));
          kill();
          return;
        }
      }
      if (!ai->has_resource_or_produces(Resource::TypeStone)) {
        Building::Type producer = ai->get_producer_for_resource(
            Resource::TypeStone);
        if (producer != Building::TypeNone &&
            ai->get_building_count(producer) == 0) {
          ai->push_state(new AIStateBuildBuilding(producer));
          kill();
          return;
        }
      }
      continue;
    }

    /* Check if input resources are available */
    Resource::Type input_res[4];
    int input_count = 0;
    get_building_input_resources(type, input_res, &input_count);

    bool all_inputs_ok = true;
    Building::Type missing_producer = Building::TypeNone;

    for (int i = 0; i < input_count; i++) {
      if (!ai->has_resource_or_produces(input_res[i])) {
        all_inputs_ok = false;
        Building::Type prod = ai->get_producer_for_resource(input_res[i]);
        if (prod != Building::TypeNone &&
            ai->get_building_count(prod) == 0) {
          missing_producer = prod;
        }
        break;
      }
    }

    if (!all_inputs_ok) {
      if (missing_producer != Building::TypeNone) {
        Log::Info["ai"] << "CheckNeededBuilding: building producer "
                        << missing_producer << " for input resource";
        ai->push_state(new AIStateBuildBuilding(missing_producer));
        kill();
        return;
      }
      continue;
    }

    /* All checks passed — build it */
    Log::Info["ai"] << "CheckNeededBuilding: approved type=" << type
                    << " (active=" << ai->get_active_building_count() << ")";
    ai->push_state(new AIStateBuildBuilding(type));
    kill();
    return;
  }

  kill();
}

bool
AIStateCheckNeededBuilding::check_building_needed(
    AI *ai, Player *player, Building::Type type) {
  const Personality &pers = ai->get_personality();
  bool hard_times = ai->is_hard_times();
  float w_econ = ai->get_weight_econ();
  float w_mil = ai->get_weight_mil();
  float w_expand = ai->get_weight_expand();
  float w_risk = ai->get_weight_risk();

  /* ============================================================
      PHASE 1 - Base Resources ONLY (Lumberjack + Stonecutter)
      Build these two essential buildings with minimal infrastructure
      ============================================================ */
  if (ai->phase_ == BuildingPhase::PHASE_1_LUMBERJACK) {
    switch (type) {
      case Building::TypeLumberjack:
        /* Always ensure Lumberjack exists (rebuild if destroyed) */
        return ai->count_building(Building::TypeLumberjack) == 0;
      
      case Building::TypeStonecutter:
        /* Build Stonecutter for stone (essential base resource) */
        return ai->count_building(Building::TypeStonecutter) == 0;

      case Building::TypeHut:
        /* Early territory expansion: 1 Hut in Phase 1 if Lumberjack exists.
           Phase 1 Hut is capped at 1 regardless of w_expand — more Huts
           come in Phase 2 once the basic economy is stable. */
        return ai->count_building(Building::TypeLumberjack) > 0
            && ai->count_building(Building::TypeHut) < 1;
      
      default:
        /* Block all other buildings during Phase 1 */
        return false;
    }
  }

  /* ============================================================
      PHASE 2 - Food & Carriers (Fisher, Farm, Carrier)
      Build food sources and carriers for supply chain
      ============================================================ */
  if (ai->phase_ == BuildingPhase::PHASE_2_BASE_RESOURCES) {
    switch (type) {
      case Building::TypeHut: {
        /* All AIs need territory. Build at least 1 Hut in Phase 2.
           rush_affinity scales early military ambition:
           - w_expand < 0.3: 1 Hut (minimal)
           - w_expand 0.3-0.7: 2 Huts
           - w_expand > 0.7 or rush≥2: 3 Huts */
        int phase2_huts = 1;
        if (w_expand > 0.3f) phase2_huts = 2;
        if (w_expand > 0.7f || pers.rush_affinity >= 2) phase2_huts = 3;
        return ai->count_building(Building::TypeHut) < phase2_huts;
      }
      case Building::TypeFisher: {
        /* Skip Fisher if it previously failed placement */
        if (ai->is_building_failed(Building::TypeFisher)) return false;
        int fish_count = ai->count_building(Building::TypeFisher);
        int depleted_fish = ai->resource_depleted_ticks_[Resource::TypeFish];
        if (depleted_fish >= 1000) {
          return fish_count < 2;
        }
        return fish_count == 0;
      }

      case Building::TypeFarm: {
        /* Build first one, duplicate if wheat depleted */
        int depleted_wheat = ai->resource_depleted_ticks_[Resource::TypeWheat];
        if (depleted_wheat >= 1000) {
          return ai->count_building(Building::TypeFarm) < 2;
        }
        return ai->count_building(Building::TypeFarm) == 0;
      }

      case Building::TypeLumberjack: {
        /* Maintain Lumberjack + duplicate if plank depleted */
        int depleted_plank = ai->resource_depleted_ticks_[Resource::TypePlank];
        if (depleted_plank >= 1000) {
          return ai->count_building(Building::TypeLumberjack) < 2;
        }
        return ai->count_building(Building::TypeLumberjack) == 0;
      }

      case Building::TypeStonecutter: {
        /* Maintain Stonecutter + duplicate if stone depleted */
        int depleted_stone = ai->resource_depleted_ticks_[Resource::TypeStone];
        if (depleted_stone >= 1000) {
          return ai->count_building(Building::TypeStonecutter) < 2;
        }
        return ai->count_building(Building::TypeStonecutter) == 0;
      }

      default:
        /* Block Phase 3 buildings during Phase 2 */
        return false;
    }
  }

  /* ============================================================
     PHASE 3+ - Advanced Buildings (Sawmill, Mill, Forge, Military, etc.)
     ============================================================ */
  if (ai->phase_ >= BuildingPhase::PHASE_3_ADVANCED) {
    /* Skip any building that previously failed placement (terrain too
       constrained, no valid map position). Retrying wastes cycles. */
    if (ai->is_building_failed(type)) return false;

    switch (type) {
      case Building::TypeSawmill: {
        int sawmill_max = 1 + (pers.building_focus >= 2);
        if (w_econ > 0.7f) sawmill_max += 1;
        return ai->get_building_count(type) < sawmill_max;
      }

      case Building::TypeLumberjack:
        return ai->get_building_count(type) < 2 + (pers.construction_material_focus >= 2);

      case Building::TypeForester:
        return ai->get_building_count(type) < 1 + (pers.construction_material_focus >= 2);

      case Building::TypeStonecutter:
        return ai->get_building_count(type) < 1 + (pers.construction_material_focus >= 2);

      case Building::TypeFisher:
        return ai->get_building_count(type) < 2 + (pers.food_focus >= 2);

      case Building::TypeFarm:
        return ai->get_building_count(type) < 2 + (pers.food_focus >= 2);

      case Building::TypeMill: {
        int mill_max = 1 + (pers.food_focus >= 2);
        if (w_econ > 0.7f) mill_max += 1;
        return ai->get_building_count(Building::TypeFarm) > 0
            && ai->get_building_count(type) < mill_max;
      }

      case Building::TypeBaker: {
        int baker_max = 1 + (pers.food_focus >= 2);
        if (w_econ > 0.7f) baker_max += 1;
        return ai->get_building_count(Building::TypeMill) > 0
            && ai->get_building_count(Building::TypeFarm) > 0
            && ai->get_building_count(type) < baker_max;
      }

      case Building::TypePigFarm:
        if (pers.food_focus < 1) return false;
        return ai->get_building_count(Building::TypeFarm) > 0
            && ai->get_building_count(type) < 1 + (pers.food_focus >= 2);

      case Building::TypeButcher:
        return ai->get_building_count(Building::TypePigFarm) > 0
            && ai->get_building_count(type) < 1 + (pers.food_focus >= 2);

      case Building::TypeCoalMine:
        return ai->get_building_count(type) < 1 + (pers.steel_focus >= 1) + (pers.steel_focus >= 2);

      case Building::TypeIronMine:
        return ai->get_building_count(type) < 1 + (pers.steel_focus >= 2);

      case Building::TypeGoldMine: {
        int gold_max = 0;
        if (pers.gold_focus >= 1) {
          gold_max = 1 + (pers.gold_focus >= 2);
        } else {
          if (ai->get_building_count(Building::TypeCoalMine) == 0) return false;
          gold_max = 1;
        }
        if (w_risk > 0.7f) gold_max += 1;
        return ai->get_building_count(type) < gold_max;
      }

      case Building::TypeStoneMine:
        return ai->get_building_count(type) < 1 + (pers.steel_focus >= 2);

      case Building::TypeSteelSmelter: {
        int smelter_max = 1 + (pers.steel_focus >= 2);
        if (w_econ > 0.7f) smelter_max += 1;
        return (ai->get_building_count(Building::TypeCoalMine) > 0
             || ai->get_building_count(Building::TypeIronMine) > 0)
            && ai->get_building_count(type) < smelter_max;
      }

      case Building::TypeToolMaker: {
        int tool_max = 1 + (pers.building_focus >= 2);
        if (w_econ > 0.7f) tool_max += 1;
        return ai->get_building_count(type) < tool_max;
      }

      case Building::TypeStock: {
        int total_serfs = 0;
        for (int i = 0; i < 27; i++) {
          total_serfs += player->get_serf_count(i);
        }
        int land = player->get_land_area();
        int min_serfs = 50 + (pers.building_focus * 10);
        if (total_serfs < min_serfs) return false;
        if (land < 250) return false;
        int stock_max = 1 + (pers.building_focus >= 2);
        if (w_econ > 0.7f) stock_max += 1;
        return ai->get_building_count(type) < stock_max;
      }

      case Building::TypeWeaponSmith: {
        int weaponsmith_max = 1 + (pers.military_focus >= 2);
        if (w_mil > 0.7f) weaponsmith_max += 1;
        if (w_risk > 0.7f) weaponsmith_max += 1;
        return (ai->get_building_count(Building::TypeSteelSmelter) > 0
             || (ai->get_building_count(Building::TypeCoalMine) > 0
              && ai->get_building_count(Building::TypeIronMine) > 0))
            && ai->get_building_count(type) < weaponsmith_max;
      }

      case Building::TypeGoldSmelter:
        return ai->get_building_count(Building::TypeGoldMine) > 0
            && ai->get_building_count(type) < 1 + (pers.gold_focus >= 2);

      case Building::TypeHut:
      case Building::TypeTower:
      case Building::TypeFortress:
        return check_military_needed(ai, player, type);

      case Building::TypeBoatbuilder: {
        /* Only build boats on water-rich maps.
           Check if player has significant water access by looking at existing
           Fisher buildings (which require water) or flag distribution.
           If we already have fisher, water is plentiful. */
        int fisher_count = ai->get_building_count(Building::TypeFisher);
        if (fisher_count == 0) return false;  /* No water indication */
        
        int boatbuilder_count = ai->get_building_count(Building::TypeBoatbuilder);
        
        /* Limit boatbuilders: one per water-bound connection */
        if (boatbuilder_count >= 1 + (pers.building_focus >= 2 ? 1 : 0)) {
          return false;
        }
        
        return true;
      }

      default:
        return false;
    }
  }

  return false;
}

bool
AIStateCheckNeededBuilding::check_military_needed(
    AI *ai, Player *player, Building::Type type) {
  const Personality &pers = ai->get_personality();
  bool hard_times = ai->is_hard_times();
  float w_econ = ai->get_weight_econ();
  float w_mil = ai->get_weight_mil();
  float w_expand = ai->get_weight_expand();
  float w_risk = ai->get_weight_risk();

  /* If we recently lost land, prioritize military expansion */
  bool lost_land = ai->recently_lost_land();

  int huts = ai->get_building_count(Building::TypeHut);
  int towers = ai->get_building_count(Building::TypeTower);
  int fortresses = ai->get_building_count(Building::TypeFortress);
  int total_military = huts + towers + fortresses;

  /* During hard times, still build military if we're being invaded */
  bool under_pressure = ai->get_strongest_enemy_military() >
                        player->get_total_military_score();

  /* Scale military needs with land area and personality */
  int land = player->get_land_area();
  int expand = pers.expand_focus;  /* 0-2 */
  int mil_focus = pers.military_focus;  /* 0-2 */

  switch (type) {
    case Building::TypeHut: {
      /* Huts: cheap, fast territory expansion.
         Always need at least 2-3. Scale with land and expansion focus.
         w_expand boosts expansion drive; w_risk boosts frontier overextension. */
      int min_huts = 2 + expand;
      int max_huts = 4 + expand * 3 + (land / 200);
      max_huts += static_cast<int>(w_expand * 3);
      max_huts += static_cast<int>(w_risk * 2);
      if (huts >= max_huts) return false;
      if (huts < min_huts) return true;
      if (lost_land && huts < max_huts) return true;
      /* Build more huts if we have few relative to territory */
      return (huts < (land / 100) + expand);
    }

    case Building::TypeTower: {
      /* Towers: mid-tier. Need at least 1 hut.
         w_mil improves preparedness; w_risk pushes aggressive forward basing. */
      if (huts < 1) return false;
      if (lost_land && towers < (1 + mil_focus + (land / 350))) return true;
      /* Skip tower gating if we're dominating militarily */
      int my_mil = player->get_total_military_score();
      int enemy_mil = ai->get_strongest_enemy_military();
      int tower_bonus = static_cast<int>(w_mil * 2 + w_risk * 1);
      if (enemy_mil > 0 && my_mil > enemy_mil * 15 / 10) {
        int max_towers = 2 + mil_focus + tower_bonus + (land / 300);
        return towers < max_towers;
      }
      /* Normal case: scale with land and military focus */
      int max_towers = 1 + mil_focus + tower_bonus + (land / 400);
      return towers < max_towers;
    }

    case Building::TypeFortress: {
      /* Fortresses: expensive, strong defense. Late-game.
         Need at least 3 military buildings and 1 tower.
         w_mil drives fortress investment; w_risk builds forward strongpoints. */
      if (total_military < 3 || towers < 1) return false;
      if (lost_land && fortresses < (1 + mil_focus)) return true;
      int fort_bonus = static_cast<int>(w_mil + w_risk);
      int max_forts = 1 + mil_focus + fort_bonus + (land / 800);
      if (land > 400 && fortresses < max_forts) return true;
      return fortresses < max_forts;
    }

    default:
      return false;
  }
}
