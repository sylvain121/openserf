/*
 * video-dummy.cc - Dummy video implementation for headless/Android builds
 *
 * Copyright (C) 2024  FreeSerf Contributors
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

#include "src/video.h"

#include <cstring>
#include <cstdlib>

class VideoDummy : public Video {
 protected:
  unsigned int screen_width;
  unsigned int screen_height;
  bool is_fullscreen_;
  float zoom;

 public:
  VideoDummy()
    : screen_width(800), screen_height(600),
      is_fullscreen_(false), zoom(1.f) {}
  virtual ~VideoDummy() {}

  virtual void set_resolution(unsigned int width, unsigned int height,
                              bool fullscreen) {
    screen_width = width;
    screen_height = height;
    is_fullscreen_ = fullscreen;
  }
  virtual void get_resolution(unsigned int *width, unsigned int *height) {
    *width = screen_width;
    *height = screen_height;
  }
  virtual void set_fullscreen(bool enable) { is_fullscreen_ = enable; }
  virtual bool is_fullscreen() { return is_fullscreen_; }

  virtual Frame *get_screen_frame() { return nullptr; }
  virtual Frame *create_frame(unsigned int width, unsigned int height) {
    return nullptr;
  }
  virtual void destroy_frame(Frame *frame) {}

  virtual Image *create_image(void *data, unsigned int width,
                              unsigned int height) { return nullptr; }
  virtual void destroy_image(Image *image) {}

  virtual void warp_mouse(int x, int y) {}

  virtual void draw_image(const Image *image, int dx, int dy, int dw, int dh,
                          int sx, int sy, int sw, int sh, Frame *dest) {}
  virtual void draw_frame(int dx, int dy, Frame *dest, int sx, int sy,
                          Frame *src, int w, int h) {}
  virtual void draw_frame_scaled(int dx, int dy, int dw, int dh,
                                 Frame *dest, int sx, int sy, int sw, int sh,
                                 Frame *src) {}
  virtual void draw_rect(int x, int y, unsigned int width, unsigned int height,
                         const Video::Color color, Frame *dest) {}
  virtual void fill_rect(int x, int y, unsigned int width, unsigned int height,
                         const Video::Color color, Frame *dest) {}
  virtual void draw_line(int x, int y, int x1, int y1,
                         const Video::Color color, Frame *dest) {}

  virtual void swap_buffers() {}

  virtual void set_cursor(void *data, unsigned int width,
                          unsigned int height,
                          unsigned int display_width = 0,
                          unsigned int display_height = 0) {
    (void)data;
    (void)width;
    (void)height;
    (void)display_width;
    (void)display_height;
  }

  virtual float get_zoom_factor() { return zoom; }
  virtual bool set_zoom_factor(float factor) { zoom = factor; return true; }
  virtual void get_screen_factor(float *fx, float *fy) {
    *fx = 1.f;
    *fy = 1.f;
  }
};

Video &
Video::get_instance() {
  static VideoDummy instance;
  return instance;
}
