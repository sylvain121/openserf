/*
 * * multiplayer-box.h - Multiplayer lobby UI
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
#ifndef SRC_MULTIPLAYER_BOX_H_
#define SRC_MULTIPLAYER_BOX_H_

#include <memory>
#include <string>

#include "src/gui.h"
#include "src/multiplayer-protocol.h"

class Interface;
class TextInput;

class MultiplayerBox : public GuiObject {
 public:
  explicit MultiplayerBox(Interface *interface);
  virtual ~MultiplayerBox();

 protected:
  enum class Page {
    Main = 0,
    Join,
    CreateRoom,
    JoinRoom,
    HostLobby,
    JoinLobby,
  };

  enum class DropdownKind {
    None = 0,
    Controller,
    Team,
    Color
  };

  Interface *interface_;
  Page page_;
  std::unique_ptr<TextInput> address_input_;
  std::unique_ptr<TextInput> name_input_;
  std::unique_ptr<TextInput> room_input_;
  std::string status_;
  DropdownKind open_dropdown_;
  int open_slot_;

  void draw_background();
  void draw_button(int x, int y, int w, int h, const std::string &label,
                   bool bright = true);
  bool in_rect(int cx, int cy, int x, int y, int w, int h) const;
  void draw_main();
  void draw_join();
  void draw_create_room();
  void draw_join_room();
  void draw_lobby(bool host);
  void handle_main_click(int x, int y);
  void handle_join_click(int x, int y);
  void handle_create_room_click(int x, int y);
  void handle_join_room_click(int x, int y);
  void handle_lobby_click(int x, int y, bool host);

  void close_dropdown();
  bool is_dropdown_open() const;
  void draw_dropdown_field(int x, int y, int w, int h,
                           const std::string &label, bool bright,
                           bool open);
  void draw_dropdown_overlay();
  bool handle_dropdown_click(int x, int y);
  int dropdown_option_count(DropdownKind kind) const;
  std::string dropdown_option_label(DropdownKind kind, int option) const;
  bool dropdown_option_enabled(DropdownKind kind, int slot,
                               int option) const;
  int dropdown_current_option(DropdownKind kind, int slot) const;
  void get_dropdown_rect(DropdownKind kind, int slot,
                         int *x, int *y, int *w, int *h) const;
  void get_dropdown_field_rect(DropdownKind kind, int slot,
                               int *x, int *y, int *w, int *h) const;
  void apply_dropdown_option(DropdownKind kind, int slot, int option);
  const freeserf::MpLobbyState *get_lobby_state(bool *show_host_controls,
                                                bool *is_remote_host,
                                                uint32_t *self_id) const;

  virtual void internal_draw();
  virtual bool handle_click_left(int x, int y);
  virtual bool handle_key_pressed(char key, int modifier);
};

#endif  // SRC_MULTIPLAYER_BOX_H_
