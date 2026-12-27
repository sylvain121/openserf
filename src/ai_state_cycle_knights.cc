/*
 * ai_state_cycle_knights.cc - AI knight cycling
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

AIStateCycleKnights::AIStateCycleKnights() {}

void
AIStateCycleKnights::update(AI *ai, Game *game,
                            Player *player, int tick_diff) {
  (void)ai;
  (void)game;
  (void)tick_diff;

  if (player->get_total_military_score() > 0) {
    player->cycle_knights();
  }

  kill();
}
