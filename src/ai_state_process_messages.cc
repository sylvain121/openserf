/*
 * ai_state_process_messages.cc - AI message handling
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
#include "src/serf.h"
#include "src/log.h"

AIStateProcessMessages::AIStateProcessMessages() {}

void
AIStateProcessMessages::update(AI *ai, Game *game,
                               Player *player, int tick_diff) {
  (void)tick_diff;

  const Personality &pers = ai->get_personality();
  bool under_attack = false;
  bool lost_land = false;

  int processed = 0;
  while (player->has_notification() && processed < 20) {
    Message msg = player->pop_notification();
    processed++;

    switch (msg.type) {
      case Message::TypeUnderAttack:
      case Message::TypeLoseFight:
      case Message::TypeLostBuildings:
        under_attack = true;
        break;
      case Message::TypeLostLand:
        lost_land = true;
        under_attack = true;
        break;
      case Message::TypeFoundGold:
      case Message::TypeFoundIron:
      case Message::TypeFoundCoal:
      case Message::TypeFoundStone: {
        AI::MineralSpot spot;
        spot.pos = msg.pos;
        spot.confirmed = true;
        switch (msg.type) {
          case Message::TypeFoundGold:
            spot.type = Resource::TypeGoldOre;
            break;
          case Message::TypeFoundIron:
            spot.type = Resource::TypeIronOre;
            break;
          case Message::TypeFoundCoal:
            spot.type = Resource::TypeCoal;
            break;
          case Message::TypeFoundStone:
            spot.type = Resource::TypeStone;
            break;
          default:
            spot.type = Resource::TypeNone;
            break;
        }
        if (spot.type != Resource::TypeNone) {
          bool known = false;
          for (const AI::MineralSpot &s : ai->mineral_memory_) {
            if (s.pos == spot.pos) { known = true; break; }
          }
          if (!known) {
            ai->mineral_memory_.push_back(spot);
          }
        }
        break;
      }
      case Message::TypeMineEmpty:
        if (msg.pos != 0) {
          game->demolish_building(msg.pos, player);
        }
        break;
      case Message::TypeEmergencyActive:
        under_attack = true;
        break;
      default:
        break;
    }
  }

  if (under_attack) {
    player->set_send_strongest();

    player->change_knight_occupation(0, 3, 0);
    player->change_knight_occupation(1, 3, 0);
    player->change_knight_occupation(2, 2, 0);
    player->change_knight_occupation(3, 1, 0);

    if (player->get_castle_knights_wanted() < (2 + pers.defend_focus)) {
      player->increase_castle_knights_wanted();
    }
  } else if (lost_land) {
    if (player->get_castle_knights_wanted() < (2 + pers.defend_focus)) {
      player->increase_castle_knights_wanted();
    }
  }

  if (processed > 0) {
    Log::Info["ai"] << "ProcessMessages: handled=" << processed
                    << " under_attack=" << (under_attack ? 1 : 0)
                    << " lost_land=" << (lost_land ? 1 : 0);
  }

  /* Check for idle serfs via safe counter (avoids get_stats_serfs_idle crash).
     Uses count_idle_serfs() which reads Serf::TypeGeneric counter directly. */
  int total_idle = ai->count_idle_serfs();
  int total_serfs = 0;
  for (int i = 0; i < 27; i++) {
    total_serfs += player->get_serf_count(i);
  }
  
  if (total_serfs > 50 && total_idle > total_serfs / 5) {
    Log::Info["ai"] << "ProcessMessages: idle serfs=" << total_idle
                    << "/" << total_serfs << " ("
                    << (100 * total_idle / total_serfs) << "%)";
  }

  kill();
}
