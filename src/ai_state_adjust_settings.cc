/*
 * ai_state_adjust_settings.cc - AI resource priority adjustment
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
#include "src/serf.h"

AIStateAdjustSettings::AIStateAdjustSettings()
  : step_(0) {}

void
AIStateAdjustSettings::update(AI *ai, Game *game,
                               Player *player, int tick_diff) {
  (void)tick_diff;

  const Personality &p = ai->get_personality();
  BuildingPhase phase = ai->phase_;

  if (ai->is_hard_times()) {
    /* Hard times: feed essential mines, minimal gold */
    player->set_food_stonemine(4);
    player->set_food_coalmine(8);
    player->set_food_ironmine(8);
    player->set_food_goldmine((p.gold_focus > 1) ? 4 : 2);
  } else {
    /* Normal: balanced mine feeding based on personality */
    int gold_feed = (p.gold_focus > 1) ? 8 : 6;
    player->set_food_stonemine(4);
    player->set_food_coalmine(8);
    player->set_food_ironmine(8);
    player->set_food_goldmine(gold_feed);
  }

  /* Planks distribution */
  int planks_construction = 65500;
  int planks_toolmaker = 5000;
  int planks_boatbuilder = 0;
  if (phase >= BuildingPhase::PHASE_3_ADVANCED) {
    planks_construction = 45000;
    planks_toolmaker = 30000;
    planks_boatbuilder = 5000;
  }
  if (ai->is_hard_times()) {
    planks_construction = 55000;
    planks_toolmaker = 20000;
    planks_boatbuilder = 0;
  }
  if (p.construction_material_focus >= 2) {
    planks_construction += 5000;
    planks_toolmaker -= 5000;
  } else if (p.construction_material_focus == 0) {
    planks_construction -= 5000;
    planks_toolmaker += 5000;
  }
  if (planks_construction < 0) planks_construction = 0;
  if (planks_toolmaker < 0) planks_toolmaker = 0;
  player->set_planks_construction(planks_construction);
  player->set_planks_toolmaker(planks_toolmaker);
  player->set_planks_boatbuilder(planks_boatbuilder);

  /* Steel distribution: toolmaker vs weaponsmith. */
  bool need_weapons = ai->is_hard_times() ||
                      player->get_knight_morale() < 50 ||
                      p.military_focus > 1;
  if (need_weapons) {
    player->set_steel_weaponsmith(65500);
    player->set_steel_toolmaker(20000);
  } else {
    player->set_steel_weaponsmith(55000);
    player->set_steel_toolmaker(45000);
  }

  /* Coal distribution */
  int coal_steel = 52400;
  int coal_weapons = 13100;
  int coal_gold = 0;
  if (phase >= BuildingPhase::PHASE_3_ADVANCED) {
    coal_steel = 26200;
    coal_weapons = 26200;
    coal_gold = 13100;
  }
  if (p.military_focus >= 2) {
    coal_steel = 19650;
    coal_weapons = 39300;
    coal_gold = 6550;
  } else if (p.gold_focus >= 2) {
    coal_steel = 26200;
    coal_weapons = 13100;
    coal_gold = 26200;
  }
  if (ai->is_hard_times()) {
    coal_steel = 40000;
    coal_weapons = 20000;
    coal_gold = 5000;
  }
  player->set_coal_steelsmelter(coal_steel);
  player->set_coal_weaponsmith(coal_weapons);
  player->set_coal_goldsmelter(coal_gold);

  /* Wheat distribution */
  player->set_wheat_pigfarm(65500);
  player->set_wheat_mill(32750);

  /* Set knight occupation levels based on aggressivity.
     Index 0 = closest to border, 3 = furthest.
     Each entry has max and delta. */
  if (p.defend_focus >= 2) {
    player->change_knight_occupation(0, 3, 0);
    player->change_knight_occupation(1, 3, 0);
    player->change_knight_occupation(2, 2, 0);
    player->change_knight_occupation(3, 1, 0);
  } else if (p.aggressivity >= 2) {
    /* Aggressive: full occupation everywhere */
    player->change_knight_occupation(0, 3, 0);
    player->change_knight_occupation(1, 3, 0);
    player->change_knight_occupation(2, 3, 0);
    player->change_knight_occupation(3, 3, 0);
  } else if (p.aggressivity >= 1) {
    /* Moderate: strong borders, lighter interior */
    player->change_knight_occupation(0, 3, 0);
    player->change_knight_occupation(1, 2, 0);
    player->change_knight_occupation(2, 1, 0);
    player->change_knight_occupation(3, 1, 0);
  } else {
    /* Passive: minimal occupation */
    player->change_knight_occupation(0, 2, 0);
    player->change_knight_occupation(1, 1, 0);
    player->change_knight_occupation(2, 0, 0);
    player->change_knight_occupation(3, 0, 0);
  }

  /* Promote idle serfs to knights if we have weapons and military buildings.
     This is the primary mechanism to reduce generic serf pileup. */
  int idle = ai->count_idle_serfs();
  int swords = ai->get_total_resource_count(Resource::TypeSword);
  int shields = ai->get_total_resource_count(Resource::TypeShield);
  int weapons = (swords < shields) ? swords : shields;
  int knights = player->get_serf_count(Serf::TypeKnight0)
              + player->get_serf_count(Serf::TypeKnight1)
              + player->get_serf_count(Serf::TypeKnight2)
              + player->get_serf_count(Serf::TypeKnight3)
              + player->get_serf_count(Serf::TypeKnight4);
  int unocc = ai->count_unoccupied_buildings();
  int mil_bld = ai->get_building_count(Building::TypeHut)
              + ai->get_building_count(Building::TypeTower)
              + ai->get_building_count(Building::TypeFortress);

  /* Serf -> knight conversion rate */
  int target_rate = 12 + p.military_focus * 3;
  if (p.aggressivity >= 2) target_rate = 20 + p.military_focus * 2;
  if (p.military_skill >= 2) target_rate += 4;
  if (ai->is_hard_times()) target_rate = 5 + p.military_focus;
  if (idle < 20 || weapons == 0 || mil_bld <= knights) {
    target_rate = 0;
  }
  if (target_rate > 25) target_rate = 25;
  player->set_serf_to_knight_rate(target_rate);

  if (p.military_skill >= 2) {
    player->set_send_strongest();
  } else if (p.military_skill == 0) {
    player->drop_send_strongest();
  }

  if (p.defend_focus >= 2) {
    if (player->get_castle_knights_wanted() < 6) {
      player->increase_castle_knights_wanted();
    }
  } else if (p.defend_focus == 0) {
    if (player->get_castle_knights_wanted() > 2) {
      player->decrease_castle_knights_wanted();
    }
  }

  /* Direct promotion: convert idle serfs when weapons stockpile exists
     and there are unoccupied military buildings */
  if (idle > 30 && weapons > 2 && unocc > 0) {
    int promote = (weapons - 2);
    if (promote > idle) promote = idle;
    if (promote > unocc) promote = unocc;
    if (promote > 0) {
      player->promote_serfs_to_knights(promote);
    }
  }

  /* Adjust flag and inventory transport priorities based on phase */
  if (phase < BuildingPhase::PHASE_3_ADVANCED) {
    /* Phase 1-2: Prioritize construction materials (planks, stone) */
    player->reset_flag_priority();
    int *prio = player->get_flag_prio();
    prio[Resource::TypePlank] = 8;   /* High priority for construction */
    prio[Resource::TypeStone] = 8;
    prio[Resource::TypeLumber] = 4;  /* Support production chain */
  } else {
    /* Phase 3+: Prioritize weapons, tools, ore */
    player->reset_flag_priority();
    int *prio = player->get_flag_prio();
    prio[Resource::TypeSteel] = 9;        /* Weapons/tools require steel */
    prio[Resource::TypeCoal] = 8;         /* Fuel for smelting */
    prio[Resource::TypeIronOre] = 7;
    prio[Resource::TypeWheat] = 6;        /* Feed workers */
    prio[Resource::TypePlank] = 5;        /* Still need for buildings */
    prio[Resource::TypeStone] = 5;
  }

  /* Inventory priorities (where resources end up) */
  player->reset_inventory_priority();
  int *inv_prio = player->get_inventory_prio();
  
  if (ai->is_hard_times()) {
    /* Hard times: focus on food delivery to mines */
    inv_prio[Resource::TypeWheat] = 9;
    inv_prio[Resource::TypeFish] = 9;
    inv_prio[Resource::TypeMeat] = 9;
  } else {
    /* Normal: balanced distribution */
    inv_prio[Resource::TypeWheat] = 6;
    inv_prio[Resource::TypeFish] = 6;
    inv_prio[Resource::TypeMeat] = 6;
    inv_prio[Resource::TypeSteel] = 7;   /* Keep steel handy */
    inv_prio[Resource::TypeCoal] = 6;
  }

  /* Manage inventory modes for multi-warehouse management */
  Game::ListInventories inventories = game->get_player_inventories(player);
  if (inventories.size() > 1) {
    /* Multiple warehouses: manage outflow to prevent hoarding */
    int inv_idx = 0;
    for (Inventory *inv : inventories) {
      if (inv_idx == 0) {
        /* Primary warehouse: accept everything, send everything */
        game->set_inventory_resource_mode(inv, 0);  /* 0 = Accept + Send */
        game->set_inventory_serf_mode(inv, 0);      /* 0 = Accept + Send */
      } else {
        /* Secondary warehouses: accept but limit outflow to avoid stalls */
        game->set_inventory_resource_mode(inv, 1);  /* 1 = Accept only (no send) */
        game->set_inventory_serf_mode(inv, 1);      /* 1 = Accept only (no send) */
      }
      inv_idx++;
    }
  } else if (inventories.size() == 1) {
    /* Single warehouse: full mode (accept + send) */
    Inventory *inv = inventories.front();
    game->set_inventory_resource_mode(inv, 0);
    game->set_inventory_serf_mode(inv, 0);
  }

  kill();
}
