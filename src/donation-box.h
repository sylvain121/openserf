/*
 * donation-box.h - Resource donation UI
 */

#ifndef SRC_DONATION_BOX_H_
#define SRC_DONATION_BOX_H_

#include <string>

#include "src/gui.h"
#include "src/resource.h"

class Interface;

class DonationBox : public GuiObject {
 public:
  explicit DonationBox(Interface *interface);
  virtual ~DonationBox();

  void open(int source_inventory_index, Resource::Type resource);

 protected:
  Interface *interface_;
  int source_inventory_index_;
  int dest_inventory_index_;
  Resource::Type resource_;
  int amount_;
  std::string status_;

  void draw_background();
  void draw_button(int x, int y, int w, int h, const std::string &label);
  bool in_rect(int cx, int cy, int x, int y, int w, int h) const;
  void find_default_dest();
  void cycle_dest(int dir);
  void cycle_resource(int dir);
  int available_amount() const;
  const char *resource_name(Resource::Type t) const;

  virtual void internal_draw();
  virtual bool handle_click_left(int x, int y);
};

#endif  // SRC_DONATION_BOX_H_
