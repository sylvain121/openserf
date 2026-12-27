/*
 * gui.h - Base functions for the GUI hierarchy
 *
 * Copyright (C) 2012  Jon Lund Steffensen <jonlst@gmail.com>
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

#ifndef SRC_GUI_H_
#define SRC_GUI_H_

#include <list>

#include "src/gfx.h"
#include "src/event_loop.h"

class GuiObject : public EventLoop::Handler {
 private:
  typedef std::list<GuiObject*> FloatList;
  FloatList floats;

 protected:
  int x, y;
  int width, height;
  bool displayed;
  bool enabled;
  bool redraw;
  GuiObject *parent;
  Frame *frame;
  static GuiObject *focused_object;
  bool focused;
  int gui_scale_;        // GUI upscale factor (default 1 = no scaling)
  int internal_width_;   // internal (unscaled) frame dimensions
  int internal_height_;
  int content_scale_;    // data scale applied when drawing as a float
  int frame_scale_;      // scale of the current frame, for cache reuse
  bool use_internal_frame_; // widget uses logical*data_scale internal frame

  virtual void internal_draw() = 0;
  virtual void layout();

  virtual bool handle_click_left(int x, int y) { return false; }
  virtual bool handle_dbl_click(int x, int y, Event::Button button) {
    return false; }
  virtual bool handle_drag(int dx, int dy) { return true; }
  virtual bool handle_key_pressed(char key, int modifier) { return false; }
  virtual bool handle_focus_loose() { return false; }

  void delete_frame();

 public:
  GuiObject();
  virtual ~GuiObject();

  virtual void draw(Frame *frame);
  void draw(Frame *frame, int scale);
  int get_content_scale() const { return content_scale_; }
  void move_to(int x, int y);
  void get_position(int *x, int *y);
  void set_size(int width, int height);
  void get_size(int *width, int *height);
  void set_displayed(bool displayed);
  void set_enabled(bool enabled);
  void set_redraw();
  bool is_displayed() { return displayed; }
  GuiObject *get_parent() { return parent; }
  void set_parent(GuiObject *parent) { this->parent = parent; }
  bool point_inside(int point_x, int point_y);

  void add_float(GuiObject *obj, int x, int y);
  void del_float(GuiObject *obj);

  void set_focused();

  virtual bool handle_event(const Event *event);

  void play_sound(int sound);

  void set_gui_scale(int scale);
  int get_gui_scale() const { return gui_scale_; }
};

int gui_get_slider_click_value(int x);

#endif  // SRC_GUI_H_
