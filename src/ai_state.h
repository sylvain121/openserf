/*
 * ai_state.h - AI state declarations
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

#ifndef SRC_AI_STATE_H_
#define SRC_AI_STATE_H_

#include "src/building.h"
#include <map>

class AI;
class Game;
class Player;

/* Base class for all AI states */
class AIState {
 public:
  AIState() : finished_(false) {}
  virtual ~AIState() {}

  virtual void update(AI *ai, Game *game, Player *player, int tick_diff) = 0;
  virtual const char *get_name() const = 0;

  bool is_finished() const { return finished_; }
  void kill() { finished_ = true; }

 protected:
  bool finished_;
};

/* Idle state - orchestrator that triggers sub-states */
class AIStateIdle : public AIState {
 public:
  AIStateIdle();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "Idle"; }

 protected:
  int last_action_tick_;
  int last_check_building_tick_;
  int last_adjust_settings_tick_;
  int last_process_messages_tick_;
  int last_destroy_tick_;
  int last_attack_tick_;
  int last_link_flags_tick_;
  int last_craft_tool_tick_;
  int last_find_minerals_tick_;
  int last_send_geologist_tick_;
  int last_cycle_knights_tick_;
  int last_optimize_roads_tick_;
  bool game_started_;
};

/* Process player notifications (attacks, mine empty, etc.) */
class AIStateProcessMessages : public AIState {
 public:
  AIStateProcessMessages();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "ProcessMessages"; }
};

/* Send geologists to prospect nearby mountains */
class AIStateSendGeologists : public AIState {
 public:
  AIStateSendGeologists();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "SendGeologists"; }
};

/* Cycle knights to move strong units forward */
class AIStateCycleKnights : public AIState {
 public:
  AIStateCycleKnights();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "CycleKnights"; }
};

/* Optimize roads by adding intermediate flags */
class AIStateOptimizeRoads : public AIState {
 public:
  AIStateOptimizeRoads();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "OptimizeRoads"; }
};

/* Check which building is needed and push BuildBuilding */
class AIStateCheckNeededBuilding : public AIState {
 public:
  AIStateCheckNeededBuilding();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "CheckNeededBuilding"; }

 protected:
  int current_index_;

  bool check_building_needed(AI *ai, Player *player, Building::Type type);
  bool check_military_needed(AI *ai, Player *player, Building::Type type);
};

/* Build a specific building type */
class AIStateBuildBuilding : public AIState {
 public:
  explicit AIStateBuildBuilding(Building::Type type);
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "BuildBuilding"; }

 protected:
  Building::Type type_;
  bool searching_;
  bool built_;
  bool built_linked_;
  MapPos built_pos_;
  unsigned int building_index_;
  bool tracked_;
};

/* Adjust resource distribution settings */
class AIStateAdjustSettings : public AIState {
 public:
  AIStateAdjustSettings();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "AdjustSettings"; }

 protected:
  int step_;
};

/* Military attack logic */
class AIStateAttack : public AIState {
 public:
  AIStateAttack();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "Attack"; }
};

/* Mineral prospecting */
class AIStateFindMinerals : public AIState {
 public:
  AIStateFindMinerals();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "FindMinerals"; }
};

/* Craft a specific tool */
class AIStateCraftTool : public AIState {
 public:
  explicit AIStateCraftTool(int tool_type);
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "CraftTool"; }

 protected:
  int tool_type_;
};

/* Demolish useless buildings (empty mines, depleted stonecutters, stalled constructions) */
class AIStateDestroyUseless : public AIState {
 public:
   AIStateDestroyUseless();
   virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
   virtual const char *get_name() const { return "DestroyUseless"; }

 protected:
   /* Track progress of incomplete buildings to detect stalls.
      Map: building_index -> (progress, stall_ticks) */
   std::map<unsigned int, std::pair<int, int>> building_progress_tracker_;
};

/* Link orphaned flags to road network */
class AIStateLinkOrphanFlags : public AIState {
 public:
  AIStateLinkOrphanFlags();
  virtual void update(AI *ai, Game *game, Player *player, int tick_diff);
  virtual const char *get_name() const { return "LinkOrphanFlags"; }
};

#endif  // SRC_AI_STATE_H_
