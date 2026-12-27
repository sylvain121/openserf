/*
 * gui.cc - Base functions for the GUI hierarchy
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

#include "src/gui.h"

#include <algorithm>

#include "src/misc.h"
#include "src/audio.h"
#include "src/scale.h"

/* Get the resulting value from a click on a slider bar. */
int
gui_get_slider_click_value(int x) {
  return 1310 * clamp(0, x - 7, 50);
}

void
GuiObject::layout() {
}

GuiObject *GuiObject::focused_object = nullptr;

GuiObject::GuiObject() {
  x = 0;
  y = 0;
  width = 0;
  height = 0;
  displayed = false;
  enabled = true;
  redraw = true;
  parent = nullptr;
  frame = nullptr;
  focused = false;
  gui_scale_ = 1;
  internal_width_ = 0;
  internal_height_ = 0;
  content_scale_ = 1;
  frame_scale_ = 0;
  use_internal_frame_ = false;
}

GuiObject::~GuiObject() {
  if (focused_object == this) {
    focused_object = nullptr;
  }
  delete_frame();
}

void
GuiObject::delete_frame() {
  if (frame != nullptr) {
    delete frame;
    frame = nullptr;
  }
  frame_scale_ = 0;
}

void
GuiObject::draw(Frame *_frame) {
  draw(_frame, 1);
}

void
GuiObject::draw(Frame *_frame, int scale) {
  if (!displayed) {
    return;
  }

  if (use_internal_frame_) {
    // Scaled GUI widget: frame is at logical*data_scale size, then
    // mapped to the widget's display rect via draw_frame_scaled.
    if (frame == nullptr) {
      frame = Graphics::get_instance().create_frame(internal_width_,
                                                    internal_height_);
    }

    if (redraw) {
      content_scale_ = get_data_scale();
      internal_draw();

      for (GuiObject *float_window : floats) {
        int child_scale = get_data_scale();
        if (child_scale == 1) {
          float_window->draw(frame);
        } else {
          float_window->draw(frame, child_scale);
        }
      }

      redraw = false;
    }
    _frame->draw_frame_scaled(x, y, width, height,
                              0, 0, internal_width_, internal_height_,
                              frame);
  } else {
    // Plain widget, usually a float inside a scaled parent's internal
    // frame.  Draw at scale x logical size and place at scale x position.
    if (frame == nullptr || frame_scale_ != scale) {
      delete_frame();
      frame = Graphics::get_instance().create_frame(width * scale,
                                                    height * scale);
      frame_scale_ = scale;
    }

    if (redraw) {
      content_scale_ = scale;
      internal_draw();

      for (GuiObject *float_window : floats) {
        if (scale == 1) {
          float_window->draw(frame);
        } else {
          float_window->draw(frame, scale);
        }
      }

      redraw = false;
    }
    _frame->draw_frame(x * scale, y * scale, 0, 0, frame,
                       width * scale, height * scale);
  }
}

bool
GuiObject::handle_event(const Event *event) {
  if (!enabled || !displayed) {
    return false;
  }

  int event_x = event->x;
  int event_y = event->y;
  if (event->type == Event::TypeClick ||
      event->type == Event::TypeDoubleClick ||
      event->type == Event::TypeDrag) {
    event_x = event->x - x;
    event_y = event->y - y;
    if (event_x < 0 || event_y < 0 || event_x > width || event_y > height) {
      return false;
    }
    // Convert screen coordinates to internal (unscaled) coordinates
    if (gui_scale_ > 1) {
      event_x = event_x / gui_scale_;
      event_y = event_y / gui_scale_;
    }
  }

  Event internal_event;
  internal_event.type = event->type;
  internal_event.x = event_x;
  internal_event.y = event_y;
  internal_event.dx = event->dx;
  internal_event.dy = event->dy;
  internal_event.button = event->button;

  /* Find the corresponding float element if any */
  FloatList::reverse_iterator fl = floats.rbegin();
  for ( ; fl != floats.rend() ; ++fl) {
    bool result = (*fl)->handle_event(&internal_event);
    if (result != 0) {
      return result;
    }
  }

  bool result = false;
  switch (event->type) {
    case Event::TypeClick:
      if (event->button == Event::ButtonLeft) {
        result = handle_click_left(event_x, event_y);
      }
      break;
    case Event::TypeDrag:
      result = handle_drag(event->dx, event->dy);
      break;
    case Event::TypeDoubleClick:
      result = handle_dbl_click(event->x, event->y, event->button);
      break;
    case Event::TypeKeyPressed:
      result = handle_key_pressed(event->dx, event->dy);
      break;
    default:
      break;
  }

  if (result && (focused_object != this)) {
    if (focused_object != nullptr) {
      focused_object->focused = false;
      focused_object->handle_focus_loose();
      focused_object->set_redraw();
      focused_object = nullptr;
    }
  }

  return result;
}

void
GuiObject::set_focused() {
  if (focused_object != this) {
    if (focused_object != nullptr) {
      focused_object->focused = false;
      focused_object->handle_focus_loose();
      focused_object->set_redraw();
    }
    focused = true;
    focused_object = this;
    set_redraw();
  }
}

void
GuiObject::move_to(int px, int py) {
  x = px;
  y = py;
  set_redraw();
}

void
GuiObject::get_position(int *px, int *py) {
  if (px != nullptr) {
    *px = x;
  }
  if (py != nullptr) {
    *py = y;
  }
}

void
GuiObject::set_size(int new_width, int new_height) {
  delete_frame();
  width = new_width;
  height = new_height;
  if (gui_scale_ > 1) {
    internal_width_ = (new_width / gui_scale_) * get_data_scale();
    internal_height_ = (new_height / gui_scale_) * get_data_scale();
  } else {
    internal_width_ = new_width * get_data_scale();
    internal_height_ = new_height * get_data_scale();
  }
  layout();
  set_redraw();
}

void
GuiObject::get_size(int *pwidth, int *pheight) {
  if (pwidth != nullptr) {
    *pwidth = width;
  }
  if (pheight != nullptr) {
    *pheight = height;
  }
}

void
GuiObject::set_displayed(bool displayed) {
  this->displayed = displayed;
  set_redraw();
}

void
GuiObject::set_enabled(bool enabled) {
  this->enabled = enabled;
}

void
GuiObject::set_redraw() {
  redraw = true;
  if (parent != nullptr) {
    parent->set_redraw();
  }
}

bool
GuiObject::point_inside(int point_x, int point_y) {
  return (point_x >= x && point_y >= y &&
          point_x < x + width && point_y < y + height);
}

void
GuiObject::add_float(GuiObject *obj, int fx, int fy) {
  obj->set_parent(this);
  floats.push_back(obj);
  obj->move_to(fx, fy);
  set_redraw();
}

void
GuiObject::del_float(GuiObject *obj) {
  obj->set_parent(nullptr);
  floats.remove(obj);
  set_redraw();
}

void
GuiObject::play_sound(int sound) {
  Audio &audio = Audio::get_instance();
  Audio::PPlayer player = audio.get_sound_player();
  if (player) {
    Audio::PTrack t = player->play_track(sound);
  }
}

void
GuiObject::set_gui_scale(int scale) {
  if (scale < 1) scale = 1;
  gui_scale_ = scale;
  use_internal_frame_ = true;
  if (width > 0 && height > 0) {
    internal_width_ = (width / gui_scale_) * get_data_scale();
    internal_height_ = (height / gui_scale_) * get_data_scale();
    delete_frame();
    set_redraw();
  }
}
