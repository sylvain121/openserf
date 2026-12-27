/*
 * donation-box.cc - Resource donation UI
 */

#include "src/donation-box.h"

#include <algorithm>
#include <sstream>
#include <vector>

#include "src/building.h"
#include "src/data.h"
#include "src/scale.h"
#include "src/game.h"
#include "src/interface.h"
#include "src/inventory.h"
#include "src/player.h"

DonationBox::DonationBox(Interface *interface)
  : interface_(interface)
  , source_inventory_index_(-1)
  , dest_inventory_index_(-1)
  , resource_(Resource::TypePlank)
  , amount_(1) {
  set_size(220, 140);
  set_displayed(false);
}

DonationBox::~DonationBox() {
}

void
DonationBox::open(int source_inventory_index, Resource::Type resource) {
  source_inventory_index_ = source_inventory_index;
  resource_ = resource;
  amount_ = 1;
  status_.clear();
  dest_inventory_index_ = -1;
  find_default_dest();
  set_displayed(true);
  set_enabled(true);
  set_redraw();
}

void
DonationBox::draw_background() {
  int s = get_data_scale();
  frame->fill_rect(0, 0, width * s, height * s, Color(0x20, 0x40, 0x20));
  frame->draw_rect(0, 0, width * s, height * s, Color::white);
}

void
DonationBox::draw_button(int x, int y, int w, int h, const std::string &label) {
  int s = get_data_scale();
  frame->fill_rect(x * s, y * s, w * s, h * s, Color(0x44, 0x44, 0x44));
  frame->draw_rect(x * s, y * s, w * s, h * s, Color::white);
  frame->draw_string((x + 2) * s, (y + 3) * s, label, Color::white);
}

bool
DonationBox::in_rect(int cx, int cy, int x, int y, int w, int h) const {
  return cx >= x && cx < x + w && cy >= y && cy < y + h;
}

const char *
DonationBox::resource_name(Resource::Type t) const {
  static const char *names[] = {
    "Fish","Pig","Meat","Wheat","Flour","Bread",
    "Lumber","Plank","Boat","Stone","IronOre","Steel","Coal",
    "GoldOre","GoldBar","Shovel","Hammer","Rod","Cleaver",
    "Scythe","Axe","Saw","Pick","Pincer","Sword","Shield"
  };
  int idx = static_cast<int>(t);
  if (idx < 0 || idx > 25) return "?";
  return names[idx];
}

int
DonationBox::available_amount() const {
  PGame game = interface_->get_game();
  if (!game) return 0;
  Inventory *inv = game->get_inventory(static_cast<unsigned int>(source_inventory_index_));
  if (!inv) return 0;
  return inv->get_count_of(resource_);
}

void
DonationBox::find_default_dest() {
  PGame game = interface_->get_game();
  if (!game || !interface_->get_player()) return;
  unsigned int me = interface_->get_player()->get_index();
  dest_inventory_index_ = -1;
  /* Prefer allied castle/stock inventories. */
  for (unsigned int pi = 0; pi < GAME_MAX_PLAYER_COUNT; pi++) {
    if (pi == me) continue;
    Player *p = game->get_player(pi);
    if (!p) continue;
    if (!game->are_allies(me, pi)) continue;
    Game::ListInventories invs = game->get_player_inventories(p);
    for (Game::ListInventories::iterator it = invs.begin(); it != invs.end(); ++it) {
      Inventory *inv = *it;
      if (!inv) continue;
      Building *b = game->get_building(inv->get_building_index());
      if (b == nullptr) continue;
      if (b->get_type() != Building::TypeCastle && b->get_type() != Building::TypeStock) continue;
      if (!b->is_done() || b->is_burning()) continue;
      dest_inventory_index_ = static_cast<int>(inv->get_index());
      return;
    }
  }
}

void
DonationBox::cycle_dest(int dir) {
  PGame game = interface_->get_game();
  if (!game || !interface_->get_player()) return;
  unsigned int me = interface_->get_player()->get_index();
  std::vector<int> candidates;
  for (unsigned int pi = 0; pi < GAME_MAX_PLAYER_COUNT; pi++) {
    if (pi == me) continue;
    Player *p = game->get_player(pi);
    if (!p) continue;
    if (!game->are_allies(me, pi)) continue;
    Game::ListInventories invs = game->get_player_inventories(p);
    for (Game::ListInventories::iterator it = invs.begin(); it != invs.end(); ++it) {
      Inventory *inv = *it;
      if (!inv) continue;
      Building *b = game->get_building(inv->get_building_index());
      if (b == nullptr) continue;
      if (b->get_type() != Building::TypeCastle && b->get_type() != Building::TypeStock) continue;
      if (!b->is_done() || b->is_burning()) continue;
      candidates.push_back(static_cast<int>(inv->get_index()));
    }
  }
  if (candidates.empty()) {
    dest_inventory_index_ = -1;
    return;
  }
  int pos = -1;
  for (size_t i = 0; i < candidates.size(); i++) {
    if (candidates[i] == dest_inventory_index_) { pos = static_cast<int>(i); break; }
  }
  if (pos < 0) pos = 0;
  else {
    pos += dir;
    while (pos < 0) pos += static_cast<int>(candidates.size());
    pos %= static_cast<int>(candidates.size());
  }
  dest_inventory_index_ = candidates[pos];
}

void
DonationBox::cycle_resource(int dir) {
  int r = static_cast<int>(resource_);
  r += dir;
  while (r < 0) r += 26;
  r %= 26;
  resource_ = static_cast<Resource::Type>(r);
}

void
DonationBox::internal_draw() {
  draw_background();
  int s = get_data_scale();
  frame->draw_string(8 * s, 6 * s, "DONATE RESOURCE", Color::green);

  PGame game = interface_->get_game();
  if (!game) {
    frame->draw_string(8 * s, 24 * s, "No game", Color::white);
    return;
  }

  Inventory *src = game->get_inventory(static_cast<unsigned int>(source_inventory_index_));
  Inventory *dst = (dest_inventory_index_ >= 0)
      ? game->get_inventory(static_cast<unsigned int>(dest_inventory_index_)) : nullptr;

  std::ostringstream src_line;
  src_line << "From inv " << source_inventory_index_;
  if (src) {
    Building *b = game->get_building(src->get_building_index());
    if (b) src_line << " P" << (b->get_owner() + 1);
  }
  frame->draw_string(8 * s, 22 * s, src_line.str(), Color::white);

  std::ostringstream dst_line;
  if (dst) {
    Building *b = game->get_building(dst->get_building_index());
    dst_line << "To inv " << dest_inventory_index_;
    if (b) dst_line << " P" << (b->get_owner() + 1)
                   << " team " << game->get_player_team(b->get_owner());
  } else {
    dst_line << "No allied warehouse";
  }
  frame->draw_string(8 * s, 36 * s, dst_line.str(), Color::white);

  std::ostringstream res_line;
  res_line << resource_name(resource_) << " avail=" << available_amount()
           << " amt=" << amount_;
  frame->draw_string(8 * s, 50 * s, res_line.str(), Color::white);

  draw_button(8, 66, 28, 14, "<R");
  draw_button(40, 66, 28, 14, "R>");
  draw_button(76, 66, 28, 14, "<D");
  draw_button(108, 66, 28, 14, "D>");

  draw_button(8, 86, 24, 14, "-10");
  draw_button(36, 86, 20, 14, "-1");
  draw_button(60, 86, 20, 14, "+1");
  draw_button(84, 86, 24, 14, "+10");

  draw_button(120, 86, 44, 14, "Donate");
  draw_button(168, 86, 40, 14, "Close");

  std::string show_status = status_;
  if (interface_->is_remote_match() && show_status.empty()) {
    show_status = interface_->get_multiplayer_status();
  }
  if (!show_status.empty()) {
    frame->draw_string(8 * s, 110 * s, show_status, Color::white);
  }
  frame->draw_string(8 * s, 124 * s, "R=resource D=dest", Color(0xcc,0xcc,0xcc));
}

bool
DonationBox::handle_click_left(int cx, int cy) {
  if (in_rect(cx, cy, 8, 66, 28, 14)) { cycle_resource(-1); set_redraw(); return true; }
  if (in_rect(cx, cy, 40, 66, 28, 14)) { cycle_resource(1); set_redraw(); return true; }
  if (in_rect(cx, cy, 76, 66, 28, 14)) { cycle_dest(-1); set_redraw(); return true; }
  if (in_rect(cx, cy, 108, 66, 28, 14)) { cycle_dest(1); set_redraw(); return true; }

  if (in_rect(cx, cy, 8, 86, 24, 14)) { amount_ = std::max(1, amount_ - 10); set_redraw(); return true; }
  if (in_rect(cx, cy, 36, 86, 20, 14)) { amount_ = std::max(1, amount_ - 1); set_redraw(); return true; }
  if (in_rect(cx, cy, 60, 86, 20, 14)) { amount_ = std::min(50000, amount_ + 1); set_redraw(); return true; }
  if (in_rect(cx, cy, 84, 86, 24, 14)) { amount_ = std::min(50000, amount_ + 10); set_redraw(); return true; }

  if (in_rect(cx, cy, 120, 86, 44, 14)) {
    std::string err;
    if (dest_inventory_index_ < 0) {
      status_ = "No allied destination";
    } else if (!interface_->request_donation(source_inventory_index_,
                                             dest_inventory_index_,
                                             resource_, amount_, &err)) {
      status_ = err.empty() ? "Donation failed" : err;
    } else {
      status_ = interface_->is_remote_match() ? "Donation requested" : "Donation complete";
    }
    set_redraw();
    return true;
  }
  if (in_rect(cx, cy, 168, 86, 40, 14)) {
    set_displayed(false);
    set_enabled(false);
    status_.clear();
    set_redraw();
    return true;
  }

  return true;
}
