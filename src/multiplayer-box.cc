/*
 * * multiplayer-box.cc - Multiplayer lobby UI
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
#include "src/multiplayer-box.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <sstream>
#include <string>

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif

#include "src/data.h"
#include "src/debug.h"
#include "src/freeserf.h"
#include "src/game-manager.h"
#include "src/interface.h"
#include "src/multiplayer-client.h"
#include "src/multiplayer-server.h"
#include "src/scale.h"
#include "src/text-input.h"

namespace {

static bool ip_filter(const char key, TextInput * /*text_input*/) {
  if ((key >= '0' && key <= '9') || key == '.' || key == ':' ||
      key == '-' || (key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z')) {
    return true;
  }
  return false;
}

static bool name_filter(const char key, TextInput * /*text_input*/) {
  if ((key >= 'a' && key <= 'z') || (key >= 'A' && key <= 'Z') ||
      (key >= '0' && key <= '9') || key == '_' || key == '-' || key == ' ') {
    return true;
  }
  return false;
}

static bool room_filter(const char key, TextInput * /*text_input*/) {
  char c = static_cast<char>(std::toupper(static_cast<unsigned char>(key)));
  if ((c >= 'A' && c <= 'Z') || (c >= '2' && c <= '9')) return true;
  return false;
}

static std::string slot_controller_name(uint8_t c) {
  if (c == static_cast<uint8_t>(freeserf::MpSlotController::Human)) return
      "Human";
  if (c == static_cast<uint8_t>(freeserf::MpSlotController::AI)) return "AI";
  if (c == static_cast<uint8_t>(freeserf::MpSlotController::Closed)) return
      "Closed";
  return "Open";
}

static std::string color_name(uint8_t c) {
  switch (c & 3) {
    case 0: return "Blue";
    case 1: return "Red";
    case 2: return "Green";
    case 3: return "Yellow";
  }
  return "?";
}

static std::string upper(std::string s) {
  for (size_t i = 0; i < s.size(); i++) s[i] =
      static_cast<char>(std::toupper(static_cast<unsigned char>(s[i])));
  return s;
}

static std::string default_server_address() {
#ifdef __EMSCRIPTEN__
  char host[256];
  host[0] = '\0';
  /* Write window.location.hostname into host buffer as UTF-8. */
  EM_ASM({
    var h = "";
    try {
      h = window.location.hostname || "";
    } catch (e) {
      h = "";
    }
    var max = $1 - 1;
    if (h.length > max) {
      h = h.slice(0, max);
    }
    stringToUTF8(h, $0, $1);
  }, host, static_cast<int>(sizeof(host)));
  std::string hostname(host);
  if (hostname.empty()) {
    hostname = "127.0.0.1";
  }
  bool is_ipv6 = (hostname.find(':') != std::string::npos);
  if (is_ipv6 && !hostname.empty() && hostname[0] != '[') {
    return "[" + hostname + "]:4000";
  }
  return hostname + ":4000";
#else
  return "127.0.0.1:4000";
#endif
}

static std::string truncate_label(const std::string &s, size_t max_chars) {
  if (s.size() <= max_chars) return s;
  if (max_chars <= 1) return s.substr(0, max_chars);
  return s.substr(0, max_chars - 1) + "~";
}

static std::string team_label(uint8_t team) {
  std::ostringstream os;
  os << "Alliance " << (static_cast<int>(team & 3) + 1);
  return os.str();
}

static uint8_t controller_option_value(int option) {
  switch (option) {
    case 0: return static_cast<uint8_t>(freeserf::MpSlotController::Human);
    case 1: return static_cast<uint8_t>(freeserf::MpSlotController::AI);
    case 2: return static_cast<uint8_t>(freeserf::MpSlotController::Closed);
    case 3: return static_cast<uint8_t>(freeserf::MpSlotController::Open);
  }
  return static_cast<uint8_t>(freeserf::MpSlotController::Open);
}

static const int kRowY0 = 68;
static const int kRowH = 26;
static const int kFieldH = 14;
static const int kCtrlX = 28;
static const int kCtrlW = 62;
static const int kColorX = 92;
static const int kColorW = 54;
static const int kTeamX = 148;
static const int kTeamW = 88;
static const int kFaceX = 238;
static const int kFaceW = 30;
static const int kNameX = 272;
static const int kPLabelX = 14;
static const int kDropOptionH = 14;

}  // namespace

MultiplayerBox::MultiplayerBox(Interface *interface)
  : interface_(interface)
  , page_(Page::Main)
  , address_input_(new TextInput())
  , name_input_(new TextInput())
  , room_input_(new TextInput())
  , open_dropdown_(DropdownKind::None)
  , open_slot_(-1) {
  set_size(360, 256);

  address_input_->set_filter(ip_filter);
  address_input_->set_max_length(64);
  address_input_->set_text(default_server_address());
  address_input_->set_size(200, 16);
  address_input_->set_displayed(false);
  add_float(address_input_.get(), 80, 96);

  name_input_->set_filter(name_filter);
  name_input_->set_max_length(24);
  name_input_->set_text("Player");
  name_input_->set_size(120, 16);
  name_input_->set_displayed(false);
  add_float(name_input_.get(), 80, 120);

  room_input_->set_filter(room_filter);
  room_input_->set_max_length(16);
  room_input_->set_text("");
  room_input_->set_size(120, 16);
  room_input_->set_displayed(false);
  add_float(room_input_.get(), 80, 120);
}

MultiplayerBox::~MultiplayerBox() {}

void
MultiplayerBox::draw_background() {
  int s = get_data_scale();
  unsigned int icon = 290;
  for (int by = 0; by < height; by += 8) {
    for (int bx = 0; bx < width; bx += 40) {
      frame->draw_sprite(bx * s, by * s, Data::AssetIcon, icon);
    }
    icon--;
    if (icon < 290) icon = 294;
  }
  frame->fill_rect(8 * s, 8 * s, (width - 16) * s, (height - 16) * s,
      Color(0x00, 0x00, 0x00, 0x40));
}

void
MultiplayerBox::draw_button(int x, int y, int w, int h,
                            const std::string &label, bool bright) {
  int s = get_data_scale();
  Color bg = bright ? Color(0x2b, 0x6b, 0x2b) : Color(0x55, 0x55, 0x55);
  frame->fill_rect(x * s, y * s, w * s, h * s, bg);
  frame->draw_rect(x * s, y * s, w * s, h * s, Color::white);
  frame->draw_string((x + 4) * s, (y + 4) * s, label, Color::white);
}

bool
MultiplayerBox::in_rect(int cx, int cy, int x, int y, int w, int h) const {
  return cx >= x && cx < x + w && cy >= y && cy < y + h;
}

void
MultiplayerBox::close_dropdown() {
  open_dropdown_ = DropdownKind::None;
  open_slot_ = -1;
}

bool
MultiplayerBox::is_dropdown_open() const {
  return open_dropdown_ != DropdownKind::None && open_slot_ >= 0;
}

void
MultiplayerBox::draw_dropdown_field(int x, int y, int w, int h,
                                     const std::string &label, bool bright,
                                     bool /*open*/) {
  int s = get_data_scale();
  Color bg = bright ? Color(0x2b, 0x6b, 0x2b) : Color(0x55, 0x55, 0x55);
  frame->fill_rect(x * s, y * s, w * s, h * s, bg);
  frame->draw_rect(x * s, y * s, w * s, h * s, Color::white);
  std::string shown = truncate_label(label, static_cast<size_t>((w - 12) / 6));
  frame->draw_string((x + 2) * s, (y + 3) * s, shown, Color::white);
  frame->draw_string((x + w - 8) * s, (y + 3) * s, "v",
                     bright ? Color::white : Color(0xaa, 0xaa, 0xaa));
}

void
MultiplayerBox::get_dropdown_field_rect(DropdownKind kind, int slot,
                                        int *x, int *y, int *w,
                                        int *h) const {
  int rowy = kRowY0 + slot * kRowH;
  *y = rowy - 2;
  *h = kFieldH;
  switch (kind) {
    case DropdownKind::Controller:
      *x = kCtrlX;
      *w = kCtrlW;
      break;
    case DropdownKind::Team:
      *x = kTeamX;
      *w = kTeamW;
      break;
    case DropdownKind::Color:
      *x = kColorX;
      *w = kColorW;
      break;
    default:
      *x = 0;
      *y = 0;
      *w = 0;
      *h = 0;
      break;
  }
}

int
MultiplayerBox::dropdown_option_count(DropdownKind kind) const {
  switch (kind) {
    case DropdownKind::Controller: return 4;
    case DropdownKind::Team: return 4;
    case DropdownKind::Color: return 4;
    default: return 0;
  }
}

std::string
MultiplayerBox::dropdown_option_label(DropdownKind kind, int option) const {
  if (kind == DropdownKind::Controller) {
    switch (option) {
      case 0: return "Human";
      case 1: return "AI";
      case 2: return "Closed";
      case 3: return "Open";
    }
  } else if (kind == DropdownKind::Team) {
    return team_label(static_cast<uint8_t>(option));
  } else if (kind == DropdownKind::Color) {
    return color_name(static_cast<uint8_t>(option));
  }
  return "";
}

const freeserf::MpLobbyState *
MultiplayerBox::get_lobby_state(bool *show_host_controls, bool *is_remote_host,
                                uint32_t *self_id) const {
  if (show_host_controls) *show_host_controls = false;
  if (is_remote_host) *is_remote_host = false;
  if (self_id) *self_id = 0;
  freeserf::MultiplayerClient *client = interface_->get_multiplayer_client();
  freeserf::MultiplayerServer *server = interface_->get_multiplayer_server();
  bool host = (page_ == Page::HostLobby);
  bool remote_host = (!host && client != nullptr && client->IsHost());
  if (show_host_controls) *show_host_controls = host || remote_host;
  if (is_remote_host) *is_remote_host = remote_host;
  if (host && server) {
    return &server->GetLobbyState();
  }
  if (client) {
    if (self_id) *self_id = client->GetClientId();
    return &client->GetLobbyState();
  }
  return nullptr;
}

int
MultiplayerBox::dropdown_current_option(DropdownKind kind, int slot) const {
  bool show_host = false;
  bool remote_host = false;
  uint32_t self_id = 0;
  const freeserf::MpLobbyState *lobby =
      get_lobby_state(&show_host, &remote_host, &self_id);
  (void)show_host; (void)remote_host; (void)self_id;
  if (lobby == nullptr || slot < 0 ||
      slot >= static_cast<int>(lobby->slots.size())) {
    return -1;
  }
  if (kind == DropdownKind::Controller) {
    uint8_t c = lobby->slots[slot].controller;
    if (c == static_cast<uint8_t>(freeserf::MpSlotController::Human)) return 0;
    if (c == static_cast<uint8_t>(freeserf::MpSlotController::AI)) return 1;
    if (c == static_cast<uint8_t>(freeserf::MpSlotController::Closed)) return 2;
    return 3;
  } else if (kind == DropdownKind::Team) {
    return static_cast<int>(lobby->slots[slot].team & 3);
  } else if (kind == DropdownKind::Color) {
    return static_cast<int>(lobby->slots[slot].color & 3);
  }
  return -1;
}

bool
MultiplayerBox::dropdown_option_enabled(DropdownKind kind, int slot,
                                        int option) const {
  bool show_host = false;
  bool remote_host = false;
  uint32_t self_id = 0;
  const freeserf::MpLobbyState *lobby =
      get_lobby_state(&show_host, &remote_host, &self_id);
  (void)remote_host; (void)self_id;
  if (lobby == nullptr || slot < 0 ||
      slot >= static_cast<int>(lobby->slots.size())) {
    return false;
  }
  if (kind == DropdownKind::Controller) {
    if (!show_host) return false;
    uint8_t cur = lobby->slots[slot].controller;
    bool is_human =
        (cur == static_cast<uint8_t>(freeserf::MpSlotController::Human));
    uint8_t val = controller_option_value(option);
    if (is_human) {
      return val == cur;
    }
    if (val == static_cast<uint8_t>(freeserf::MpSlotController::Human)) {
      return false;
    }
    return true;
  } else if (kind == DropdownKind::Team) {
    if (!show_host) return false;
    bool active = (lobby->slots[slot].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
        lobby->slots[slot].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::AI));
    return active;
  } else if (kind == DropdownKind::Color) {
    bool active = (lobby->slots[slot].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
        lobby->slots[slot].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::AI));
    if (!active) return false;
    if (show_host) return true;
    bool is_self = (self_id != 0 && lobby->slots[slot].client_id == self_id);
    return is_self;
  }
  return false;
}

void
MultiplayerBox::get_dropdown_rect(DropdownKind kind, int slot,
                                  int *x, int *y, int *w, int *h) const {
  int fx, fy, fw, fh;
  get_dropdown_field_rect(kind, slot, &fx, &fy, &fw, &fh);
  int count = dropdown_option_count(kind);
  int oh = count * kDropOptionH;
  int ox = fx;
  int oy = fy + fh;
  if (oy + oh > 196) {
    oy = fy - oh;
  }
  if (oy < 10) oy = 10;
  *x = ox;
  *y = oy;
  *w = fw;
  *h = oh;
}

void
MultiplayerBox::draw_dropdown_overlay() {
  if (!is_dropdown_open()) return;
  int slot = open_slot_;
  DropdownKind kind = open_dropdown_;
  int count = dropdown_option_count(kind);
  int x, y, w, h;
  get_dropdown_rect(kind, slot, &x, &y, &w, &h);
  int s = get_data_scale();
  frame->fill_rect(x * s, y * s, w * s, h * s, Color(0x20, 0x20, 0x20));
  frame->draw_rect(x * s, y * s, w * s, h * s, Color::white);
  int current = dropdown_current_option(kind, slot);
  for (int i = 0; i < count; i++) {
    int oy = y + i * kDropOptionH;
    bool enabled = dropdown_option_enabled(kind, slot, i);
    bool selected = (i == current);
    if (selected) {
      frame->fill_rect((x + 1) * s, (oy + 1) * s, (w - 2) * s,
                       (kDropOptionH - 2) * s, Color(0x2b, 0x6b, 0x2b));
    }
    Color text_color = enabled ? Color::white : Color(0x88, 0x88, 0x88);
    std::string label = dropdown_option_label(kind, i);
    frame->draw_string((x + 3) * s, (oy + 3) * s, label, text_color);
  }
}

void
MultiplayerBox::apply_dropdown_option(DropdownKind kind, int slot, int option) {
  bool show_host = false;
  bool remote_host = false;
  uint32_t self_id = 0;
  const freeserf::MpLobbyState *lobby =
      get_lobby_state(&show_host, &remote_host, &self_id);
  (void)self_id;
  if (lobby == nullptr || slot < 0 ||
      slot >= static_cast<int>(lobby->slots.size())) {
    close_dropdown();
    return;
  }

  freeserf::MultiplayerClient *client = interface_->get_multiplayer_client();
  freeserf::MultiplayerServer *server = interface_->get_multiplayer_server();
  bool host = (page_ == Page::HostLobby);

  if (kind == DropdownKind::Controller) {
    uint8_t cur = lobby->slots[slot].controller;
    uint8_t next = controller_option_value(option);
    if (next == cur) {
      close_dropdown();
      return;
    }
    bool is_human =
        (cur == static_cast<uint8_t>(freeserf::MpSlotController::Human));
    if (is_human) {
      status_ = "Human slot cannot be changed";
      close_dropdown();
      return;
    }
    if (next == static_cast<uint8_t>(freeserf::MpSlotController::Human)) {
      status_ = "Humans join via Open slots";
      close_dropdown();
      return;
    }
    std::string err;
    if (host) {
      if (server == nullptr) { close_dropdown(); return; }
      server->SetSlotController(slot,
          static_cast<freeserf::MpSlotController>(next), &err);
    } else {
      if (client == nullptr) { close_dropdown(); return; }
      client->SendLobbySetSlot(static_cast<uint8_t>(slot), next,
                               lobby->slots[slot].team,
                               lobby->slots[slot].ai_face);
    }
    status_ = err;
    close_dropdown();
    return;
  }

  if (kind == DropdownKind::Team) {
    uint8_t team = static_cast<uint8_t>(option & 3);
    if (team == lobby->slots[slot].team) {
      close_dropdown();
      return;
    }
    std::string err;
    if (host) {
      if (server == nullptr) { close_dropdown(); return; }
      server->SetSlotTeam(slot, static_cast<int>(team), &err);
    } else {
      if (client == nullptr) { close_dropdown(); return; }
      client->SendLobbySetTeam(static_cast<uint8_t>(slot), team);
    }
    status_ = err;
    close_dropdown();
    return;
  }

  if (kind == DropdownKind::Color) {
    uint8_t color = static_cast<uint8_t>(option & 3);
    if (color == lobby->slots[slot].color) {
      close_dropdown();
      return;
    }
    std::string err;
    if (host) {
      if (server == nullptr) { close_dropdown(); return; }
      server->SetSlotColor(slot, static_cast<int>(color), &err);
    } else {
      if (client == nullptr) { close_dropdown(); return; }
      client->SendLobbySetColor(static_cast<uint8_t>(slot), color);
    }
    status_ = err;
    close_dropdown();
    return;
  }
}

bool
MultiplayerBox::handle_dropdown_click(int x, int y) {
  if (!is_dropdown_open()) return false;
  int slot = open_slot_;
  DropdownKind kind = open_dropdown_;
  int rx, ry, rw, rh;
  get_dropdown_rect(kind, slot, &rx, &ry, &rw, &rh);
  if (!in_rect(x, y, rx, ry, rw, rh)) {
    return false;
  }
  int index = (y - ry) / kDropOptionH;
  int count = dropdown_option_count(kind);
  if (index < 0 || index >= count) {
    return true;
  }
  if (!dropdown_option_enabled(kind, slot, index)) {
    /* Disabled selection: show status but do not apply. */
    if (kind == DropdownKind::Controller) {
      bool show_host = false;
      bool remote_host = false;
      uint32_t self_id = 0;
      const freeserf::MpLobbyState *lobby =
          get_lobby_state(&show_host, &remote_host, &self_id);
      (void)show_host; (void)remote_host; (void)self_id;
      if (lobby != nullptr && slot >= 0 &&
          slot < static_cast<int>(lobby->slots.size())) {
        uint8_t cur = lobby->slots[slot].controller;
        bool is_human = (cur ==
            static_cast<uint8_t>(freeserf::MpSlotController::Human));
        if (is_human) {
          status_ = "Human slot cannot be changed";
        } else {
          status_ = "Humans join via Open slots";
        }
      }
    }
    close_dropdown();
    return true;
  }
  apply_dropdown_option(kind, slot, index);
  return true;
}

void
MultiplayerBox::internal_draw() {
  draw_background();
  int s = get_data_scale();
  frame->draw_string(16 * s, 16 * s, "MULTIPLAYER", Color::green, Color::black);

  switch (page_) {
    case Page::Main: draw_main(); break;
    case Page::Join: draw_join(); break;
    case Page::CreateRoom: draw_create_room(); break;
    case Page::JoinRoom: draw_join_room(); break;
    case Page::HostLobby: draw_lobby(true); break;
    case Page::JoinLobby: draw_lobby(false); break;
  }

  std::string status = status_;
  if (status.empty()) status = interface_->get_multiplayer_status();
  if (!status.empty()) {
    frame->draw_string(16 * s, 236 * s, status, Color::white, Color::black);
  }
}

void
MultiplayerBox::draw_main() {
  draw_button(80, 50, 200, 24, "Create room");
  draw_button(80, 82, 200, 24, "Join room");
#ifdef __EMSCRIPTEN__
  draw_button(80, 114, 200, 24, "Host locally", false);
#else
  draw_button(80, 114, 200, 24, "Host locally");
#endif
  draw_button(80, 146, 200, 24, "Join locally");
  draw_button(80, 178, 200, 24, "Back");
  address_input_->set_displayed(false);
  name_input_->set_displayed(false);
  room_input_->set_displayed(false);
}

void
MultiplayerBox::draw_join() {
  int s = get_data_scale();
  frame->draw_string(20 * s, 100 * s, "Address:", Color::white);
  frame->draw_string(20 * s, 124 * s, "Name:", Color::white);
  draw_button(80, 160, 90, 24, "Connect");
  draw_button(180, 160, 90, 24, "Back");
  address_input_->move_to(80, 96);
  name_input_->move_to(80, 120);
  address_input_->set_displayed(true);
  name_input_->set_displayed(true);
  room_input_->set_displayed(false);
}

void
MultiplayerBox::draw_create_room() {
  int s = get_data_scale();
  frame->draw_string(20 * s, 100 * s, "Server:", Color::white);
  frame->draw_string(20 * s, 124 * s, "Name:", Color::white);
  draw_button(80, 160, 90, 24, "Create");
  draw_button(180, 160, 90, 24, "Back");
  address_input_->move_to(80, 96);
  name_input_->move_to(80, 120);
  address_input_->set_displayed(true);
  name_input_->set_displayed(true);
  room_input_->set_displayed(false);
}

void
MultiplayerBox::draw_join_room() {
  int s = get_data_scale();
  frame->draw_string(20 * s, 80 * s, "Server:", Color::white);
  frame->draw_string(20 * s, 104 * s, "Room:", Color::white);
  frame->draw_string(20 * s, 128 * s, "Name:", Color::white);
  draw_button(80, 160, 90, 24, "Join");
  draw_button(180, 160, 90, 24, "Back");
  address_input_->move_to(80, 76);
  room_input_->move_to(80, 100);
  name_input_->move_to(80, 124);
  address_input_->set_displayed(true);
  room_input_->set_displayed(true);
  name_input_->set_displayed(true);
}

void
MultiplayerBox::draw_lobby(bool host) {
  address_input_->set_displayed(false);
  name_input_->set_displayed(false);
  room_input_->set_displayed(false);
  int s = get_data_scale();

  const freeserf::MpLobbyState *lobby = nullptr;
  uint32_t self_id = 0;
  bool is_remote_host = false;
  freeserf::MultiplayerClient *client = interface_->get_multiplayer_client();
  freeserf::MultiplayerServer *server = interface_->get_multiplayer_server();
  if (host && server) {
    lobby = &server->GetLobbyState();
  } else if (client) {
    lobby = &client->GetLobbyState();
    self_id = client->GetClientId();
    is_remote_host = client->IsHost();
  }

  bool show_host_controls = host || is_remote_host;
  frame->draw_string(20 * s, 34 * s,
      show_host_controls ? "Host lobby" : "Join lobby", Color::white);
  if (lobby != nullptr && !lobby->room_id.empty()) {
    std::string rid = "ROOM ID: " + lobby->room_id;
    frame->draw_string(180 * s, 34 * s, rid, Color::green, Color::black);
  }

  if (lobby == nullptr) {
    frame->draw_string(20 * s, 60 * s, "No lobby state", Color::white);
  } else {
    int active_count = 0;
    for (size_t i = 0; i < lobby->slots.size(); i++) {
      if (lobby->slots[i].controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
          lobby->slots[i].controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::AI)) {
        active_count++;
      }
    }
    std::ostringstream ss;
    ss << "Map " << static_cast<int>(lobby->map_size)
       << " Players " << active_count;
    frame->draw_string(20 * s, 48 * s, ss.str(), Color::white);
    if (show_host_controls) {
      draw_button(304, 46, 40, 14, "Map", true);
    }

    for (size_t i = 0; i < lobby->slots.size() && i < 4; i++) {
      int y = kRowY0 + static_cast<int>(i) * kRowH;
      const freeserf::MpLobbySlot &slot = lobby->slots[i];
      bool is_self = (self_id != 0 && slot.client_id == self_id);
      bool active = (slot.controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
          slot.controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::AI));
      bool is_human = (slot.controller ==
          static_cast<uint8_t>(freeserf::MpSlotController::Human));
      bool is_ai = (slot.controller ==
          static_cast<uint8_t>(freeserf::MpSlotController::AI));

      std::ostringstream p;
      p << "P" << (static_cast<int>(i) + 1);
      frame->draw_string(kPLabelX * s, y * s, p.str(),
                         Color::white, Color::black);

      std::string ctrl_label = slot_controller_name(slot.controller);
      bool ctrl_bright = show_host_controls;
      bool ctrl_open =
          (is_dropdown_open() && open_dropdown_ == DropdownKind::Controller &&
           open_slot_ == static_cast<int>(i));
      if (show_host_controls) {
        draw_dropdown_field(kCtrlX, y - 2, kCtrlW, kFieldH, ctrl_label,
                            ctrl_bright, ctrl_open);
      } else {
        /* Read-only for non-host guests. */
        frame->draw_string((kCtrlX + 2) * s, (y + 1) * s, ctrl_label,
                           Color::white, Color::black);
      }

      if (active) {
        bool can_color = show_host_controls || is_self;
        bool color_open =
            (is_dropdown_open() && open_dropdown_ == DropdownKind::Color &&
             open_slot_ == static_cast<int>(i));
        if (can_color) {
          draw_dropdown_field(kColorX, y - 2, kColorW, kFieldH,
                              color_name(slot.color), true, color_open);
        } else {
          frame->draw_string((kColorX + 2) * s, (y + 1) * s,
                             color_name(slot.color), Color::white,
                             Color::black);
        }

        bool can_team = show_host_controls;
        bool team_open =
            (is_dropdown_open() && open_dropdown_ == DropdownKind::Team &&
             open_slot_ == static_cast<int>(i));
        std::string tlabel = team_label(slot.team);
        if (can_team) {
          draw_dropdown_field(kTeamX, y - 2, kTeamW, kFieldH, tlabel, true,
                              team_open);
        } else {
          frame->draw_string((kTeamX + 2) * s, (y + 1) * s, tlabel,
                             Color::white, Color::black);
        }
      }

      if (is_ai && show_host_controls) {
        std::ostringstream fl;
        fl << "F" << static_cast<int>(slot.ai_face);
        draw_button(kFaceX, y - 2, kFaceW, kFieldH, fl.str(), true);
      } else if (is_ai) {
        std::ostringstream fl;
        fl << "F" << static_cast<int>(slot.ai_face);
        frame->draw_string((kFaceX + 2) * s, (y + 1) * s, fl.str(),
                           Color::white, Color::black);
      }

      std::string info;
      if (is_human) {
        std::string tail;
        if (slot.client_id != 0) {
          tail = slot.ready ? " READY" : " NOT READY";
        } else {
          tail = " (open)";
        }
        if (is_self) tail += " (you)";
        if (!slot.name.empty()) {
          info = slot.name + tail;
        } else {
          info = tail;
        }
        if (!info.empty() && info[0] == ' ') info = info.substr(1);
      }
      if (!info.empty()) {
        frame->draw_string(kNameX * s, y * s, truncate_label(info, 12),
                           Color::white, Color::black);
      }
    }

    draw_dropdown_overlay();
  }

  if (show_host_controls) {
    draw_button(20, 196, 90, 20, "Start");
    draw_button(120, 196, 90, 20, "Leave");
  } else {
    bool ready = false;
    if (client && lobby) {
      uint32_t cid = client->GetClientId();
      for (size_t i = 0; i < lobby->slots.size(); i++) {
        if (lobby->slots[i].client_id == cid
            && cid != 0) { ready = lobby->slots[i].ready != 0; break; }
      }
    }
    draw_button(20, 196, 120, 20, ready ? "Not Ready" : "Ready");
    draw_button(150, 196, 90, 20, "Leave");
    frame->draw_string(20 * s, 180 * s, "Waiting for host...", Color::white);
  }
}

bool
MultiplayerBox::handle_click_left(int cx, int cy) {
  switch (page_) {
    case Page::Main: handle_main_click(cx, cy); break;
    case Page::Join: handle_join_click(cx, cy); break;
    case Page::CreateRoom: handle_create_room_click(cx, cy); break;
    case Page::JoinRoom: handle_join_room_click(cx, cy); break;
    case Page::HostLobby: handle_lobby_click(cx, cy, true); break;
    case Page::JoinLobby: handle_lobby_click(cx, cy, false); break;
  }
  set_redraw();
  return true;
}

static bool parse_host_port(const std::string &addr, std::string *host,
    uint16_t *port) {
  std::string h = addr;
  uint16_t p = 4000;
  size_t colon = addr.rfind(':');
  if (colon != std::string::npos) {
    h = addr.substr(0, colon);
    std::string ps = addr.substr(colon + 1);
    if (!ps.empty()) p = static_cast<uint16_t>(atoi(ps.c_str()));
  }
  if (h.empty()) h = "127.0.0.1";
  if (p == 0) p = 4000;
  if (host) *host = h;
  if (port) *port = p;
  return true;
}

void
MultiplayerBox::handle_main_click(int x, int y) {
  if (in_rect(x, y, 80, 50, 200, 24)) {
    close_dropdown();
    page_ = Page::CreateRoom; status_.clear();
  } else if (in_rect(x, y, 80, 82, 200, 24)) {
    close_dropdown();
    page_ = Page::JoinRoom; status_.clear();
  } else if (in_rect(x, y, 80, 114, 200, 24)) {
#ifdef __EMSCRIPTEN__
    status_ = "Use Create room to host from browser";
#else
    std::string err;
    if (interface_->host_multiplayer_server(4000, &err)) {
      close_dropdown();
      page_ = Page::HostLobby;
      status_ = "Local host on port 4000";
    } else {
      status_ = err;
    }
#endif
  } else if (in_rect(x, y, 80, 146, 200, 24)) {
    close_dropdown();
    page_ = Page::Join; status_.clear();
  } else if (in_rect(x, y, 80, 178, 200, 24)) {
    close_dropdown();
    interface_->close_multiplayer_box();
    interface_->open_game_init();
  }
}

void
MultiplayerBox::handle_join_click(int x, int y) {
  if (in_rect(x, y, 80, 160, 90, 24)) {
    std::string host; uint16_t port = 4000;
    parse_host_port(address_input_->get_text(), &host, &port);
    std::string name = name_input_->get_text();
    if (name.empty()) name = "Player";
    std::string err;
    if (interface_->join_multiplayer_server(host, port, name, &err)) {
      close_dropdown();
      page_ = Page::JoinLobby;
      status_.clear();
    } else {
      status_ = err;
    }
  } else if (in_rect(x, y, 180, 160, 90, 24)) {
    close_dropdown();
    page_ = Page::Main; status_.clear();
  }
}

void
MultiplayerBox::handle_create_room_click(int x, int y) {
  if (in_rect(x, y, 80, 160, 90, 24)) {
    std::string host; uint16_t port = 4000;
    parse_host_port(address_input_->get_text(), &host, &port);
    std::string name = name_input_->get_text();
    if (name.empty()) name = "Player";
    std::string err;
    if (interface_->create_lobby_room(host, port, name, &err)) {
      close_dropdown();
      page_ = Page::JoinLobby;
      status_.clear();
    } else {
      status_ = err;
    }
  } else if (in_rect(x, y, 180, 160, 90, 24)) {
    close_dropdown();
    page_ = Page::Main; status_.clear();
  }
}

void
MultiplayerBox::handle_join_room_click(int x, int y) {
  if (in_rect(x, y, 80, 160, 90, 24)) {
    std::string host; uint16_t port = 4000;
    parse_host_port(address_input_->get_text(), &host, &port);
    std::string name = name_input_->get_text();
    if (name.empty()) name = "Player";
    std::string room = upper(room_input_->get_text());
    std::string err;
    if (interface_->join_lobby_room(host, port, room, name, &err)) {
      close_dropdown();
      page_ = Page::JoinLobby;
      status_.clear();
    } else {
      status_ = err;
    }
  } else if (in_rect(x, y, 180, 160, 90, 24)) {
    close_dropdown();
    page_ = Page::Main; status_.clear();
  }
}

void
MultiplayerBox::handle_lobby_click(int x, int y, bool host) {
  freeserf::MultiplayerClient *client = interface_->get_multiplayer_client();
  freeserf::MultiplayerServer *server = interface_->get_multiplayer_server();
  bool is_remote_host = (!host && client != nullptr && client->IsHost());

  if (is_dropdown_open()) {
    if (handle_dropdown_click(x, y)) {
      return;
    }
    /* Click outside dropdown closes it and is consumed. */
    close_dropdown();
    return;
  }

  if (host || is_remote_host) {
    const freeserf::MpLobbyState *lobby = nullptr;
    if (host) {
      if (server == nullptr) { page_ = Page::Main; return; }
      lobby = &server->GetLobbyState();
    } else {
      if (client == nullptr) { page_ = Page::Main; return; }
      lobby = &client->GetLobbyState();
    }

    /* Settings: map only (counts are derived from controllers). */
    if (in_rect(x, y, 304, 46, 40, 14)) {
      int ms = static_cast<int>(lobby->map_size) + 1;
      if (ms > 10) ms = 3;
      std::string err;
      if (host) {
        server->SetLobbySettings(ms, lobby->human_count, lobby->ai_count,
                                 &err);
      } else {
        client->SendLobbySetSettings(static_cast<uint8_t>(ms),
                                     lobby->human_count, lobby->ai_count);
      }
      status_ = err;
      return;
    }

    for (size_t i = 0; i < lobby->slots.size() && i < 4; i++) {
      int rowy = kRowY0 + static_cast<int>(i) * kRowH;
      bool active = (lobby->slots[i].controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
          lobby->slots[i].controller ==
              static_cast<uint8_t>(freeserf::MpSlotController::AI));
      bool is_ai = (lobby->slots[i].controller ==
          static_cast<uint8_t>(freeserf::MpSlotController::AI));

      if (in_rect(x, y, kCtrlX, rowy - 2, kCtrlW, kFieldH)) {
        open_dropdown_ = DropdownKind::Controller;
        open_slot_ = static_cast<int>(i);
        return;
      }

      if (active && in_rect(x, y, kColorX, rowy - 2, kColorW, kFieldH)) {
        open_dropdown_ = DropdownKind::Color;
        open_slot_ = static_cast<int>(i);
        return;
      }
      if (active && in_rect(x, y, kTeamX, rowy - 2, kTeamW, kFieldH)) {
        open_dropdown_ = DropdownKind::Team;
        open_slot_ = static_cast<int>(i);
        return;
      }
      if (is_ai && in_rect(x, y, kFaceX, rowy - 2, kFaceW, kFieldH)) {
        int face = static_cast<int>(lobby->slots[i].ai_face);
        face++;
        if (face < 1 || face > 11) face = 1;
        std::string err;
        if (host) {
          server->SetSlotAiFace(static_cast<int>(i), face, &err);
        } else {
          client->SendLobbySetAiFace(static_cast<uint8_t>(i),
                                     static_cast<uint8_t>(face));
        }
        status_ = err;
        return;
      }
    }

    if (in_rect(x, y, 20, 196, 90, 20)) {
      if (host) {
        std::string err;
        if (!interface_->start_hosted_match(&err)) {
          status_ = err.empty() ? "Start failed" : err;
        } else {
          status_ = "Started";
        }
      } else {
        if (!interface_->is_p2p_available()) {
          status_ = "P2P not supported on this platform yet";
        } else {
          std::string err;
          if (!interface_->start_public_hosted_match(&err)) {
            status_ = err.empty() ? "Start failed" : err;
          } else {
            /* Let interface status drive updates/cancellations. */
            status_.clear();
          }
        }
      }
      return;
    }
    if (in_rect(x, y, 120, 196, 90, 20)) {
      close_dropdown();
      interface_->leave_multiplayer();
      page_ = Page::Main; status_.clear();
      interface_->open_game_init();
      return;
    }
    return;
  }

  if (client == nullptr) { page_ = Page::Main; return; }
  const freeserf::MpLobbyState &lobby = client->GetLobbyState();
  uint32_t cid = client->GetClientId();

  /* Allow own color change */
  for (size_t i = 0; i < lobby.slots.size() && i < 4; i++) {
    int rowy = kRowY0 + static_cast<int>(i) * kRowH;
    bool is_self = (cid != 0 && lobby.slots[i].client_id == cid);
    bool active = (lobby.slots[i].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::Human) ||
        lobby.slots[i].controller ==
            static_cast<uint8_t>(freeserf::MpSlotController::AI));
    if (active && is_self && in_rect(x, y, kColorX, rowy - 2, kColorW,
                                     kFieldH)) {
      open_dropdown_ = DropdownKind::Color;
      open_slot_ = static_cast<int>(i);
      return;
    }
  }

  if (in_rect(x, y, 20, 196, 120, 20)) {
    bool ready = false;
    for (size_t i = 0; i < lobby.slots.size(); i++) {
      if (lobby.slots[i].client_id == cid
          && cid != 0) { ready = lobby.slots[i].ready != 0; break; }
    }
    client->SendReady(!ready);
    status_ = ready ? "Not ready" : "Ready";
    return;
  }
  if (in_rect(x, y, 150, 196, 90, 20)) {
    close_dropdown();
    interface_->leave_multiplayer();
    page_ = Page::Main; status_.clear();
    interface_->open_game_init();
    return;
  }
}

bool
MultiplayerBox::handle_key_pressed(char key, int /*modifier*/) {
  if (key == 27) { /* ESC */
    if (is_dropdown_open()) {
      close_dropdown();
      set_redraw();
      return true;
    }
    if (page_ == Page::Main) {
      interface_->close_multiplayer_box();
      interface_->open_game_init();
    } else if (page_ == Page::Join || page_ == Page::CreateRoom
        || page_ == Page::JoinRoom) {
      page_ = Page::Main;
      status_.clear();
      address_input_->set_displayed(false);
      name_input_->set_displayed(false);
      room_input_->set_displayed(false);
    } else {
      close_dropdown();
      interface_->leave_multiplayer();
      page_ = Page::Main;
      status_.clear();
      address_input_->set_displayed(false);
      name_input_->set_displayed(false);
      room_input_->set_displayed(false);
      interface_->open_game_init();
    }
    set_redraw();
    return true;
  }
  return false;
}
