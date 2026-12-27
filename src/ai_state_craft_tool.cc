/*
 * ai_state_craft_tool.cc - AI tool crafting management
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

/*
 * Tool priority indices:
 *   0 = SHOVEL   (digger/leveler)
 *   1 = HAMMER   (builder/geologist)
 *   2 = ROD      (fisher)
 *   3 = CLEAVER  (butcher)
 *   4 = SCYTHE   (farmer)
 *   5 = AXE      (lumberjack)
 *   6 = SAW      (sawyer)
 *   7 = PICK     (miner/stonecutter)
 *   8 = PINCER   (steel smelter)
 *
 * Higher value = toolmaker produces this tool type first.
 * Range: 0-65535.
 */

AIStateCraftTool::AIStateCraftTool(int tool_type)
  : tool_type_(tool_type) {}

void
AIStateCraftTool::update(AI *ai, Game *game,
                          Player *player, int tick_diff) {
  (void)game;
  (void)tick_diff;

  if (tool_type_ >= 0 && tool_type_ < 9) {
    /* Boost a specific tool to maximum priority */
    player->set_tool_prio(tool_type_, 65500);
    kill();
    return;
  }

  /* No specific tool requested — set balanced priorities based on needs */
  if (ai->is_hard_times()) {
    /* Hard times: focus on essential economy */
    player->set_tool_prio(1, 65500);  /* HAMMER  - builders first */
    player->set_tool_prio(5, 52000);  /* AXE     - lumberjacks */
    player->set_tool_prio(6, 45000);  /* SAW     - sawyers */
    player->set_tool_prio(0, 40000);  /* SHOVEL  - diggers */
    player->set_tool_prio(7, 35000);  /* PICK    - miners */
    player->set_tool_prio(4, 26000);  /* SCYTHE  - farmers */
    player->set_tool_prio(2, 13000);  /* ROD     - fishers */
    player->set_tool_prio(3, 6500);   /* CLEAVER - butchers */
    player->set_tool_prio(8, 6500);   /* PINCER  - smelters */
  } else {
    /* Normal: balanced production */
    player->set_tool_prio(1, 65500);  /* HAMMER  */
    player->set_tool_prio(7, 45000);  /* PICK    */
    player->set_tool_prio(6, 33000);  /* SAW     */
    player->set_tool_prio(5, 26000);  /* AXE     */
    player->set_tool_prio(0, 20000);  /* SHOVEL  */
    player->set_tool_prio(4, 13000);  /* SCYTHE  */
    player->set_tool_prio(8, 13000);  /* PINCER  */
    player->set_tool_prio(2, 10000);  /* ROD     */
    player->set_tool_prio(3, 6500);   /* CLEAVER */
  }

  kill();
}
