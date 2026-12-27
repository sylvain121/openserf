/*
 * * multiplayer-match.h - Shared multiplayer match creation helpers
 *
 * Copyright (C) 2026  The FreeSerf contributors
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
#ifndef SRC_MULTIPLAYER_MATCH_H_
#define SRC_MULTIPLAYER_MATCH_H_

#include <string>

#include "src/game.h"
#include "src/multiplayer-protocol.h"

namespace freeserf {

bool PlaceAllCastles(PGame game, std::string *error);
bool CreateMatchGame(const MpLobbyState &lobby, PGame *game,
                      std::string *error);

}  // namespace freeserf

#endif  // SRC_MULTIPLAYER_MATCH_H_
