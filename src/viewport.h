/*
 * viewport.h - Viewport GUI component
 *
 * Copyright (C) 2013-2019  Jon Lund Steffensen <jonlst@gmail.com>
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

#ifndef SRC_VIEWPORT_H_
#define SRC_VIEWPORT_H_

#include <map>
#include <memory>

#include "src/gui.h"
#include "src/map.h"
#include "src/building.h"
#include "src/data.h"

class Interface;
class DataSource;
class Serf;

class Viewport : public GuiObject, public Map::Handler {
 public:
  typedef enum Layer {
    LayerLandscape = 1<<0,
    LayerPaths = 1<<1,
    LayerObjects = 1<<2,
    LayerSerfs = 1<<3,
    LayerCursor = 1<<4,
    LayerGrid = 1<<5,
    LayerBuilds = 1<<6,
    LayerAll = (LayerLandscape |
                LayerPaths |
                LayerObjects |
                LayerSerfs |
                LayerCursor),
  } Layer;

 protected:
  /* Cache prerendered tiles of the landscape. */
  typedef std::map<unsigned int, std::unique_ptr<Frame>> TilesMap;
  TilesMap landscape_tiles;

  int offset_x, offset_y;
  unsigned int layers;
  Interface *interface;
  unsigned int last_tick;
  Data::PSource data_source;
  int data_scale_;  /* Cached data_source->get_scale(), set once in the
                        constructor to avoid repeated shared_ptr/virtual
                        call overhead in hot per-tile/per-serf draw loops. */

  // Tri-state per-set availability (-1 unknown, 0 missing, 1 present).
  // Latched on first probe: assumes a single data source for the viewport's
  // lifetime (the game never swaps packs at runtime).
  signed char serf_dir_available_[Data::SerfDirectionSetCount];

  PMap map;

  float zoom_factor_;
  Frame *zoom_frame_;
  int zoom_frame_w_;
  int zoom_frame_h_;
  bool zooming_;           /* true while a pinch/wheel gesture is active */
  float zoom_at_render_;   /* zoom_factor_ when zoom_frame_ was last rendered */
  bool serf_preview_;      /* debug: draw directional serf set preview */

 public:
  Viewport(Interface *interface, PMap map);
  virtual ~Viewport();

  void switch_layer(Layer layer) { layers ^= layer; }

  float get_zoom_factor() const { return zoom_factor_; }
  bool set_zoom_factor(float factor);
  void zoom_end();

  void move_to_map_pos(MapPos pos);
  void move_by_pixels(int x, int y);
  MapPos get_current_map_pos();

  void screen_pix_from_map_pix(int mx, int my, int *sx, int *sy);
  void map_pix_from_map_coord(MapPos pos, int h, int *mx, int *my);
  void screen_pix_from_map_coord(MapPos pos, int *sx, int *sy);
  MapPos map_pos_from_screen_pix(int x, int y);

  void redraw_map_pos(MapPos pos);

  void update();

 protected:
  void draw_triangle_up(int x, int y, int m, int left, int right, MapPos pos,
                        Frame *frame);
  void draw_triangle_down(int x, int y, int m, int left, int right,
                          MapPos pos, Frame *frame);
  void draw_up_tile_col(MapPos pos, int x_base, int y_base, int max_y,
                        Frame *frame);
  void draw_down_tile_col(MapPos pos, int x_base, int y_base, int max_y,
                          Frame *frame);
  void draw_landscape();
  void draw_path_segment(int x, int y, MapPos pos, Direction dir);
  void draw_border_segment(int x, int y, MapPos pos, Direction dir);
  void draw_paths_and_borders();
  void draw_game_sprite(int x, int y, int index);
  bool has_serf_direction_set(int set, const Color &color);
  void draw_serf(int x, int y, const Color &color, int head, int body,
                 int dir_set, int dir_view, int dir_phase);
  void draw_shadow_and_building_sprite(int x, int y, int index,
                                       const Color &color = Color::transparent);
  void draw_shadow_and_building_unfinished(int x, int y, int index,
                                           int progress);
  void draw_building_unfinished(Building *building, Building::Type bld_type,
                                int x, int y);
  void draw_ocupation_flag(Building *building, int x, int y, float mul);
  void draw_unharmed_building(Building *building, int x, int y);
  void draw_burning_building(Building *building, int x, int y);
  void draw_building(MapPos pos, int x, int y);
  void draw_water_waves(MapPos pos, int x, int y);
  void draw_water_waves_row(MapPos pos, int y_base, int cols, int x_base);
  void draw_flag_and_res(MapPos pos, int x, int y);
  void draw_map_objects_row(MapPos pos, int y_base, int cols, int x_base);
  void draw_row_serf(int x, int y, bool shadow, const Color &color, int body,
                     int dir_set, int cargo, int dir_phase);
  int serf_get_body(Serf *serf);
  int serf_get_direction_set(Serf *serf, int animation_sprite);
  Data::Animation get_interpolated_serf_animation(int animation, int counter);
  void get_interpolated_serf_position(Serf *serf, MapPos pos,
                                       int x_new, int y_new,
                                       int *lx, int *ly);
  void draw_active_serf(Serf *serf, MapPos pos, int x_base, int y_base);
  void draw_serf_row(MapPos pos, int y_base, int cols, int x_base);
  void draw_serf_row_behind(MapPos pos, int y_base, int cols, int x_base);
  void draw_game_objects(int layers);
  void draw_map_cursor_sprite(MapPos pos, int sprite);
  void draw_map_cursor_possible_build();
  void draw_map_cursor();
  void draw_serf_preview();
  void draw_base_grid_overlay(const Color &color);
  void draw_height_grid_overlay(const Color &color);
  MapPos get_offset(int *x_off, int *y_off,
                    int *col = nullptr, int *row = nullptr);

  virtual void internal_draw();
  virtual void layout();
  virtual bool handle_click_left(int x, int y);
  virtual bool handle_dbl_click(int x, int y, Event::Button button);
  virtual bool handle_drag(int x, int y);

  /* Helpers for zoomed rendering dimensions */
  int render_width() const;
  int render_height() const;

  Frame *get_tile_frame(unsigned int tid, int tc, int tr);

 public:
  virtual void draw(Frame *frame);

  virtual void on_height_changed(MapPos pos);
  virtual void on_object_changed(MapPos pos);
};

#endif  // SRC_VIEWPORT_H_
