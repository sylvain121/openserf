/*
 * interface.cc - Top-level GUI interface
 *
 * Copyright (C) 2013-2018  Jon Lund Steffensen <jonlst@gmail.com>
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

#include "src/interface.h"

#include <algorithm>
#include <chrono>
#include <cerrno>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <limits>
#include <sstream>
#include <utility>
#include <vector>

#include "src/misc.h"
#include "src/debug.h"
#include "src/data.h"
#include "src/audio.h"
#include "src/freeserf_endian.h"
#include "src/freeserf.h"
#include "src/popup.h"
#include "src/game-init.h"
#include "src/viewport.h"
#include "src/notification.h"
#include "src/panel.h"
#include "src/savegame.h"
#include "src/random.h"
#include "src/building.h"
#include "src/multiplayer-box.h"
#include "src/donation-box.h"
#include "src/multiplayer-client.h"
#include "src/multiplayer-server.h"
#include "src/multiplayer-match.h"
#include "src/multiplayer-lobby.h"
#include "src/mission.h"
#include "src/host-session.h"
#include "src/p2p-session.h"
#include "src/webrtc-bridge.h"

static freeserf::MpPlayerCommand
make_pos_cmd(freeserf::MpCommandType type, MapPos pos, PMap map,
             int32_t a1 = 0, int32_t a2 = 0, int32_t a3 = 0, int32_t a4 = 0);

// Interval between automatic save games
#define AUTOSAVE_INTERVAL  (10*60*TICKS_PER_SEC)

static uint64_t
mp_timeout_from_env() {
  const char *v = std::getenv("FREESERF_MP_SNAPSHOT_TIMEOUT_MS");
  if (v == NULL || *v == '\0') return 0;
  char *end = NULL;
  errno = 0;
  unsigned long long parsed = std::strtoull(v, &end, 10);
  if (errno != 0 || end == v || *end != '\0') return 0;
  if (parsed < 1ULL || parsed > 600000ULL) return 0;
  return static_cast<uint64_t>(parsed);
}

static uint64_t
mp_default_snapshot_timeout_ms() {
  uint64_t ms = freeserf::WebRtcBridge::ConfiguredTimeoutMs();
  if (ms >= 1 && ms <= 600000) return ms;
  ms = mp_timeout_from_env();
  if (ms >= 1 && ms <= 600000) return ms;
  return 30000;
}

Interface::Interface()
  : building_road_valid_dir(0)
  , sfx_queue{0}
  , water_in_view(false)
  , trees_in_view(false)
  , return_pos(0)
  , pinch_base_zoom_(0.f)
  , multiplayer_mode_(MultiplayerMode::None)
  , multiplayer_box_(nullptr)
  , donation_box_(nullptr)
  , remote_player_index_(0)
  , multiplayer_request_id_(1)
  , last_applied_snapshot_seq_(0)
  , has_applied_snapshot_(false)
  , remote_match_wait_start_ms_(0)
  , public_host_pending_(false)
  , remote_match_snapshot_timeout_ms_(mp_default_snapshot_timeout_ms()) {
  displayed = true;

  game = nullptr;

  map_cursor_pos = 0;
  map_cursor_type = (CursorType)0;
  build_possibility = BuildPossibilityNone;

  player = nullptr;

  /* Settings */
  config = 0x39;
  msg_flags = 0;
  return_timeout = 0;

  selected_stat_scale = StatScale30Min;
  selected_stat_aspect = StatAspectAll;
  selected_stat_resource = Resource::Type::TypePlank;

  map_cursor_sprites[0].sprite = 32;
  map_cursor_sprites[1].sprite = 33;
  map_cursor_sprites[2].sprite = 33;
  map_cursor_sprites[3].sprite = 33;
  map_cursor_sprites[4].sprite = 33;
  map_cursor_sprites[5].sprite = 33;
  map_cursor_sprites[6].sprite = 33;

  last_const_tick = 0;

  viewport = nullptr;
  panel = nullptr;
  popup = nullptr;
  init_box = nullptr;
  notification_box = nullptr;

  GameManager::get_instance().add_handler(this);
  set_game(GameManager::get_instance().get_current_game());
}

Interface::~Interface() {
  GameManager::get_instance().del_handler(this);
  leave_multiplayer();
  set_game(nullptr);

  delete viewport;
  delete panel;
  delete popup;
  delete init_box;
  delete notification_box;
  if (multiplayer_box_ != nullptr) {
    del_float(multiplayer_box_);
    delete multiplayer_box_;
    multiplayer_box_ = nullptr;
  }
  if (donation_box_ != nullptr) {
    del_float(donation_box_);
    delete donation_box_;
    donation_box_ = nullptr;
  }
}

Viewport *
Interface::get_viewport() {
  return viewport;
}

PanelBar *
Interface::get_panel_bar() {
  return panel;
}

PopupBox *
Interface::get_popup_box() {
  return popup;
}

/* Open popup box */
void
Interface::open_popup(int box) {
  if (popup == nullptr) {
    popup = new PopupBox(this);
    add_float(popup, 0, 0);
  }
  layout();
  popup->show((PopupBox::Type)box);
  if (panel != nullptr) {
    panel->update();
  }
}

/* Close the current popup. */
void
Interface::close_popup() {
  close_donation_box();
  if (popup == nullptr) {
    return;
  }
  popup->hide();
  del_float(popup);
  delete popup;
  popup = nullptr;
  update_map_cursor_pos(map_cursor_pos);
  if (panel != nullptr) {
    panel->update();
  }
}

/* Open box for starting a new game */
void
Interface::open_game_init() {
  if (init_box == nullptr) {
    init_box = new GameInitBox(this);
    add_float(init_box, 0, 0);
  }
  init_box->set_displayed(true);
  init_box->set_enabled(true);
  if (panel != nullptr) {
    panel->set_displayed(false);
  }
  if (viewport != nullptr) {
    viewport->set_enabled(false);
  }
  layout();
}

void
Interface::close_game_init() {
  if (init_box != nullptr) {
    init_box->set_displayed(false);
    del_float(init_box);
    delete init_box;
    init_box = nullptr;
  }
  if (panel != nullptr) {
    panel->set_displayed(true);
    panel->set_enabled(true);
  }
  if (viewport != nullptr) {
    viewport->set_enabled(true);
  }
  layout();

  if (game && viewport != nullptr) {
    update_map_cursor_pos(map_cursor_pos);
  }
}

/* Open box for next message in the message queue */
void
Interface::open_message() {
  if (!player->has_notification()) {
    play_sound(Audio::TypeSfxClick);
    return;
  } else if (!BIT_TEST(msg_flags, 3)) {
    msg_flags |= BIT(4);
    msg_flags |= BIT(3);
    MapPos pos = viewport->get_current_map_pos();
    return_pos = pos;
  }

  Message message = player->pop_notification();

  if (message.type == Message::TypeCallToMenu) {
    /* TODO */
  }

  if (notification_box == nullptr) {
    notification_box = new NotificationBox(this);
    add_float(notification_box, 0, 0);
  }
  notification_box->show(message);
  layout();

  if (BIT_TEST(0x8f3fe, message.type)) {
    /* Move screen to new position */
    viewport->move_to_map_pos(message.pos);
    update_map_cursor_pos(message.pos);
  }

  msg_flags |= BIT(1);
  return_timeout = 60*TICKS_PER_SEC;
  play_sound(Audio::TypeSfxClick);
}

void
Interface::return_from_message() {
  if (BIT_TEST(msg_flags, 3)) { /* Return arrow present */
    msg_flags |= BIT(4);
    msg_flags &= ~BIT(3);

    return_timeout = 0;
    viewport->move_to_map_pos(return_pos);

    if ((popup != nullptr) && (popup->get_box() == PopupBox::TypeMessage)) {
      close_popup();
    }
    play_sound(Audio::TypeSfxClick);
  }
}

void
Interface::close_message() {
  if (notification_box == nullptr) {
    return;
  }

  notification_box->set_displayed(false);
  del_float(notification_box);
  delete notification_box;
  notification_box = nullptr;
  layout();
}

/* Return the cursor type and various related values of a MapPos. */
void
Interface::get_map_cursor_type(const Player *player_, MapPos pos,
                               BuildPossibility *bld_possibility,
                               CursorType *cursor_type) {
  PMap map = game->get_map();
  if (player_ == nullptr) {
    *bld_possibility = BuildPossibilityNone;
    *cursor_type = CursorTypeClear;
    return;
  }

  if (game->can_build_castle(pos, player_)) {
    *bld_possibility = BuildPossibilityCastle;
  } else if (game->can_player_build(pos, player_) &&
       Map::map_space_from_obj[map->get_obj(pos)] ==
         Map::SpaceOpen &&
       (game->can_build_flag(map->move_down_right(pos), player_) ||
         map->has_flag(map->move_down_right(pos)))) {
    if (game->can_build_mine(pos)) {
      *bld_possibility = BuildPossibilityMine;
    } else if (game->can_build_large(pos)) {
      *bld_possibility = BuildPossibilityLarge;
    } else if (game->can_build_small(pos)) {
      *bld_possibility = BuildPossibilitySmall;
    } else if (game->can_build_flag(pos, player_)) {
      *bld_possibility = BuildPossibilityFlag;
    } else {
      *bld_possibility = BuildPossibilityNone;
    }
  } else if (game->can_build_flag(pos, player_)) {
    *bld_possibility = BuildPossibilityFlag;
  } else {
    *bld_possibility = BuildPossibilityNone;
  }

  if (map->get_obj(pos) == Map::ObjectFlag &&
    map->get_owner(pos) == player_->get_index()) {
    if (game->can_demolish_flag(pos, player_)) {
      *cursor_type = CursorTypeRemovableFlag;
    } else {
      *cursor_type = CursorTypeFlag;
    }
  } else if (!map->has_building(pos) &&
             !map->has_flag(pos)) {
    int paths = map->paths(pos);
    if (paths == 0) {
      if (map->get_obj(map->move_down_right(pos)) ==
          Map::ObjectFlag) {
        *cursor_type = CursorTypeClearByFlag;
      } else if (map->paths(map->move_down_right(pos)) == 0) {
        *cursor_type = CursorTypeClear;
      } else {
        *cursor_type = CursorTypeClearByPath;
      }
    } else if (map->get_owner(pos) == player_->get_index()) {
      *cursor_type = CursorTypePath;
    } else {
      *cursor_type = CursorTypeNone;
    }
  } else if ((map->get_obj(pos) == Map::ObjectSmallBuilding ||
              map->get_obj(pos) == Map::ObjectLargeBuilding) &&
             map->get_owner(pos) == player_->get_index()) {
    Building *bld = game->get_building_at_pos(pos);
    if (!bld->is_burning()) {
      *cursor_type = CursorTypeBuilding;
    } else {
      *cursor_type = CursorTypeNone;
    }
  } else {
    *cursor_type = CursorTypeNone;
  }
}

/* Update the interface_t object with the information returned
   in get_map_cursor_type(). */
void
Interface::determine_map_cursor_type() {
  get_map_cursor_type(player, map_cursor_pos, &build_possibility,
                      &map_cursor_type);
}

/* Update the interface_t object with the information returned
   in get_map_cursor_type(). This is sets the appropriate values
   when the player interface is in road construction mode. */
void
Interface::determine_map_cursor_type_road() {
  PMap map = game->get_map();
  MapPos pos = map_cursor_pos;
  int h = map->get_height(pos);
  int valid_dir = 0;

  for (Direction d : cycle_directions_cw()) {
    int sprite = 0;

    if (building_road.is_undo(d)) {
      sprite = 45; /* undo */
      valid_dir |= BIT(d);
    } else if (map->is_road_segment_valid(pos, d)) {
      if (building_road.is_valid_extension(map.get(), d)) {
        int h_diff = map->get_height(map->move(pos, d)) - h;
        sprite = 39 + h_diff; /* height indicators */
        valid_dir |= BIT(d);
      } else {
        sprite = 44;
      }
    } else {
      sprite = 44; /* striped */
    }
    map_cursor_sprites[d+1].sprite = sprite;
  }

  building_road_valid_dir = valid_dir;
}

/* Set the appropriate sprites for the panel buttons and the map cursor. */
void
Interface::update_interface() {
  if (!building_road.is_valid()) {
    switch (map_cursor_type) {
    case CursorTypeNone:
      map_cursor_sprites[0].sprite = 32;
      map_cursor_sprites[2].sprite = 33;
      break;
    case CursorTypeFlag:
      map_cursor_sprites[0].sprite = 51;
      map_cursor_sprites[2].sprite = 33;
      break;
    case CursorTypeRemovableFlag:
      map_cursor_sprites[0].sprite = 51;
      map_cursor_sprites[2].sprite = 33;
      break;
    case CursorTypeBuilding:
      map_cursor_sprites[0].sprite = 32;
      map_cursor_sprites[2].sprite = 33;
      break;
    case CursorTypePath:
      map_cursor_sprites[0].sprite = 52;
      map_cursor_sprites[2].sprite = 33;
      if (build_possibility != BuildPossibilityNone) {
        map_cursor_sprites[0].sprite = 47;
      }
      break;
    case CursorTypeClearByFlag:
      if (build_possibility < BuildPossibilityMine) {
        map_cursor_sprites[0].sprite = 32;
        map_cursor_sprites[2].sprite = 33;
      } else {
        map_cursor_sprites[0].sprite = 46 + build_possibility;
        map_cursor_sprites[2].sprite = 33;
      }
      break;
    case CursorTypeClearByPath:
      if (build_possibility != BuildPossibilityNone) {
        map_cursor_sprites[0].sprite = 46 + build_possibility;
        if (build_possibility == BuildPossibilityFlag) {
          map_cursor_sprites[2].sprite = 33;
        } else {
          map_cursor_sprites[2].sprite = 47;
        }
      } else {
        map_cursor_sprites[0].sprite = 32;
        map_cursor_sprites[2].sprite = 33;
      }
      break;
    case CursorTypeClear:
      if (build_possibility) {
        if (build_possibility == BuildPossibilityCastle) {
          map_cursor_sprites[0].sprite = 50;
        } else {
          map_cursor_sprites[0].sprite = 46 + build_possibility;
        }
        if (build_possibility == BuildPossibilityFlag) {
          map_cursor_sprites[2].sprite = 33;
        } else {
          map_cursor_sprites[2].sprite = 47;
        }
      } else {
        map_cursor_sprites[0].sprite = 32;
        map_cursor_sprites[2].sprite = 33;
      }
      break;
    default:
      NOT_REACHED();
      break;
    }
  }

  if (panel != nullptr) {
    panel->update();
  }
}

void
Interface::set_game(PGame new_game) {
  close_donation_box();
  if (popup != nullptr) {
    /* Close popup without touching map cursor during game swap. */
    popup->hide();
    del_float(popup);
    delete popup;
    popup = nullptr;
  }
  if (panel != nullptr) {
    del_float(panel);
    delete panel;
    panel = nullptr;
  }
  player = nullptr;
  if (viewport != nullptr) {
    del_float(viewport);
    delete viewport;
    viewport = nullptr;
  }

  game = std::move(new_game);

  if (game) {
    viewport = new Viewport(this, game->get_map());
    viewport->set_displayed(true);
    add_float(viewport, 0, 0);
  }

  layout();

  set_player(0);
}

void
Interface::set_player(unsigned int player_index) {
  if (!game) {
    if (panel != nullptr) {
      del_float(panel);
      delete panel;
      panel = nullptr;
    }
    player = nullptr;
    return;
  }

  if ((player != nullptr) && (player_index == player->get_index()) &&
      (panel != nullptr)) {
    return;
  }

  if (panel != nullptr) {
    del_float(panel);
    delete panel;
    panel = nullptr;
  }

  player = game->get_player(player_index);

  /* Move viewport to initial position */
  MapPos init_pos = game->get_map()->pos(0, 0);

  if (player != NULL) {
    panel = new PanelBar(this);
    panel->set_displayed(true);
    add_float(panel, 0, 0);
    layout();

    for (Building *building : game->get_player_buildings(player)) {
      if (building->get_type() == Building::TypeCastle) {
        init_pos = building->get_position();
      }
    }
  }

  update_map_cursor_pos(init_pos);
  viewport->move_to_map_pos(map_cursor_pos);
}

Color
Interface::get_player_color(unsigned int player_index) {
  Player::Color player_color = game->get_player(player_index)->get_color();
  Color color(player_color.red, player_color.green, player_color.blue);
  return color;
}

void
Interface::update_map_cursor_pos(MapPos pos) {
  map_cursor_pos = pos;
  if (building_road.is_valid()) {
    determine_map_cursor_type_road();
  } else {
    determine_map_cursor_type();
  }
  update_interface();
}

/* Start road construction mode for player interface. */
void
Interface::build_road_begin() {
  determine_map_cursor_type();

  if (map_cursor_type != CursorTypeFlag &&
      map_cursor_type != CursorTypeRemovableFlag) {
    update_interface();
    return;
  }

  building_road.invalidate();
  building_road.start(map_cursor_pos);
  update_map_cursor_pos(map_cursor_pos);

  panel->update();
}

/* End road construction mode for player interface. */
void
Interface::build_road_end() {
  map_cursor_sprites[1].sprite = 33;
  map_cursor_sprites[2].sprite = 33;
  map_cursor_sprites[3].sprite = 33;
  map_cursor_sprites[4].sprite = 33;
  map_cursor_sprites[5].sprite = 33;
  map_cursor_sprites[6].sprite = 33;

  building_road.invalidate();
  update_map_cursor_pos(map_cursor_pos);

  panel->update();
}

/* Build a single road segment. Return -1 on fail, 0 on successful
   construction, and 1 if this segment completed the path. */
int
Interface::build_road_segment(Direction dir) {
  if (!building_road.is_extendable()) {
    /* Max length reached */
    return -1;
  }

  building_road.extend(dir);

  MapPos dest;
  int r = game->can_build_road(building_road, player, &dest, NULL);
  if (r <= 0) {
    /* Invalid construction, undo. */
    return remove_road_segment();
  }

  if (game->get_map()->get_obj(dest) == Map::ObjectFlag) {
    /* Existing flag at destination, try to connect. */
    bool ok = false;
    if (is_remote_match()) {
      ok = build_road_command(building_road);
    } else {
      ok = game->build_road(building_road, player);
    }
    if (!ok) {
      build_road_end();
      return -1;
    } else {
      build_road_end();
      update_map_cursor_pos(dest);
      return 1;
    }
  } else if (game->get_map()->paths(dest) == 0) {
    /* No existing paths at destination, build segment. */
    update_map_cursor_pos(dest);

    /* TODO Pathway scrolling */
  } else {
    /* TODO fast split path and connect on double click */
    return -1;
  }

  return 0;
}

int
Interface::remove_road_segment() {
  MapPos dest = building_road.get_source();
  int res = 0;
  building_road.undo();
  if (building_road.get_length() == 0 ||
      game->can_build_road(building_road, player, &dest, NULL) == 0) {
    /* Road construction is no longer valid, abort. */
    build_road_end();
    res = -1;
  }

  update_map_cursor_pos(dest);

  /* TODO Pathway scrolling */

  return res;
}

/* Extend currently constructed road with an array of directions. */
int
Interface::extend_road(const Road &road) {
  Road old_road = building_road;
  for (const Direction dir : road.get_dirs()) {
    int r = build_road_segment(dir);
    if (r < 0) {
      building_road = old_road;
      return -1;
    } else if (r == 1) {
      building_road.invalidate();
      return 1;
    }
  }

  return 0;
}

void
Interface::demolish_object() {
  determine_map_cursor_type();

  if (map_cursor_type == CursorTypeRemovableFlag) {
    play_sound(Audio::TypeSfxClick);
    if (is_remote_match()) {
      submit_command(make_pos_cmd(freeserf::MpCommandType::DemolishFlag,
                                  map_cursor_pos, game->get_map()));
    } else {
      game->demolish_flag(map_cursor_pos, player);
    }
  } else if (map_cursor_type == CursorTypeBuilding) {
    Building *building = game->get_building_at_pos(map_cursor_pos);

    if (building && building->is_done() &&
        (building->get_type() == Building::TypeHut ||
         building->get_type() == Building::TypeTower ||
         building->get_type() == Building::TypeFortress)) {
      /* TODO */
    }

    play_sound(Audio::TypeSfxAhhh);
    if (is_remote_match()) {
      submit_command(make_pos_cmd(freeserf::MpCommandType::DemolishBuilding,
                                  map_cursor_pos, game->get_map()));
    } else {
      game->demolish_building(map_cursor_pos, player);
    }
  } else {
    play_sound(Audio::TypeSfxNotAccepted);
    update_interface();
  }
}

/* Build new flag. */
void
Interface::build_flag() {
  if (is_remote_match()) {
    if (!submit_command(make_pos_cmd(freeserf::MpCommandType::BuildFlag, map_cursor_pos, game->get_map()))) {
      play_sound(Audio::TypeSfxNotAccepted);
    } else {
      update_map_cursor_pos(map_cursor_pos);
    }
    return;
  }
  if (!game->build_flag(map_cursor_pos, player)) {
    play_sound(Audio::TypeSfxNotAccepted);
    return;
  }

  update_map_cursor_pos(map_cursor_pos);
}

/* Build a new building. */
void
Interface::build_building(Building::Type type) {
  if (is_remote_match()) {
    if (!submit_command(make_pos_cmd(freeserf::MpCommandType::BuildBuilding,
                                     map_cursor_pos, game->get_map(),
                                     static_cast<int32_t>(type)))) {
      play_sound(Audio::TypeSfxNotAccepted);
      return;
    }
    play_sound(Audio::TypeSfxAccepted);
    close_popup();
    MapPos flag_pos = game->get_map()->move_down_right(map_cursor_pos);
    update_map_cursor_pos(flag_pos);
    return;
  }
  if (!game->build_building(map_cursor_pos, type, player)) {
    play_sound(Audio::TypeSfxNotAccepted);
    return;
  }

  play_sound(Audio::TypeSfxAccepted);
  close_popup();

  /* Move cursor to flag. */
  MapPos flag_pos = game->get_map()->move_down_right(map_cursor_pos);
  update_map_cursor_pos(flag_pos);
}

/* Build castle. */
void
Interface::build_castle() {
  if (is_remote_match()) {
    multiplayer_status_ = "Castles are preplaced in multiplayer";
    play_sound(Audio::TypeSfxNotAccepted);
    return;
  }
  if (!game->build_castle(map_cursor_pos, player)) {
    play_sound(Audio::TypeSfxNotAccepted);
    return;
  }

  play_sound(Audio::TypeSfxAccepted);
  update_map_cursor_pos(map_cursor_pos);

  /* After human places castle, auto-place castles for AI players
     that don't have one yet. */
  place_all_castles(game, nullptr);
}

bool
Interface::place_all_castles(PGame g, std::string *error) {
  return freeserf::PlaceAllCastles(g, error);
}

void
Interface::build_road() {
  bool r = build_road_command(building_road);
  if (!r) {
    play_sound(Audio::TypeSfxNotAccepted);
    if (is_remote_match()) {
      /* Do not mutate local snapshot on send failure. */
      multiplayer_status_ = "Road command failed";
      build_road_end();
    } else {
      game->demolish_flag(map_cursor_pos, player);
    }
  } else {
    play_sound(Audio::TypeSfxAccepted);
    build_road_end();
  }
}

void
Interface::update_map_height(MapPos pos, void *data) {
  Interface *interface = reinterpret_cast<Interface*>(data);
  interface->viewport->redraw_map_pos(pos);
}

void
Interface::internal_draw() {
}

void
Interface::layout() {
  /* Compute GUI scale factor so widgets occupy the same proportion
     of the screen as they did at the original 320x200 resolution.
     The reference resolution is scaled to 640x400 (2x the original
     320x200) to make the UI occupy half the screen proportion it used
     to. We cap scale at integer values for crisp rendering. */
  int gs = std::min(width / 640, height / 400);
  if (gs < 1) gs = 1;

  int panel_x = 0;
  int panel_y = height;

  if (panel != nullptr) {
    int panel_width = 352 * gs;
    int panel_height = 40 * gs;
    panel_x = (width - panel_width) / 2;
    panel_y = height - panel_height;
    panel->set_gui_scale(gs);
    panel->move_to(panel_x, panel_y);
    panel->set_size(panel_width, panel_height);
  }

  if (popup != nullptr) {
    int popup_width = 144 * gs;
    int popup_height = 160 * gs;
    int popup_x = (width - popup_width) / 2;
    int popup_y = (height - popup_height) / 2;
    popup->set_gui_scale(gs);
    popup->move_to(popup_x, popup_y);
    popup->set_size(popup_width, popup_height);
  }

  if (init_box != nullptr) {
    int init_box_width = 360 * gs;
    int init_box_height = 256 * gs;
    int init_box_x = (width - init_box_width) / 2;
    int init_box_y = (height - init_box_height) / 2;
    init_box->set_gui_scale(gs);
    init_box->move_to(init_box_x, init_box_y);
    init_box->set_size(init_box_width, init_box_height);
  }

  if (multiplayer_box_ != nullptr) {
    int mp_width = 360 * gs;
    int mp_height = 256 * gs;
    int mp_x = (width - mp_width) / 2;
    int mp_y = (height - mp_height) / 2;
    multiplayer_box_->set_gui_scale(gs);
    multiplayer_box_->move_to(mp_x, mp_y);
    multiplayer_box_->set_size(mp_width, mp_height);
  }

  if (donation_box_ != nullptr) {
    int db_width = 220 * gs;
    int db_height = 140 * gs;
    int db_x = (width - db_width) / 2;
    int db_y = (height - db_height) / 2;
    donation_box_->set_gui_scale(gs);
    donation_box_->move_to(db_x, db_y);
    donation_box_->set_size(db_width, db_height);
  }

  if (notification_box != nullptr) {
    int notification_box_width = 200 * gs;
    int notification_box_height = 88 * gs;
    int notification_box_x = panel_x + 40 * gs;
    int notification_box_y = panel_y - notification_box_height;
    notification_box->set_gui_scale(gs);
    notification_box->move_to(notification_box_x, notification_box_y);
    notification_box->set_size(notification_box_width, notification_box_height);
  }

  if (viewport != nullptr) {
    viewport->set_size(width, height);
  }

  set_redraw();
}

static uint64_t
mp_now_ms() {
  using namespace std::chrono;
  return static_cast<uint64_t>(
    duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void
Interface::open_multiplayer_box() {
  if (multiplayer_box_ != nullptr) {
    del_float(multiplayer_box_);
    delete multiplayer_box_;
    multiplayer_box_ = nullptr;
  }
  multiplayer_box_ = new MultiplayerBox(this);
  add_float(multiplayer_box_, 0, 0);
  close_game_init();
  multiplayer_box_->set_displayed(true);
  multiplayer_box_->set_enabled(true);
  if (panel != nullptr) {
    panel->set_displayed(false);
  }
  if (viewport != nullptr) {
    viewport->set_enabled(false);
  }
  layout();
}

void
Interface::open_donation_box(int source_inventory_index, Resource::Type resource) {
  if (donation_box_ == nullptr) {
    donation_box_ = new DonationBox(this);
    add_float(donation_box_, 0, 0);
  }
  donation_box_->open(source_inventory_index, resource);
  layout();
  set_redraw();
}

void
Interface::close_donation_box() {
  if (donation_box_ == nullptr) return;
  donation_box_->set_displayed(false);
  donation_box_->set_enabled(false);
  set_redraw();
}

void
Interface::close_multiplayer_box() {
  if (multiplayer_box_ == nullptr) {
    return;
  }
  multiplayer_box_->set_displayed(false);
  multiplayer_box_->set_enabled(false);
  if (panel != nullptr) {
    panel->set_displayed(game != nullptr);
    panel->set_enabled(game != nullptr);
  }
  if (viewport != nullptr) {
    viewport->set_enabled(game != nullptr);
  }
  layout();
}

bool
Interface::host_multiplayer_server(uint16_t port, std::string *error) {
  leave_multiplayer();
  /* Restore lobby box (leave_multiplayer hides it). */
  if (multiplayer_box_ != nullptr) {
    multiplayer_box_->set_displayed(true);
    multiplayer_box_->set_enabled(true);
    if (panel != nullptr) panel->set_displayed(false);
    if (viewport != nullptr) viewport->set_enabled(false);
  }
  host_server_.reset(new freeserf::MultiplayerServer());
  std::string err;
  host_server_->SetHostName("Host");
  if (!host_server_->Start(port, &err)) {
    if (error) *error = err;
    host_server_.reset();
    multiplayer_status_ = "Host failed: " + err;
    if (multiplayer_box_ != nullptr) {
      multiplayer_box_->set_displayed(true);
      multiplayer_box_->set_enabled(true);
    }
    layout();
    return false;
  }
  multiplayer_mode_ = MultiplayerMode::HostLobby;
  multiplayer_status_ = "Hosting lobby";
  last_applied_snapshot_seq_ = 0;
  has_applied_snapshot_ = false;
  remote_match_wait_start_ms_ = 0;
  if (multiplayer_box_ != nullptr) {
    multiplayer_box_->set_displayed(true);
    multiplayer_box_->set_enabled(true);
  }
  layout();
  return true;
}

bool
Interface::join_multiplayer_server(const std::string &host, uint16_t port,
                                   const std::string &name,
                                   std::string *error) {
  leave_multiplayer();
  /* Restore lobby box (leave_multiplayer hides it). */
  if (multiplayer_box_ != nullptr) {
    multiplayer_box_->set_displayed(true);
    multiplayer_box_->set_enabled(true);
    if (panel != nullptr) panel->set_displayed(false);
    if (viewport != nullptr) viewport->set_enabled(false);
  }
  client_.reset(new freeserf::MultiplayerClient());
  std::string err;
  if (!client_->Connect(host, port, name, 3000, &err)) {
    if (error) *error = err;
    client_.reset();
    multiplayer_status_ = "Join failed: " + err;
    if (multiplayer_box_ != nullptr) {
      multiplayer_box_->set_displayed(true);
      multiplayer_box_->set_enabled(true);
    }
    layout();
    return false;
  }
  multiplayer_mode_ = MultiplayerMode::JoinLobby;
  multiplayer_status_ = "Connecting...";
  last_applied_snapshot_seq_ = 0;
  has_applied_snapshot_ = false;
  remote_match_wait_start_ms_ = 0;
  if (multiplayer_box_ != nullptr) {
    multiplayer_box_->set_displayed(true);
    multiplayer_box_->set_enabled(true);
  }
  layout();
  return true;
}

bool
Interface::create_lobby_room(const std::string &host, uint16_t port,
                             const std::string &name, std::string *error) {
  if (!join_multiplayer_server(host, port, name, error)) return false;
  if (!client_->SendCreateRoom()) {
    if (error) *error = "Failed to send create room";
    multiplayer_status_ = *error;
    return false;
  }
  multiplayer_status_ = "Creating room...";
  return true;
}

bool
Interface::join_lobby_room(const std::string &host, uint16_t port,
                           const std::string &room_id,
                           const std::string &name, std::string *error) {
  if (!join_multiplayer_server(host, port, name, error)) return false;
  if (!client_->SendJoinRoom(room_id)) {
    if (error) *error = "Failed to send join room";
    multiplayer_status_ = *error;
    return false;
  }
  multiplayer_status_ = "Joining room...";
  return true;
}

void
Interface::leave_multiplayer() {
  cleanup_p2p();
  if (host_server_) {
    host_server_->Stop();
    host_server_.reset();
  }
  if (client_) {
    client_->Close();
    client_.reset();
  }
  multiplayer_mode_ = MultiplayerMode::None;
  remote_player_index_ = 0;
  multiplayer_request_id_ = 1;
  last_applied_snapshot_seq_ = 0;
  has_applied_snapshot_ = false;
  remote_match_wait_start_ms_ = 0;
  public_host_pending_ = false;
  multiplayer_status_.clear();
  close_donation_box();
  close_multiplayer_box();
  if (panel != nullptr) {
    panel->set_displayed(game != nullptr);
    panel->set_enabled(game != nullptr);
  }
  if (viewport != nullptr) {
    viewport->set_enabled(game != nullptr);
  }
  layout();
}

bool
Interface::is_p2p_available() const {
  return freeserf::P2pSession::IsSupported();
}

void
Interface::set_remote_match_snapshot_timeout_ms(uint64_t ms) {
  if (ms < 1) ms = 1;
  if (ms > 600000) ms = 600000;
  remote_match_snapshot_timeout_ms_ = ms;
}

void
Interface::cleanup_p2p() {
  if (p2p_) {
    p2p_->CloseAll();
    p2p_.reset();
  }
  p2p_host_session_.reset();
  public_host_pending_ = false;
}

void
Interface::abort_remote_match(const std::string &status) {
  if (multiplayer_mode_ == MultiplayerMode::None && !client_ && !p2p_ &&
      !public_host_pending_) {
    return;
  }
  cleanup_p2p();
  if (client_) {
    client_->Close();
    client_.reset();
  }
  if (host_server_) {
    host_server_->Stop();
    host_server_.reset();
  }
  multiplayer_mode_ = MultiplayerMode::None;
  remote_player_index_ = 0;
  multiplayer_request_id_ = 1;
  last_applied_snapshot_seq_ = 0;
  has_applied_snapshot_ = false;
  remote_match_wait_start_ms_ = 0;
  public_host_pending_ = false;
  set_game(nullptr);
  close_donation_box();
  close_multiplayer_box();
  multiplayer_status_ = status;
  open_multiplayer_box();
}

bool
Interface::start_hosted_match(std::string *error) {
  if (!host_server_ || !host_server_->IsRunning()) {
    if (error) *error = "Server not running";
    return false;
  }
  const freeserf::MpLobbyState &lobby = host_server_->GetLobbyState();
  PGame new_game;
  std::string create_error;
  if (!freeserf::CreateMatchGame(lobby, &new_game, &create_error)) {
    if (error) *error = create_error;
    return false;
  }

  std::string start_error;
  if (!host_server_->StartMatch(new_game, &start_error)) {
    if (error) *error = start_error;
    return false;
  }

  GameManager::get_instance().set_game(new_game);
  multiplayer_mode_ = MultiplayerMode::HostMatch;
  multiplayer_status_ = "Match started";
  close_multiplayer_box();
  /* GameManager::on_new_game will call set_game and select player 0. */
  if (panel != nullptr) panel->set_displayed(true);
  if (viewport != nullptr) viewport->set_enabled(true);
  set_player(0);
  if (panel != nullptr) panel->update();
  layout();
  return true;
}

bool
Interface::start_public_hosted_match(std::string *error) {
  if (!client_ || !client_->IsConnected()) {
    if (error) *error = "Not connected";
    return false;
  }
  if (!client_->InRoom() || !client_->IsHost()) {
    if (error) *error = "Not room host";
    return false;
  }
  if (client_->HasMatchStarted()) {
    if (error) *error = "Match already started";
    return false;
  }
  if (public_host_pending_) {
    if (error) *error = "Match start already pending";
    return false;
  }
  if (!freeserf::P2pSession::IsSupported()) {
    if (error) *error = "P2P not supported on this platform yet";
    return false;
  }

  const freeserf::MpLobbyState &lobby = client_->GetLobbyState();
  std::string err;
  if (!freeserf::LobbyRules::ValidateLobbyForStart(lobby, &err)) {
    if (error) *error = err;
    return false;
  }
  PGame new_game;
  if (!freeserf::CreateMatchGame(lobby, &new_game, &err)) {
    if (error) *error = err;
    return false;
  }

  std::unique_ptr<freeserf::HostSession> host_session(new freeserf::HostSession());
  if (!host_session->Start(new_game, lobby, &err)) {
    if (error) *error = err;
    return false;
  }

  p2p_host_session_ = std::move(host_session);
  if (!client_->SendLobbyStart()) {
    p2p_host_session_.reset();
    err = client_->GetLastError();
    if (err.empty()) err = "Failed to send start";
    if (error) *error = err;
    return false;
  }

  public_host_pending_ = true;
  multiplayer_status_ = "Starting match...";
  return true;
}

void
Interface::handle_multiplayer_client_results() {
  if (!client_) return;
  freeserf::MpCommandResult res;
  while (client_->PopCommandResult(&res)) {
    if (!res.ok) {
      std::ostringstream os;
      os << "Command failed (" << res.reason << ")";
      multiplayer_status_ = os.str();
    } else {
      multiplayer_status_ = "Command accepted";
    }
  }
}

void
Interface::apply_multiplayer_snapshot() {
  if (!client_) return;
  uint32_t seq = 0;
  std::string text;
  if (!client_->TakeLatestSnapshot(&seq, &text)) {
    return;
  }
  if (has_applied_snapshot_ && seq == last_applied_snapshot_seq_) {
    return;
  }

  PGame new_game = std::make_shared<Game>();
  std::istringstream is(text);
  if (!GameStore::get_instance().read(&is, new_game.get())) {
    multiplayer_status_ = "Snapshot decode failed";
    return;
  }

  if (!new_game->get_map()) {
    multiplayer_status_ = "Snapshot invalid (no map)";
    last_applied_snapshot_seq_ = seq;
    has_applied_snapshot_ = true;
    return;
  }
  {
    unsigned int local_candidate = remote_player_index_;
    if (local_candidate >= GAME_MAX_PLAYER_COUNT) local_candidate = 0;
    Player *cand = new_game->get_player(local_candidate);
    if (cand == nullptr) cand = new_game->get_player(0);
    if (cand == nullptr) {
      multiplayer_status_ = "Snapshot invalid (no local player)";
      last_applied_snapshot_seq_ = seq;
      has_applied_snapshot_ = true;
      return;
    }
  }

  /* Preserve view state. */
  MapPos preserve_pos = 0;
  bool had_viewport = (viewport != nullptr);
  if (had_viewport) {
    preserve_pos = viewport->get_current_map_pos();
  }
  PopupBox::Type old_popup = PopupBox::TypeNone;
  unsigned int old_temp_index = 0;
  unsigned int old_building_attacked = 0;
  int old_knights_attacking = 0;
  int old_attacking_building_count = 0;
  int old_total_attacking_knights = 0;
  int old_attacking_knights[4] = {0, 0, 0, 0};
  if (player != nullptr) {
    old_temp_index = player->temp_index;
    old_building_attacked = player->building_attacked;
    old_knights_attacking = player->knights_attacking;
    old_attacking_building_count = player->attacking_building_count;
    old_total_attacking_knights = player->total_attacking_knights;
    for (int i = 0; i < 4; i++) old_attacking_knights[i] = player->attacking_knights[i];
  }
  if (popup != nullptr && popup->is_displayed()) {
    old_popup = popup->get_box();
  }

  /* Close old popup before replacing game (avoid stale pointers/state). */
  if (popup != nullptr) {
    close_popup();
  }

  /* Install new game without resetting player/viewport to castle. */
  game = new_game;

  /* Recreate viewport to bind to new map but keep camera.
     Re-add floats in correct z-order (viewport first/bottom). */
  if (viewport != nullptr) {
    del_float(viewport);
    delete viewport;
    viewport = nullptr;
  }
  if (panel != nullptr) { del_float(panel); }
  if (notification_box != nullptr) { del_float(notification_box); }
  if (multiplayer_box_ != nullptr) { del_float(multiplayer_box_); }
  if (donation_box_ != nullptr) { del_float(donation_box_); }
  if (init_box != nullptr) { del_float(init_box); }

  viewport = new Viewport(this, game->get_map());
  viewport->set_displayed(true);
  add_float(viewport, 0, 0);

  /* Keep local player selection (from match start). */
  unsigned int local = remote_player_index_;
  if (local >= GAME_MAX_PLAYER_COUNT) local = 0;
  player = game->get_player(local);
  if (player == nullptr) {
    player = game->get_player(0);
    local = 0;
    remote_player_index_ = 0;
  }

  /* Restore/preserve UI-only transient fields when safe. */
  player->temp_index = old_temp_index;
  player->building_attacked = old_building_attacked;
  player->knights_attacking = old_knights_attacking;
  player->attacking_building_count = old_attacking_building_count;
  player->total_attacking_knights = old_total_attacking_knights;
  for (int i = 0; i < 4; i++) player->attacking_knights[i] = old_attacking_knights[i];

  /* Ensure panel exists. */
  if (panel == nullptr) {
    panel = new PanelBar(this);
    panel->set_displayed(true);
  } else {
    panel->set_displayed(true);
    panel->set_enabled(true);
  }
  add_float(panel, 0, 0);

  if (notification_box != nullptr && notification_box->is_displayed()) {
    add_float(notification_box, 0, 0);
  }
  if (multiplayer_box_ != nullptr && multiplayer_box_->is_displayed()) {
    add_float(multiplayer_box_, 0, 0);
  }
  if (donation_box_ != nullptr && donation_box_->is_displayed()) {
    add_float(donation_box_, 0, 0);
  }
  if (init_box != nullptr && init_box->is_displayed()) {
    add_float(init_box, 0, 0);
  }

  /* Reopen only validated whitelist popup types. */
  auto is_settings_popup = [](PopupBox::Type t) -> bool {
    switch (t) {
      case PopupBox::TypeSettSelect:
      case PopupBox::TypeSett1:
      case PopupBox::TypeSett2:
      case PopupBox::TypeSett3:
      case PopupBox::TypeSett4:
      case PopupBox::TypeSett5:
      case PopupBox::TypeSett6:
      case PopupBox::TypeSett8:
      case PopupBox::TypeStatSelect:
      case PopupBox::TypeStat4:
      case PopupBox::TypeStatBld1:
      case PopupBox::TypeStatBld2:
      case PopupBox::TypeStatBld3:
      case PopupBox::TypeStatBld4:
      case PopupBox::TypeStat8:
      case PopupBox::TypeStat7:
      case PopupBox::TypeStat1:
      case PopupBox::TypeStat2:
      case PopupBox::TypeStat6:
      case PopupBox::TypeStat3:
      case PopupBox::TypeTransportInfo:
      case PopupBox::TypeCastleSerf:
      case PopupBox::TypeResDir:
      case PopupBox::TypeOrderedBld:
      case PopupBox::TypeDefenders:
      case PopupBox::TypeMineOutput:
      case PopupBox::TypeBld1:
      case PopupBox::TypeBld2:
      case PopupBox::TypeBld3:
      case PopupBox::TypeBld4:
      case PopupBox::TypeGroundAnalysis:
        return true;
      default:
        return false;
    }
  };

  if (old_popup == PopupBox::TypeCastleRes || old_popup == PopupBox::TypeBldStock) {
    Building *b = game->get_building(old_temp_index);
    if (b != nullptr && b->has_inventory() && !b->is_burning() &&
        b->get_owner() == player->get_index() &&
        (b->get_type() == Building::TypeCastle ||
         b->get_type() == Building::TypeStock)) {
      player->temp_index = old_temp_index;
      if (popup == nullptr) {
        popup = new PopupBox(this);
        add_float(popup, 0, 0);
      }
      popup->show(old_popup);
    } else {
      player->temp_index = 0;
      close_donation_box();
    }
  } else if (old_popup == PopupBox::TypeStartAttack ||
             old_popup == PopupBox::TypeStartAttackRedraw) {
    Building *b = game->get_building(player->building_attacked);
    if (b != nullptr && b->is_military() && b->is_done() &&
        game->are_hostile(player->get_index(), b->get_owner())) {
      if (popup == nullptr) {
        popup = new PopupBox(this);
        add_float(popup, 0, 0);
      }
      popup->show(PopupBox::TypeStartAttack);
    } else {
      player->building_attacked = 0;
      player->knights_attacking = 0;
    }
  } else if (is_settings_popup(old_popup)) {
    if (popup == nullptr) {
      popup = new PopupBox(this);
      add_float(popup, 0, 0);
    }
    popup->show(old_popup);
  } else {
    /* Unsupported/unsafe popup types (map/options/quit/etc.) are closed. */
    if (old_popup != PopupBox::TypeNone) {
      close_donation_box();
    }
  }

  /* Keep donation box on top of restored popup (if still displayed). */
  if (donation_box_ != nullptr && donation_box_->is_displayed()) {
    del_float(donation_box_);
    add_float(donation_box_, 0, 0);
  }

  layout();
  MapPos target_pos = preserve_pos;
  if (!has_applied_snapshot_) {
    /* First snapshot: center on local player's castle (new match). */
    target_pos = game->get_map()->pos(0, 0);
    if (player != nullptr) {
      for (Building *building : game->get_player_buildings(player)) {
        if (building->get_type() == Building::TypeCastle) {
          target_pos = building->get_position();
          break;
        }
      }
    }
  }
  viewport->move_to_map_pos(target_pos);
  update_map_cursor_pos(target_pos);

  last_applied_snapshot_seq_ = seq;
  has_applied_snapshot_ = true;
  multiplayer_mode_ = MultiplayerMode::JoinMatch;
  if (multiplayer_status_.empty() || multiplayer_status_ == "Loading match...") {
    multiplayer_status_ = "Connected";
  }
  close_multiplayer_box();
  if (panel != nullptr) panel->set_displayed(true);
  if (viewport != nullptr) viewport->set_enabled(true);
  set_redraw();
}

bool
Interface::submit_command(const freeserf::MpPlayerCommand &cmd,
                          std::string *error) {
  if (!is_remote_match() || !client_) {
    if (error) *error = "Not in remote match";
    return false;
  }
  freeserf::MpPlayerCommand c = cmd;
  if (c.request_id == 0) {
    c.request_id = multiplayer_request_id_++;
  }
  if (p2p_ && p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
    if (!p2p_->IsGuestOpen()) {
      if (error) *error = "P2P not connected";
      multiplayer_status_ = "P2P not connected";
      return false;
    }
    std::string err;
    std::vector<uint8_t> frame = freeserf::MpProtocol::EncodeCommand(c);
    if (!p2p_->SendGuestFrame(frame, &err)) {
      if (error) *error = err;
      multiplayer_status_ = "Send failed: " + err;
      return false;
    }
    return true;
  } else {
    if (!client_->SendCommand(c)) {
      std::string err = client_->GetLastError();
      if (error) *error = err;
      multiplayer_status_ = "Send failed: " + err;
      return false;
    }
    return true;
  }
}

static freeserf::MpPlayerCommand
make_pos_cmd(freeserf::MpCommandType type, MapPos pos, PMap map,
             int32_t a1, int32_t a2, int32_t a3, int32_t a4) {
  freeserf::MpPlayerCommand cmd;
  cmd.type = static_cast<uint8_t>(type);
  cmd.x = static_cast<int32_t>(map->pos_col(pos));
  cmd.y = static_cast<int32_t>(map->pos_row(pos));
  cmd.arg1 = a1;
  cmd.arg2 = a2;
  cmd.arg3 = a3;
  cmd.arg4 = a4;
  return cmd;
}

bool
Interface::apply_player_setting(freeserf::MpPlayerSetting setting, int index,
                                int value, int flag) {
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::PlayerSetting);
    cmd.arg1 = static_cast<int32_t>(setting);
    cmd.arg2 = index;
    cmd.arg3 = value;
    cmd.arg4 = flag;
    return submit_command(cmd);
  }
  if (!player) return false;
  std::string err;
  bool ok = freeserf::ApplyPlayerSetting(player, setting, index, value, flag, &err);
  if (!ok) {
    multiplayer_status_ = err;
  }
  return ok;
}

bool
Interface::request_donation(int source_inventory, int dest_inventory,
                            Resource::Type resource, int amount,
                            std::string *error) {
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::DonateResource);
    cmd.arg1 = source_inventory;
    cmd.arg2 = dest_inventory;
    cmd.arg3 = static_cast<int32_t>(resource);
    cmd.arg4 = amount;
    if (!submit_command(cmd, error)) return false;
    multiplayer_status_ = "Donation requested";
    return true;
  }
  if (!game) {
    if (error) *error = "No game";
    return false;
  }
  Game::DonateResult res = game->donate_resource(
      source_inventory, dest_inventory, resource, amount,
      static_cast<int>(player ? player->get_index() : -1));
  if (res != Game::DonateResult::Success) {
    if (error) {
      switch (res) {
        case Game::DonateResult::InvalidArgument: *error = "Invalid argument"; break;
        case Game::DonateResult::InvalidActor: *error = "Invalid actor"; break;
        case Game::DonateResult::NotOwner: *error = "Not owner"; break;
        case Game::DonateResult::NotAllies: *error = "Not allies"; break;
        case Game::DonateResult::NotWarehouse: *error = "Not warehouse"; break;
        case Game::DonateResult::InsufficientResources: *error = "Insufficient resources"; break;
        case Game::DonateResult::DestinationFull: *error = "Destination full"; break;
        case Game::DonateResult::SameInventory: *error = "Same inventory"; break;
        default: *error = "Donation failed"; break;
      }
    }
    return false;
  }
  multiplayer_status_ = "Donation complete";
  return true;
}

void
Interface::send_geologist_at(MapPos pos) {
  if (is_remote_match()) {
    submit_command(make_pos_cmd(freeserf::MpCommandType::SendGeologist, pos, game->get_map()));
    return;
  }
  if (!game) return;
  Flag *flag = game->get_flag_at_pos(pos);
  if (flag) {
    game->send_geologist(flag);
  }
}

void
Interface::set_inventory_resource_mode_command(Inventory *inventory, int mode) {
  if (!inventory) return;
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::SetInventoryResourceMode);
    cmd.arg1 = static_cast<int32_t>(inventory->get_index());
    cmd.arg2 = mode;
    submit_command(cmd);
    return;
  }
  if (game) game->set_inventory_resource_mode(inventory, mode);
}

void
Interface::set_inventory_serf_mode_command(Inventory *inventory, int mode) {
  if (!inventory) return;
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::SetInventorySerfMode);
    cmd.arg1 = static_cast<int32_t>(inventory->get_index());
    cmd.arg2 = mode;
    submit_command(cmd);
    return;
  }
  if (game) game->set_inventory_serf_mode(inventory, mode);
}

void
Interface::request_start_attack(int target_building_index, int knights) {
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::StartAttack);
    cmd.arg1 = target_building_index;
    cmd.arg2 = knights;
    submit_command(cmd);
    return;
  }
  if (player) {
    player->building_attacked = target_building_index;
    player->knights_attacking = knights;
    player->start_attack();
  }
}

bool
Interface::demolish_road_at(MapPos pos) {
  if (is_remote_match()) {
    return submit_command(make_pos_cmd(freeserf::MpCommandType::DemolishRoad, pos, game->get_map()));
  }
  if (!game || !player) return false;
  return game->demolish_road(pos, player);
}

bool
Interface::build_road_command(const Road &road) {
  if (is_remote_match()) {
    freeserf::MpPlayerCommand cmd;
    cmd.type = static_cast<uint8_t>(freeserf::MpCommandType::BuildRoad);
    cmd.x = static_cast<int32_t>(game->get_map()->pos_col(road.get_source()));
    cmd.y = static_cast<int32_t>(game->get_map()->pos_row(road.get_source()));
    Road::Dirs dirs = road.get_dirs();
    cmd.bytes.assign(dirs.begin(), dirs.end());
    return submit_command(cmd);
  }
  if (!game || !player) return false;
  return game->build_road(road, player);
}

bool
Interface::build_flag_at(MapPos pos) {
  if (is_remote_match()) {
    return submit_command(make_pos_cmd(freeserf::MpCommandType::BuildFlag, pos,
                                       game->get_map()));
  }
  if (!game || !player) return false;
  return game->build_flag(pos, player);
}

void
Interface::multiplayer_poll(uint64_t now_ms) {
  if (host_server_) {
    if (multiplayer_mode_ == MultiplayerMode::HostMatch) {
      /* Polled after game->update() in update(). */
    } else {
      host_server_->Poll(nullptr, now_ms);
      if (host_server_->IsMatchStarted()) {
        multiplayer_mode_ = MultiplayerMode::HostMatch;
      }
    }
  }

  if (client_) {
    client_->Poll(now_ms);

    /* Match abort from signaling. */
    {
      bool match_aborted = false;
      std::string abort_status;
      std::string abort_reason;
      while (client_->PopMatchAborted(&abort_reason)) {
        match_aborted = true;
        abort_status = abort_reason.empty() ? "Match aborted"
                                            : ("Match aborted: " + abort_reason);
      }
      if (match_aborted) {
        if (multiplayer_mode_ == MultiplayerMode::JoinMatch ||
            multiplayer_mode_ == MultiplayerMode::JoinLobby ||
            public_host_pending_ || multiplayer_mode_ == MultiplayerMode::HostMatch) {
          abort_remote_match(abort_status);
          return;
        }
      }
    }

    /* Peer left (signaling). */
    {
      uint32_t left_id = 0;
      while (client_->PopPeerLeft(&left_id)) {
        if (p2p_ && p2p_host_session_) {
          p2p_->RemovePeer(left_id);
          multiplayer_status_ = "Player left";
        } else if (p2p_ && p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
          /* Ignore other guests leaving. */
        } else {
          multiplayer_status_ = "Peer left";
        }
      }
    }

    /* Public host pending: signaling error cancels start. */
    if (public_host_pending_ && !client_->HasMatchStarted()) {
      std::string cerr = client_->GetLastError();
      if (!cerr.empty()) {
        p2p_host_session_.reset();
        public_host_pending_ = false;
        multiplayer_status_ = cerr;
        client_->ClearLastError();
        return;
      }
    }

    /* Public host: match started via signaling -> create P2P host. */
    if (public_host_pending_ && client_ && client_->HasMatchStarted()) {
      if (!p2p_host_session_) {
        abort_remote_match("P2P host error: missing host session");
        return;
      }
      std::string err;
      p2p_.reset(new freeserf::P2pSession());
      if (!p2p_->StartHost(client_->GetClientId(),
                           client_->GetIceServers(), &err)) {
        abort_remote_match("P2P host error: " + err);
        return;
      }
      const freeserf::MpLobbyState &lobby = client_->GetLobbyState();
      bool ok = true;
      for (size_t i = 0; i < lobby.slots.size(); i++) {
        const freeserf::MpLobbySlot &s = lobby.slots[i];
        if (s.controller !=
            static_cast<uint8_t>(freeserf::MpSlotController::Human)) {
          continue;
        }
        if (s.client_id == 0 || s.client_id == client_->GetClientId()) {
          continue;
        }
        if (!p2p_->AddHostPeer(s.client_id, static_cast<uint8_t>(i), &err)) {
          ok = false;
          break;
        }
      }
      if (!ok) {
        abort_remote_match("P2P host error: " + err);
        return;
      }

      GameManager::get_instance().set_game(p2p_host_session_->GetGame());
      multiplayer_mode_ = MultiplayerMode::HostMatch;
      public_host_pending_ = false;
      close_multiplayer_box();
      if (panel != nullptr) panel->set_displayed(true);
      if (viewport != nullptr) viewport->set_enabled(true);
      set_player(client_->GetLocalPlayerIndex());
      if (panel != nullptr) panel->update();
      layout();
      multiplayer_status_ = "Hosting match (P2P)";
      remote_match_wait_start_ms_ = 0;
    }

    /* Process signaling messages. */
    if (client_) {
      freeserf::MpSignalMessage sig;
      while (client_->PopSignal(&sig)) {
        if (!client_) break;
        bool can_p2p = freeserf::P2pSession::IsSupported() || (p2p_ != nullptr);
        if (!can_p2p) {
          /* Desktop/local without P2P: ignore signaling (not expected). */
          continue;
        }

        if (!p2p_ && client_->HasMatchStarted() && !client_->IsHost() &&
            freeserf::P2pSession::IsSupported()) {
          const freeserf::MpLobbyState &lobby = client_->GetLobbyState();
          if (sig.from_client_id != 0 &&
              sig.from_client_id == lobby.host_client_id) {
            std::string err;
            p2p_.reset(new freeserf::P2pSession());
            if (!p2p_->StartGuest(client_->GetClientId(),
                                  lobby.host_client_id,
                                  client_->GetIceServers(), &err)) {
              abort_remote_match("P2P error: " + err);
              return;
            }
          }
        }

        if (p2p_) {
          std::string err;
          if (!p2p_->HandleSignal(sig, &err)) {
            if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
              abort_remote_match("P2P error: " + err);
              return;
            } else {
              multiplayer_status_ = "P2P signal error: " + err;
              /* Keep host match running; bad signal from one peer. */
            }
          }
        }
      }
    }

    /* Drain P2P events. */
    if (p2p_ && client_) {
      p2p_->Poll(now_ms);
      freeserf::P2pSession::Event ev;
      while (p2p_->PopEvent(&ev)) {
        if (ev.type == freeserf::P2pSession::EventType::Signal) {
          if (client_) {
            freeserf::MpSignalMessage msg;
            msg.from_client_id = client_->GetClientId();
            msg.to_client_id = ev.client_id;
            msg.kind = ev.signal_kind;
            msg.payload = ev.data;
            if (!client_->SendSignal(msg.to_client_id,
                    static_cast<freeserf::MpSignalKind>(msg.kind),
                    msg.payload)) {
              if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
                abort_remote_match("P2P signal send failed");
                return;
              }
              multiplayer_status_ = "P2P signal send failed";
            }
          }
        } else if (ev.type == freeserf::P2pSession::EventType::Frame) {
          std::vector<uint8_t> payload(ev.data.begin(), ev.data.end());
          if (p2p_ &&
              p2p_->GetRole() == freeserf::P2pSession::Role::Host &&
              p2p_host_session_) {
            if (ev.frame_type != freeserf::MpMsgType::Command) {
              std::ostringstream os;
              os << "P2P protocol error: unexpected frame type="
                 << static_cast<unsigned int>(ev.frame_type)
                 << " client=" << ev.client_id;
              multiplayer_status_ = os.str();
              p2p_->RemovePeer(ev.client_id);
            } else {
              std::vector<freeserf::HostSession::OutgoingFrame> out;
              p2p_host_session_->HandlePeerFrame(ev.slot, ev.frame_type,
                                                 payload, now_ms, &out);
              for (size_t i = 0; i < out.size(); i++) {
                std::vector<uint8_t> frame = out[i].frame;
                if (out[i].slot == freeserf::HostSession::kBroadcastSlot) {
                  p2p_->QueueBroadcastSnapshot(frame);
                } else {
                  p2p_->QueueToSlot(static_cast<uint8_t>(out[i].slot), frame);
                }
              }
            }
          } else if (p2p_ &&
                     p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
            if (ev.frame_type != freeserf::MpMsgType::Snapshot &&
                ev.frame_type != freeserf::MpMsgType::CommandResult) {
              abort_remote_match("P2P protocol error: unexpected frame");
              return;
            }
            if (client_) {
              client_->FeedRemoteFrame(ev.frame_type, payload);
            }
          } else if (p2p_) {
            /* Unexpected p2p role/state: do not inject into WS path. */
            if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
              abort_remote_match("P2P protocol error: unexpected frame");
              return;
            }
            std::ostringstream os;
            os << "P2P protocol error: unexpected frame type="
               << static_cast<unsigned int>(ev.frame_type)
               << " client=" << ev.client_id;
            multiplayer_status_ = os.str();
            p2p_->RemovePeer(ev.client_id);
          }
          /* No p2p_ => Frame event cannot originate from P2P; ignore. */
        } else if (ev.type == freeserf::P2pSession::EventType::PeerOpen) {
          if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
            if (!has_applied_snapshot_) {
              remote_match_wait_start_ms_ = 0;
              multiplayer_status_ = "Connected (P2P), waiting for snapshot...";
            }
          } else {
            multiplayer_status_ = "Guest connected";
          }
        } else if (ev.type == freeserf::P2pSession::EventType::PeerClosed) {
          if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
            abort_remote_match("Host connection lost");
            return;
          }
          multiplayer_status_ = "Player disconnected";
        } else if (ev.type == freeserf::P2pSession::EventType::Error) {
          if (p2p_->GetRole() == freeserf::P2pSession::Role::Guest) {
            std::string msg = ev.data.empty() ? "P2P error" : ev.data;
            abort_remote_match("P2P error: " + msg);
            return;
          }
          multiplayer_status_ = ev.data.empty() ? "P2P error" :
                                                   ("P2P error: " + ev.data);
        }
      }
      /* Pump any frames queued by event handling. */
      if (p2p_) {
        p2p_->Poll(now_ms);
      }
    }

    /* Disconnect handling for client. */
    if (client_ && !client_->IsConnected()) {
      freeserf::MultiplayerClient::State st = client_->GetState();
      if (st == freeserf::MultiplayerClient::State::Error ||
          st == freeserf::MultiplayerClient::State::Disconnected) {
        std::string err = client_->GetLastError();
        std::string msg = err.empty() ? "Disconnected" : err;
        bool in_match = (multiplayer_mode_ == MultiplayerMode::HostMatch ||
                         multiplayer_mode_ == MultiplayerMode::JoinMatch ||
                         public_host_pending_ || p2p_ != nullptr);
        if (in_match) {
          abort_remote_match(msg);
          return;
        }
        multiplayer_status_ = msg;
        if (multiplayer_mode_ == MultiplayerMode::JoinLobby && multiplayer_box_) {
          multiplayer_box_->set_displayed(true);
          multiplayer_box_->set_enabled(true);
        }
      }
    }

    /* Normal client-side lobby/match snapshot logic (guest/local join). */
    if (client_ && client_->IsConnected()) {
      if (multiplayer_mode_ == MultiplayerMode::JoinLobby) {
        std::string cerr = client_->GetLastError();
        if (!cerr.empty() && cerr != "server closed") {
          multiplayer_status_ = cerr;
        } else if (multiplayer_status_.empty() ||
                   multiplayer_status_ == "Connecting..." ||
                   multiplayer_status_ == "Creating room..." ||
                   multiplayer_status_ == "Joining room...") {
          multiplayer_status_ = "In lobby";
        }
      }

      /* Do NOT run guest snapshot wait/apply for public host. */
      bool is_public_host = (p2p_host_session_ != nullptr) ||
                            (multiplayer_mode_ == MultiplayerMode::HostMatch &&
                             p2p_ != nullptr);
      if (client_->HasMatchStarted() && !is_public_host &&
          multiplayer_mode_ != MultiplayerMode::HostMatch) {
        if (!has_applied_snapshot_) {
          if (remote_match_wait_start_ms_ == 0) {
            remote_match_wait_start_ms_ = now_ms;
          }
          uint64_t waited = (now_ms >= remote_match_wait_start_ms_)
                            ? (now_ms - remote_match_wait_start_ms_) : 0;
          if (waited > remote_match_snapshot_timeout_ms_) {
            abort_remote_match("No match data from host (timeout)");
            return;
          } else if (p2p_ && p2p_->IsGuestOpen()) {
            multiplayer_status_ = "Connected (P2P), waiting for snapshot...";
          } else if (p2p_) {
            multiplayer_status_ = "Negotiating P2P...";
          } else if (freeserf::P2pSession::IsSupported()) {
            multiplayer_status_ = "Waiting for host P2P connection...";
          } else {
            multiplayer_status_ = "Loading match...";
          }
        }
        remote_player_index_ = client_->GetLocalPlayerIndex();
        apply_multiplayer_snapshot();
        if (has_applied_snapshot_) {
          remote_match_wait_start_ms_ = 0;
        }
      }
    }

    /* Command results (after possible snapshot/feed). */
    if (client_) {
      handle_multiplayer_client_results();
    }
  }
}

/* Called periodically when the game progresses. */
void
Interface::update() {
  uint64_t now_ms = mp_now_ms();
  multiplayer_poll(now_ms);

  /* Refresh lobby UI when network state changes (and while displayed). */
  if (multiplayer_box_ != nullptr && multiplayer_box_->is_displayed()) {
    multiplayer_box_->set_redraw();
  }

  if (!game) {
    /* Allow lobby UI redraw while no game. */
    set_redraw();
    return;
  }

  if (multiplayer_mode_ == MultiplayerMode::HostLobby ||
      multiplayer_mode_ == MultiplayerMode::JoinLobby) {
    /* Lobby: keep UI responsive, do not advance game. */
    if (viewport != nullptr) {
      viewport->update();
    }
    set_redraw();
    return;
  }

  if (multiplayer_mode_ == MultiplayerMode::JoinMatch) {
    /* Remote authoritative match: snapshots already applied during poll. */
  } else {
    /* Single player or host authoritative game. */
    game->update();
    if (multiplayer_mode_ == MultiplayerMode::HostMatch && host_server_) {
      host_server_->Poll(game, now_ms);
    } else if (multiplayer_mode_ == MultiplayerMode::HostMatch &&
               p2p_host_session_ && p2p_) {
      bool allow = p2p_->WantHostSnapshot();
      std::vector<freeserf::HostSession::OutgoingFrame> out;
      p2p_host_session_->Poll(now_ms, &out, false, allow);
      for (size_t i = 0; i < out.size(); i++) {
        if (out[i].slot == freeserf::HostSession::kBroadcastSlot) {
          p2p_->QueueBroadcastSnapshot(out[i].frame);
        } else {
          p2p_->QueueToSlot(static_cast<uint8_t>(out[i].slot), out[i].frame);
        }
      }
      p2p_->Poll(now_ms);
    }
  }

  int tick_diff = game->get_const_tick() - last_const_tick;
  last_const_tick = game->get_const_tick();

  /* Clear return arrow after a timeout */
  if (return_timeout < tick_diff) {
    msg_flags |= BIT(4);
    msg_flags &= ~BIT(3);
    return_timeout = 0;
  } else {
    return_timeout -= tick_diff;
  }

  const int msg_category[] = {
    -1, 5, 5, 5, 4, 0, 4, 3, 4, 5,
    5, 5, 4, 4, 4, 4, 0, 0, 0, 0
  };

  /* Handle newly enqueued messages */
  if ((player != nullptr) && player->has_message()) {
    player->drop_message();
    while (player->has_notification()) {
      Message message = player->peek_notification();
      if (BIT_TEST(config, msg_category[message.type])) {
        play_sound(Audio::TypeSfxMessage);
        msg_flags |= BIT(0);
        break;
      }
      player->pop_notification();
    }
  }

  if ((player != nullptr) && BIT_TEST(msg_flags, 1)) {
    msg_flags &= ~BIT(1);
    while (1) {
      if (!player->has_notification()) {
        msg_flags &= ~BIT(0);
        break;
      }

      Message message = player->peek_notification();
      if (BIT_TEST(config, msg_category[message.type])) break;
      player->pop_notification();
    }
  }

  if (viewport != nullptr) {
    viewport->update();
  }
  set_redraw();
}

bool
Interface::handle_key_pressed(char key, int modifier) {
  switch (key) {
    /* Interface control */
    case '\t': {
      if (modifier & 2) {
        return_from_message();
      } else {
        open_message();
      }
      break;
    }
    case 27: {
      if ((notification_box != nullptr) && notification_box->is_displayed()) {
        close_message();
      } else if ((popup != nullptr) && popup->is_displayed()) {
        close_popup();
      } else if (building_road.is_valid()) {
        build_road_end();
      }
      break;
    }

    /* Game speed */
    case '+': {
      game->speed_increase();
      break;
    }
    case '-': {
      game->speed_decrease();
      break;
    }
    case '0': {
      game->speed_reset();
      break;
    }
    case 'p': {
      game->pause();
      break;
    }

    /* Audio */
    case 's': {
      Audio &audio = Audio::get_instance();
      Audio::PPlayer splayer = audio.get_sound_player();
      if (splayer) {
        splayer->enable(!splayer->is_enabled());
      }
      break;
    }
    case 'm': {
      Audio &audio = Audio::get_instance();
      Audio::PPlayer splayer = audio.get_music_player();
      if (splayer) {
        splayer->enable(!splayer->is_enabled());
      }
      break;
    }

    /* Debug */
    case 'g': {
      viewport->switch_layer(Viewport::LayerGrid);
      break;
    }

    /* Game control */
    case 'b': {
      viewport->switch_layer(Viewport::LayerBuilds);
      break;
    }
    case 'j': {
      unsigned int index = game->get_next_player(player)->get_index();
      set_player(index);
      Log::Debug["main"] << "Switched to player #" << index;
      break;
    }
    case 'z':
      if (modifier & 1) {
        GameStore::get_instance().quick_save("quicksave", game.get());
      }
      break;
    case 'n':
      if (modifier & 1) {
        open_game_init();
      }
      break;
    case 'c':
      if (modifier & 1) {
        open_popup(PopupBox::TypeQuitConfirm);
      }
      break;

    default:
      return false;
  }

  return true;
}

bool
Interface::handle_event(const Event *event) {
  switch (event->type) {
    case Event::TypeResize:
      set_size(event->dx, event->dy);
      break;
    case Event::TypeUpdate:
      update();
      break;
    case Event::TypeDraw:
      draw(reinterpret_cast<Frame*>(event->object));
      break;
    case Event::TypeZoom:
      if (viewport != nullptr) {
        if (event->zoom_is_pinch) {
          /* Pinch zoom: ratio is relative to pinch start.
             Capture base zoom on the first event of a gesture. */
          if (pinch_base_zoom_ <= 0.f) {
            pinch_base_zoom_ = viewport->get_zoom_factor();
          }
          viewport->set_zoom_factor(pinch_base_zoom_ * event->zoom_delta);
        } else {
          /* Wheel / keyboard: multiplicative delta on current zoom */
          float current = viewport->get_zoom_factor();
          viewport->set_zoom_factor(current * event->zoom_delta);
        }
      }
      break;
    case Event::TypeZoomEnd:
      if (viewport != nullptr) {
        viewport->zoom_end();
      }
      pinch_base_zoom_ = 0.f;  /* reset for next gesture */
      break;

    default:
      return GuiObject::handle_event(event);
      break;
  }

  return true;
}

void
Interface::on_new_game(PGame new_game) {
  set_game(new_game);
}

void
Interface::on_end_game(PGame /*game*/) {
  set_game(nullptr);
}
