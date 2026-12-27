/*
 * scale.h - Data scale factor for HD asset support.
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

#ifndef SRC_SCALE_H_
#define SRC_SCALE_H_

#include "src/data.h"

/* Returns the scale factor of the currently loaded data source.
   Returns 1 for standard DOS/Amiga assets, or the value set in
   meta.ini [general] scale=N for custom HD assets. */
inline int get_data_scale() {
  Data::PSource source = Data::get_instance().get_data_source();
  if (source) {
    return static_cast<int>(source->get_scale());
  }
  return 1;
}

#endif  // SRC_SCALE_H_
