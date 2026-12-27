/*
 * ai_state_attack.cc - AI military attack logic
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

#include <vector>

/* Maximum knights to commit based on target building type */
static int
max_knights_for_target(Building::Type type) {
  switch (type) {
    case Building::TypeHut:      return 3;
    case Building::TypeTower:    return 6;
    case Building::TypeFortress: return 12;
    case Building::TypeCastle:   return 20;
    default:                     return 0;
  }
}

/* Return true if building type matches the given target category */
static bool
building_type_matches_target(Building::Type type,
                              Personality::AttackTarget target) {
  switch (target) {
    case Personality::AttackTargetSmallMilitary:
      return type == Building::TypeHut || type == Building::TypeTower;
    case Personality::AttackTargetFoodProduction:
      return type == Building::TypeFisher ||
             type == Building::TypeFarm ||
             type == Building::TypeMill ||
             type == Building::TypeBaker ||
             type == Building::TypePigFarm ||
             type == Building::TypeButcher;
    case Personality::AttackTargetMaterialProduction:
      return type == Building::TypeLumberjack ||
             type == Building::TypeStonecutter ||
             type == Building::TypeSawmill ||
             type == Building::TypeForester;
    case Personality::AttackTargetMines:
      return type == Building::TypeCoalMine ||
             type == Building::TypeIronMine ||
             type == Building::TypeGoldMine ||
             type == Building::TypeStoneMine;
    case Personality::AttackTargetWeaponProduction:
      return type == Building::TypeSteelSmelter ||
             type == Building::TypeToolMaker ||
             type == Building::TypeWeaponSmith ||
             type == Building::TypeGoldSmelter;
    case Personality::AttackTargetStocks:
      return type == Building::TypeStock;
    default:
      return false;
  }
}

/* Find the nearest enemy building matching `target_type` within `radius`
   of `pos`. Returns 0 if none found. */
static MapPos
find_nearest_enemy_building_of_target(MapPos pos, Player *enemy_player,
                                       Game *game, Personality::AttackTarget target,
                                       unsigned int radius) {
  MapPos nearest = 0;
  unsigned int nearest_dist = radius + 1;
  Game::ListBuildings buildings = game->get_player_buildings(enemy_player);
  PMap map = game->get_map();
  for (Building *bld : buildings) {
    if (bld == nullptr) continue;
    if (!bld->is_done()) continue;
    if (bld->is_burning()) continue;
    Building::Type btype = bld->get_type();
    if (!building_type_matches_target(btype, target)) continue;
    MapPos bpos = bld->get_position();
    int dx = map->dist_x(pos, bpos);
    if (dx < 0) dx = -dx;
    int dy = map->dist_y(pos, bpos);
    if (dy < 0) dy = -dy;
    unsigned int dist = static_cast<unsigned int>(dx > dy ? dx : dy);
    if (dist < nearest_dist) {
      nearest = bpos;
      nearest_dist = dist;
    }
  }
  return nearest;
}

static int
count_buildings_by_type(Player *player, Game *game,
                        const std::vector<Building::Type> &types) {
  int count = 0;
  Game::ListBuildings buildings = game->get_player_buildings(player);
  for (Building *building : buildings) {
    if (building == nullptr) continue;
    if (building->is_burning()) continue;
    if (!building->is_done()) continue;
    Building::Type btype = building->get_type();
    for (Building::Type want : types) {
      if (btype == want) {
        count++;
        break;
      }
    }
  }
  return count;
}

static int
score_player_for_target(Player *player, Game *game,
                        Personality::AttackTarget target) {
  switch (target) {
    case Personality::AttackTargetFoodProduction:
      return count_buildings_by_type(player, game, {
        Building::TypeFisher,
        Building::TypeFarm,
        Building::TypeMill,
        Building::TypeBaker,
        Building::TypePigFarm,
        Building::TypeButcher
      });
    case Personality::AttackTargetMaterialProduction:
      return count_buildings_by_type(player, game, {
        Building::TypeLumberjack,
        Building::TypeStonecutter,
        Building::TypeSawmill,
        Building::TypeForester
      });
    case Personality::AttackTargetMines:
      return count_buildings_by_type(player, game, {
        Building::TypeStoneMine,
        Building::TypeCoalMine,
        Building::TypeIronMine,
        Building::TypeGoldMine
      });
    case Personality::AttackTargetWeaponProduction:
      return count_buildings_by_type(player, game, {
        Building::TypeSteelSmelter,
        Building::TypeToolMaker,
        Building::TypeWeaponSmith,
        Building::TypeGoldSmelter
      });
    case Personality::AttackTargetStocks:
      return count_buildings_by_type(player, game, {
        Building::TypeStock
      });
    case Personality::AttackTargetSmallMilitary: {
      int huts = count_buildings_by_type(player, game, {Building::TypeHut});
      int towers = count_buildings_by_type(player, game, {Building::TypeTower});
      return huts * 2 + towers;
    }
    default:
      return 0;
  }
}

static Player *
pick_target_by_preference(const std::vector<Player*> &candidates,
                          Game *game,
                          Personality::AttackTarget target) {
  if (candidates.empty()) return nullptr;

  if (target == Personality::AttackTargetRandom) {
    unsigned int rnd = game->random_int();
    return candidates[rnd % candidates.size()];
  }

  if (target == Personality::AttackTargetWeakest ||
      target == Personality::AttackTargetStrongest) {
    Player *best = nullptr;
    int best_score = 0;
    for (Player *enemy : candidates) {
      int score = enemy->get_total_military_score();
      if (best == nullptr) {
        best = enemy;
        best_score = score;
        continue;
      }
      if (target == Personality::AttackTargetWeakest) {
        if (score < best_score) {
          best = enemy;
          best_score = score;
        }
      } else {
        if (score > best_score) {
          best = enemy;
          best_score = score;
        }
      }
    }
    return best;
  }

  Player *best = nullptr;
  int best_score = 0;
  for (Player *enemy : candidates) {
    int score = score_player_for_target(enemy, game, target);
    if (score > best_score || best == nullptr) {
      best = enemy;
      best_score = score;
    }
  }

  if (best_score == 0) return nullptr;
  return best;
}

AIStateAttack::AIStateAttack() {}

void
AIStateAttack::update(AI *ai, Game *game, Player *player, int tick_diff) {
  (void)tick_diff;

  const Personality &pers = ai->get_personality();
  int player_index = player->get_index();

  /* Find enemy players */
  Player *target_player = nullptr;

  /* Attack threshold depends on aggressivity and strategic risk tolerance:
     - Base: aggressivity 0 = 2x, 1 = 1.5x, 2 = 1.2x
     - w_risk reduces threshold (more aggressive, attacks at lower advantage)
     - Rush affinity caps max threshold */
  int ratio_threshold[3] = { 200, 150, 120 };
  int threshold = ratio_threshold[pers.aggressivity];
  threshold -= static_cast<int>(ai->get_weight_risk() * 40);
  if (threshold < 100) threshold = 100;
  if (pers.rush_affinity >= 2 && threshold > 130) threshold = 130;

  std::vector<Player*> candidates;
  for (unsigned int i = 0; i < GAME_MAX_PLAYER_COUNT; i++) {
    if (!game->are_hostile(static_cast<unsigned int>(player_index), i)) continue;
    Player *enemy = game->get_player(i);
    if (enemy == nullptr) continue;
    if (!enemy->has_castle()) continue;

    int enemy_mil = enemy->get_total_military_score();
    int my_mil = player->get_total_military_score();

    /* Check if we have sufficient advantage */
    if (enemy_mil == 0 || (my_mil * 100) > (enemy_mil * threshold)) {
      candidates.push_back(enemy);
    }
  }

  target_player = pick_target_by_preference(candidates, game,
                                            pers.primary_target);
  if (target_player == nullptr) {
    target_player = pick_target_by_preference(candidates, game,
                                              pers.secondary_target);
  }

  if (target_player == nullptr && !candidates.empty()) {
    unsigned int rnd = game->random_int();
    target_player = candidates[rnd % candidates.size()];
  }

  if (target_player == nullptr) {
    kill();
    return;
  }

  /* Determine target type for proximity-based building selection.
     When primary_target is economic (Food/Mines/Material/Weapons/Stock),
     the AI will prioritize attacking military buildings closest to
     those target buildings (to directly threaten the enemy economy). */
  Personality::AttackTarget econ_target = pers.primary_target;
  bool use_proximity = (econ_target != Personality::AttackTargetRandom &&
                        econ_target != Personality::AttackTargetWeakest &&
                        econ_target != Personality::AttackTargetStrongest);

  /* Collect attackable military buildings with scores based on proximity
     to target-type buildings (higher score = better target). */
  struct TargetScore {
    Building *building;
    int score;
  };
  std::vector<TargetScore> candidates_mil;
  Game::ListBuildings buildings = game->get_player_buildings(target_player);
  PMap map = game->get_map();

  for (Building *building : buildings) {
    if (building == nullptr) continue;
    if (building->is_burning()) continue;
    if (!building->is_done()) continue;
    if (building->get_threat_level() < 2) continue;

    Building::Type btype = building->get_type();
    if (btype != Building::TypeHut &&
        btype != Building::TypeTower &&
        btype != Building::TypeFortress &&
        btype != Building::TypeCastle) {
      continue;
    }

    /* Score: proximity to target-type buildings */
    int score = 0;
    MapPos mpos = building->get_position();

    if (use_proximity) {
      MapPos target_bld = find_nearest_enemy_building_of_target(
          mpos, target_player, game, econ_target, 30);
      if (target_bld != 0) {
        int dx = map->dist_x(mpos, target_bld);
        if (dx < 0) dx = -dx;
        int dy = map->dist_y(mpos, target_bld);
        if (dy < 0) dy = -dy;
        int dist = (dx > dy ? dx : dy);
        /* Closer to target = higher score (cap at 30 distance) */
        score = 50 - static_cast<int>(dist);
        if (score < 0) score = 0;
      }
    }

    /* Bonus for higher threat level (closer to border) */
    score += building->get_threat_level() * 5;

    candidates_mil.push_back({building, score});
  }

  /* Sort by score descending (best target first) */
  int best_idx = -1;
  int best_score = -1;
  for (size_t i = 0; i < candidates_mil.size(); i++) {
    if (candidates_mil[i].score > best_score) {
      best_score = candidates_mil[i].score;
      best_idx = static_cast<int>(i);
    }
  }

  if (best_idx < 0) { kill(); return; }

  Building *target_building = candidates_mil[best_idx].building;

  MapPos pos = target_building->get_position();

  /* Step 1: Set target building */
  player->building_attacked = target_building->get_index();

  /* Step 2: Compute available knights for this target position */
  int available = player->knights_available_for_attack(pos);
  if (available <= 0) { kill(); return; }

  /* Step 3: Set number of knights to send.
     Aggressive AIs send more; cautious AIs send fewer. */
  Building::Type btype = target_building->get_type();
  int max_send = max_knights_for_target(btype);
  int to_send = available;
  if (to_send > max_send) to_send = max_send;

  /* Knight commitment modulated by personality + strategic weights:
     - w_risk: risk-takers overcommit (send more knights)
     - w_mil: military-focused AIs commit more effectively
     - Cautious AIs (agg 0): send half base */
  float commit_ratio = 1.0f;
  if (pers.aggressivity == 0) {
    commit_ratio = 0.5f;
  }
  commit_ratio += ai->get_weight_risk() * 0.3f;
  commit_ratio += ai->get_weight_mil() * 0.2f;
  if (commit_ratio > 1.5f) commit_ratio = 1.5f;
  to_send = static_cast<int>(static_cast<float>(to_send) * commit_ratio);
  if (to_send > max_send) to_send = max_send;

  if (to_send <= 0) { kill(); return; }
  player->knights_attacking = to_send;

  Log::Info["ai"] << "Attack: target=" << target_player->get_index()
                  << " building=" << target_building->get_index()
                  << " type=" << btype << " knights=" << to_send
                  << " score=" << best_score;

  /* Step 4: Launch attack */
  player->start_attack();

  kill();
}
