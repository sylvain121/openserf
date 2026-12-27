/*
 * ai_state_link_flags.cc - AI orphan flag linker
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
#include "src/flag.h"
#include "src/log.h"

AIStateLinkOrphanFlags::AIStateLinkOrphanFlags() {}

void
AIStateLinkOrphanFlags::update(AI *ai, Game *game,
                                Player *player, int tick_diff) {
  (void)tick_diff;

  int linked = 0;

  Game::ListBuildings buildings = game->get_player_buildings(player);
  for (Building *bld : buildings) {
    if (bld == nullptr) continue;
    if (!bld->is_done()) continue;

    unsigned int flag_idx = bld->get_flag_index();
    Flag *flag = game->get_flag(flag_idx);
    if (flag == nullptr) continue;
    if (flag->paths() != 0) continue;

    Log::Info["ai"] << "LinkOrphanFlags: linking flag for building type="
                    << bld->get_type() << " at " << flag->get_position();
    if (ai->link_flag(flag)) {
      linked++;
    }
  }

  if (linked > 0) {
    Log::Info["ai"] << "LinkOrphanFlags: linked " << linked << " flags";
  }

  kill();
}
