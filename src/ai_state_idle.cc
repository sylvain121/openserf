/*
 * ai_state_idle.cc - AI Idle state (orchestrator)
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
#include "src/log.h"

AIStateIdle::AIStateIdle()
  : last_action_tick_(0)
  , last_check_building_tick_(0)
  , last_adjust_settings_tick_(0)
  , last_process_messages_tick_(0)
  , last_destroy_tick_(0)
  , last_attack_tick_(0)
  , last_link_flags_tick_(0)
  , last_craft_tool_tick_(0)
  , last_find_minerals_tick_(0)
  , last_send_geologist_tick_(0)
  , last_cycle_knights_tick_(0)
  , last_optimize_roads_tick_(0)
  , game_started_(false) {}

void
AIStateIdle::update(AI *ai, Game *game, Player *player, int tick_diff) {
  (void)game;

  if (!game_started_) {
    game_started_ = true;
    last_action_tick_ = 0;
  }

  last_action_tick_ += tick_diff;

  const Personality &pers = ai->get_personality();
  int check_interval = 120 - (pers.smartness * 20);
  if (check_interval < 60) check_interval = 60;

  /* Check building needs every ~100 game ticks.
     This prevents the AI from building everything at once.
     The AI must wait for resources and limit active building sites. */
  if (last_action_tick_ - last_check_building_tick_ > check_interval) {
    last_check_building_tick_ = last_action_tick_;
    Log::Info["ai"] << "Idle: pushing CheckNeededBuilding";
    ai->push_state(new AIStateCheckNeededBuilding());
    return;
  }

  /* Adjust settings every ~60 ticks */
  if (last_action_tick_ - last_adjust_settings_tick_ > 60) {
    last_adjust_settings_tick_ = last_action_tick_;
    ai->push_state(new AIStateAdjustSettings());
    return;
  }

  /* Process messages every ~30 ticks */
  if (last_action_tick_ - last_process_messages_tick_ > 30) {
    last_process_messages_tick_ = last_action_tick_;
    ai->push_state(new AIStateProcessMessages());
    return;
  }

  /* Set tool priorities every ~90 ticks
     (pass -1 for balanced mode, not a specific tool) */
  if (last_action_tick_ - last_craft_tool_tick_ > 90) {
    last_craft_tool_tick_ = last_action_tick_;
    ai->push_state(new AIStateCraftTool(-1));
    return;
  }

  int mineral_interval = 240 - (pers.smartness * 30);
  if (mineral_interval < 120) mineral_interval = 120;

  /* Find minerals and build mines every ~200 ticks */
  if (last_action_tick_ - last_find_minerals_tick_ > mineral_interval) {
    last_find_minerals_tick_ = last_action_tick_;
    ai->push_state(new AIStateFindMinerals());
    return;
  }

  /* Send geologists every ~300 ticks (Phase 4+ focus) */
  if (last_action_tick_ - last_send_geologist_tick_ > 300) {
    last_send_geologist_tick_ = last_action_tick_;
    ai->push_state(new AIStateSendGeologists());
    return;
  }

  /* Destroy useless buildings every ~180 ticks */
  if (last_action_tick_ - last_destroy_tick_ > 180) {
    last_destroy_tick_ = last_action_tick_;
    ai->push_state(new AIStateDestroyUseless());
    return;
  }

  /* Link orphan flags to road network every ~250 ticks */
  if (last_action_tick_ - last_link_flags_tick_ > 250) {
    last_link_flags_tick_ = last_action_tick_;
    ai->push_state(new AIStateLinkOrphanFlags());
    return;
  }

  /* Optimize roads every ~400 ticks */
  if (last_action_tick_ - last_optimize_roads_tick_ > 400) {
    last_optimize_roads_tick_ = last_action_tick_;
    ai->push_state(new AIStateOptimizeRoads());
    return;
  }

  /* Cycle knights every ~500 ticks */
  if (last_action_tick_ - last_cycle_knights_tick_ > 500) {
    last_cycle_knights_tick_ = last_action_tick_;
    ai->push_state(new AIStateCycleKnights());
    return;
  }

  /* Attack every ~300 ticks if strong enough (faster if losing land).
     Strategic risk tolerance (w_risk) shortens interval: risk-takers
     attack more frequently, even with weaker advantage. */
  int base_attack = 320 - (pers.aggressivity * 50);
  base_attack -= static_cast<int>(ai->get_weight_risk() * 80);
  if (base_attack < 120) base_attack = 120;
  int attack_interval = ai->recently_lost_land() ? 150 : base_attack;
  if (last_action_tick_ - last_attack_tick_ > attack_interval) {
    /* Attack morale threshold: lower for aggressive/risky AIs.
       w_risk further reduces threshold (attack even with demoralized troops). */
    int morale_threshold = 35 - (pers.aggressivity * 5);  /* 35, 30, or 25 */
    morale_threshold -= static_cast<int>(ai->get_weight_risk() * 12);
    if (player->get_knight_morale() > morale_threshold) {
      last_attack_tick_ = last_action_tick_;
      ai->push_state(new AIStateAttack());
      return;
    }
  }
}
