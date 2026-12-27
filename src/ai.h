/*
 * ai.h - Computer opponent AI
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

#ifndef SRC_AI_H_
#define SRC_AI_H_

#include <stack>
#include <vector>
#include <set>
#include <memory>

#include "src/player.h"
#include "src/building.h"
#include "src/resource.h"
#include "src/serf.h"

class Game;
class AIState;
class SaveReaderText;
class SaveWriterText;

/* Building phases for strategic construction */
enum class BuildingPhase {
  PHASE_1_LUMBERJACK,      // Phase 1: Lumberjack + Stonecutter (base resources)
  PHASE_2_BASE_RESOURCES,  // Phase 2: Fisher, Farm, duplicates if depleted
  PHASE_3_ADVANCED,        // Phase 3: Sawmill, Mill, Forge, Military, etc.
  PHASE_4_MINERALS         // Phase 4: Prospector, mines
};

/* AI personality profile for each character face. */
typedef struct Personality {
  int smartness;                /* 0-2: quality of decisions */
  int aggressivity;             /* 0-2: how often they attack */
  int rush_affinity;            /* 0-2: early rush preference */
  int military_skill;           /* 0-2: combat effectiveness */
  int military_focus;           /* 0-2: weapon/military priority */
  int expand_focus;             /* 0-2: territorial expansion */
  int defend_focus;             /* 0-2: protect important buildings */
  int building_focus;           /* 0-2: total building ambition */
  int gold_focus;               /* 0-2: gold production priority */
  int steel_focus;              /* 0-2: coal/iron/steel priority */
  int food_focus;               /* 0-2: food production priority */
  int construction_material_focus; /* 0-2: planks/stone priority */

  int food_source_priorities[3];  /* 0=fish, 1=bread, 2=meat */
  int military_building_priorities[3]; /* 0=hut, 1=tower, 2=fortress */

  /* Attack target types */
  enum AttackTarget {
    AttackTargetRandom = 0,
    AttackTargetSmallMilitary,
    AttackTargetFoodProduction,
    AttackTargetMaterialProduction,
    AttackTargetMines,
    AttackTargetWeaponProduction,
    AttackTargetStocks,
    AttackTargetWeakest,
    AttackTargetStrongest
  };

  AttackTarget primary_target;
  AttackTarget secondary_target;
} Personality;

class AI {
 public:
  AI(Game *game, Player *player);
  virtual ~AI();

  void update(int tick_diff);

  Player *get_player() { return player; }
  bool is_finished() const { return finished_; }

  /* State stack management */
  void push_state(AIState *state);
  void pop_state();
  void kill_state();
  bool has_state() const { return !state_stack_.empty(); }
  AIState *get_current_state() const;

  /* Personality access */
  const Personality &get_personality() const { return personality_; }
  void set_personality(const Personality &p) { personality_ = p; }

  /* Hard times detection */
  bool is_hard_times() const { return hard_times_; }
  void update_hard_times();

  /* Resource tracking per inventory */
  struct StockInfo {
    MapPos pos;
    int building_count[24];
    int connected_count[24];
    int completed_count[24];
    bool needs_wood;
    bool excess_wood;
    bool needs_stone;
    bool excess_stone;
    bool has_no_coal;
    bool has_no_ironore;
    bool has_no_goldore;
    bool has_no_stone;
  };

  /* Mineral memory - per AI instance */
  struct MineralSpot {
    MapPos pos;
    Resource::Type type;
    bool confirmed;
  };

  int get_resource_count(Resource::Type type) const;
  int get_total_resource_count(Resource::Type type) const;
  int get_serf_count(Serf::Type type) const;
  bool has_building(Building::Type type) const;
  int get_building_count(Building::Type type) const;
  int get_completed_building_count(Building::Type type) const;

  /* Resource & building constraints for paced construction */
  bool has_resource_or_produces(Resource::Type res_type) const;
  bool has_productive_building(Building::Type type) const;
  bool can_afford_building(Building::Type type) const;
  Building::Type get_producer_for_resource(Resource::Type res_type) const;

  /* Active building tracking (max 3 concurrent, modulated by building_focus) */
  static const int kMaxActiveBuildingSitesBase = 3;
  int get_max_active_building_sites() const {
    /* building_focus modulates max concurrent sites: 3-5 based on focus */
    return kMaxActiveBuildingSitesBase + (personality_.building_focus >= 2 ? 2 : 
                                          personality_.building_focus >= 1 ? 1 : 0);
  }
  int get_active_building_count() const {
    return static_cast<int>(active_buildings_.size());
  }
  bool can_start_building() const {
    return get_active_building_count() < get_max_active_building_sites();
  }
  void add_active_building(unsigned int building_index);
  void remove_active_building(unsigned int building_index);
  void update_active_buildings();

  /* Resource thresholds per type */
  static int get_resource_threshold(Resource::Type type);

  bool link_flag(Flag *flag);
  bool link_flag_to_nearby_path(Flag *flag);

  static const Personality &get_character_personality(size_t face);

  static const Personality default_personalities_[11];

  /* Mineral memory (per-instance, NOT shared across AI players) */
  std::vector<MineralSpot> mineral_memory_;

  void update_stock_infos();

  /* Serf management */
  int count_idle_serfs() const;
  int count_unoccupied_buildings() const;

  /* Military analysis */
  int get_strongest_enemy_military() const;
  bool recently_lost_land() const;

  /* Save/load AI state for savegame persistence */
  void save_state(SaveWriterText &writer) const;
  void load_state(SaveReaderText &reader);

  /* Strategic weights computed from personality for cross-trait decisions */
  float get_weight_econ() const { return w_econ_; }
  float get_weight_mil() const { return w_mil_; }
  float get_weight_expand() const { return w_expand_; }
  float get_weight_risk() const { return w_risk_; }

  /* Building phase tracking (public for AIState access) */
  BuildingPhase phase_ = BuildingPhase::PHASE_1_LUMBERJACK;
  bool phase1_validated_ = false;
  bool phase2_validated_ = false;
  int resource_depleted_ticks_[Resource::TypesCount];
  int count_building(Building::Type type);

  /* Track building types that failed placement (no valid position).
     Once marked, check_building_needed will skip them permanently. */
  void mark_building_failed(Building::Type type) {
    failed_building_types_.insert(type);
  }
  bool is_building_failed(Building::Type type) const {
    return failed_building_types_.count(type) > 0;
  }

  /* Starting position analysis (set during construction) */
  int initial_space_ = 0;
  bool has_water_nearby_ = true;
  int mineral_richness_ = 0;
  int enemy_proximity_ = 999;

 protected:
  Game *game;
  Player *player;
  std::stack<AIState*> state_stack_;
  Personality personality_;
  bool finished_;
  bool hard_times_;

  int total_ticks_;
  int last_action_tick_;
  int force_knights_timer_;

  /* Active building sites being tracked (building indices) */
  std::set<unsigned int> active_buildings_;

  /* Building types that failed placement (no valid position found) */
  std::set<Building::Type> failed_building_types_;

  /* Per-inventory tracking */
  std::vector<StockInfo> stock_infos_;

  /* Territory loss tracking (defense reaction) */
  int last_land_area_ = 0;
  int last_land_loss_tick_ = -1;
  static constexpr int kLandLossReactTicks = 2000;

  /* Phase 1 minimum stock thresholds (before transitioning to Phase 2) */
  static constexpr int kPhase1MinStockPlank = 15;
  static constexpr int kPhase1MinStockStone = 15;

  /* Strategic weight fields for cross-trait decision modulation */
  float w_econ_ = 0.5f;    /* economic focus (high: more production chains) */
  float w_mil_ = 0.5f;     /* military focus (high: more weapons, stronger defense) */
  float w_expand_ = 0.5f;  /* expansion focus (high: more territory, frontier push) */
  float w_risk_ = 0.5f;    /* risk tolerance (high: attack sooner, overextend) */
  void compute_strategic_weights();

  /* Helper methods */
  void validate_phase1();
  void validate_phase2();
  Building *find_building(Building::Type type);
  void analyze_starting_position();

};

typedef std::shared_ptr<AI> PAI;

#endif  // SRC_AI_H_
