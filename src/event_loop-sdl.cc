/*
 * event_loop-sdl.cc - User and system events handling
 *
 * Copyright (C) 2012-2018  Jon Lund Steffensen <jonlst@gmail.com>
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

#include "src/event_loop-sdl.h"

#include <cmath>

#include <SDL.h>

#include "src/log.h"
#include "src/gfx.h"
#include "src/freeserf.h"
#include "src/video-sdl.h"

/* Minimum finger movement (in logical pixels) before a touch is
   considered a drag rather than a tap.  Prevents jittery touchscreens
   from eating clicks. */
#define TOUCH_DRAG_THRESHOLD  4

EventLoop &
EventLoop::get_instance() {
  static EventLoopSDL event_loop;
  return event_loop;
}

/* How fast consequtive mouse events need to be generated
 in order to be interpreted as click and double click. */
#define MOUSE_TIME_SENSITIVITY  600
/* How much the mouse can move between events to be still
 considered as a double click. */
#define MOUSE_MOVE_SENSITIVITY  8

EventLoopSDL::EventLoopSDL()
  : screen_factor_x(1.f)
  , screen_factor_y(1.f) {
  SDL_InitSubSystem(SDL_INIT_EVENTS | SDL_INIT_TIMER);

  eventUserTypeStep = SDL_RegisterEvents(2);
  if (eventUserTypeStep == (Uint32)-1) {
    throw ExceptionFreeserf("Failed to register SDL event");
  }
  eventUserTypeStep++;
}

Uint32
EventLoopSDL::timer_callback(Uint32 interval, void *param) {
  EventLoopSDL *eventLoop = static_cast<EventLoopSDL*>(param);
  SDL_Event event;
  event.type = eventLoop->eventUserTypeStep;
  event.user.type = eventLoop->eventUserTypeStep;
  event.user.code = 0;
  event.user.data1 = 0;
  event.user.data2 = 0;
  SDL_PushEvent(&event);

  return interval;
}

void
EventLoopSDL::quit() {
  SDL_Event event;
  event.type = SDL_USEREVENT;
  event.user.type = SDL_USEREVENT;
  event.user.code = EventUserTypeQuit;
  event.user.data1 = 0;
  event.user.data2 = 0;
  SDL_PushEvent(&event);
}

void
EventLoopSDL::deferred_call(DeferredCall call, void *data) {
  deferred_calls.push_back(call);

  SDL_Event event;
  event.type = SDL_USEREVENT;
  event.user.type = SDL_USEREVENT;
  event.user.code = EventUserTypeCall;
  SDL_PushEvent(&event);
}

static Uint32
zoom_debounce_callback(Uint32 /*interval*/, void * /*param*/) {
  SDL_Event ev;
  ev.type = SDL_USEREVENT;
  ev.user.type = SDL_USEREVENT;
  ev.user.code = EventLoopSDL::EventUserTypeZoomEnd;
  ev.user.data1 = nullptr;
  ev.user.data2 = nullptr;
  SDL_PushEvent(&ev);
  return 0;  /* one-shot: returning 0 cancels the timer */
}

// event_loop() has been turned into a SDL based loop.
// The code for one iteration of the original game_loop is in game_loop_iter.
void
EventLoopSDL::run() {
  SDL_TimerID timer_id = SDL_AddTimer(TICK_LENGTH, timer_callback, this);
  if (timer_id == 0) {
    return;
  }

  int drag_button = 0;
  int drag_x = 0;
  int drag_y = 0;

  unsigned int last_click[6] = {0};
  int last_click_x = 0;
  int last_click_y = 0;

  /* Debounce timer for mouse-wheel zoom: after the last wheel event,
     wait 150ms then push a ZoomEnd event to trigger the real re-render. */
  SDL_TimerID zoom_debounce_timer = 0;

#if defined(ANDROID) || defined(__ANDROID__) || defined(__EMSCRIPTEN__)
  /* Handle SDL_FINGER* events directly on Android and the web instead of
     relying on SDL2's touch-to-mouse emulation, which produces inconsistent
     coordinates and does not provide multi-touch pinch/pan gestures.
     Disable synthetic mouse events generated from touch. */
  SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");

  /* Touch drag state — separate from mouse drag */
  bool touch_active = false;
  float touch_start_x = 0.f;
  float touch_start_y = 0.f;
  bool touch_dragging = false;
  float touch_last_x = 0.f;
  float touch_last_y = 0.f;
  bool multi_touch_active = false;
  int fingers_down = 0;

  /* Custom pinch tracking — we compute finger distance ourselves
     because SDL_MULTIGESTURE.dDist doesn't work when both fingers
     move simultaneously. */
  SDL_FingerID finger_ids[2] = {-1, -1};
  float finger_x[2] = {0.f, 0.f};
  float finger_y[2] = {0.f, 0.f};
  float pinch_start_dist = 0.f;   /* distance between fingers at pinch start */
#endif

  SDL_Event event;

  Graphics &gfx = Graphics::get_instance();
  Frame *screen = nullptr;
  gfx.get_screen_factor(&screen_factor_x, &screen_factor_y);

  /* Cache logical resolution for finger coordinate conversion */
  unsigned int logical_w = 0;
  unsigned int logical_h = 0;
  gfx.get_resolution(&logical_w, &logical_h);

  Log::Info["event"] << "Event loop started. screen_factor=("
                     << screen_factor_x << ", " << screen_factor_y
                     << ") logical=(" << logical_w << "x" << logical_h
                     << ")";

  while (SDL_WaitEvent(&event)) {
    unsigned int current_ticks = SDL_GetTicks();

    switch (event.type) {
#if defined(ANDROID) || defined(__ANDROID__) || defined(__EMSCRIPTEN__)
      case SDL_FINGERDOWN: {
        fingers_down++;
        /* Track up to 2 finger positions by their SDL fingerId */
        if (fingers_down <= 2) {
          int slot = fingers_down - 1;
          finger_ids[slot] = event.tfinger.fingerId;
          finger_x[slot] = event.tfinger.x;
          finger_y[slot] = event.tfinger.y;
        }
        /* Only initialize single-finger drag for the FIRST finger */
        if (fingers_down == 1) {
          touch_active = true;
          touch_dragging = false;
          touch_start_x = event.tfinger.x;
          touch_start_y = event.tfinger.y;
          touch_last_x = event.tfinger.x;
          touch_last_y = event.tfinger.y;
        }
        /* When the 2nd finger lands, start pinch mode */
        if (fingers_down == 2) {
          multi_touch_active = true;
          float dx = finger_x[1] - finger_x[0];
          float dy = finger_y[1] - finger_y[0];
          pinch_start_dist = std::sqrt(dx * dx + dy * dy);
          if (pinch_start_dist < 0.001f) pinch_start_dist = 0.001f;
        }
        break;
      }
      case SDL_FINGERUP: {
        if (fingers_down > 0) fingers_down--;

        /* Clear the finger slot for this fingerId */
        for (int i = 0; i < 2; i++) {
          if (finger_ids[i] == event.tfinger.fingerId) {
            finger_ids[i] = -1;
          }
        }

        if (multi_touch_active) {
          if (fingers_down == 0) {
            multi_touch_active = false;
            touch_active = false;
            notify_zoom_end();
          }
          break;
        }
        if (!touch_active) break;
        touch_active = false;

        int x = static_cast<int>(event.tfinger.x *
                                 static_cast<float>(logical_w));
        int y = static_cast<int>(event.tfinger.y *
                                 static_cast<float>(logical_h));

        if (!touch_dragging) {
          notify_click(x, y, Event::ButtonLeft);

          int sx = static_cast<int>(touch_start_x *
                                    static_cast<float>(logical_w));
          int sy = static_cast<int>(touch_start_y *
                                    static_cast<float>(logical_h));
          if (current_ticks - last_click[1] < MOUSE_TIME_SENSITIVITY &&
              sx >= (last_click_x - MOUSE_MOVE_SENSITIVITY) &&
              sx <= (last_click_x + MOUSE_MOVE_SENSITIVITY) &&
              sy >= (last_click_y - MOUSE_MOVE_SENSITIVITY) &&
              sy <= (last_click_y + MOUSE_MOVE_SENSITIVITY)) {
            notify_dbl_click(x, y, Event::ButtonLeft);
          }

          last_click[1] = current_ticks;
          last_click_x = sx;
          last_click_y = sy;
        }
        break;
      }
      case SDL_FINGERMOTION: {
        /* Update stored finger position for this fingerId */
        for (int i = 0; i < 2; i++) {
          if (finger_ids[i] == event.tfinger.fingerId) {
            finger_x[i] = event.tfinger.x;
            finger_y[i] = event.tfinger.y;
          }
        }

        /* If 2 fingers are down, compute pinch zoom from distance ratio */
        if (fingers_down >= 2 && multi_touch_active) {
          float dx = finger_x[1] - finger_x[0];
          float dy = finger_y[1] - finger_y[0];
          float cur_dist = std::sqrt(dx * dx + dy * dy);
          if (pinch_start_dist > 0.001f) {
            float ratio = cur_dist / pinch_start_dist;
            notify_zoom(ratio, true);  /* pinch: absolute ratio */
          }
          break;
        }

        /* Single-finger drag */
        if (!touch_active) break;
        if (multi_touch_active) break;

        float dx_norm = event.tfinger.x - touch_last_x;
        float dy_norm = event.tfinger.y - touch_last_y;
        int ldx = static_cast<int>(dx_norm * static_cast<float>(logical_w));
        int ldy = static_cast<int>(dy_norm * static_cast<float>(logical_h));

        if (!touch_dragging) {
          float total_dx = event.tfinger.x - touch_start_x;
          float total_dy = event.tfinger.y - touch_start_y;
          int tdx = static_cast<int>(total_dx *
                                     static_cast<float>(logical_w));
          int tdy = static_cast<int>(total_dy *
                                     static_cast<float>(logical_h));
          if (abs(tdx) < TOUCH_DRAG_THRESHOLD &&
              abs(tdy) < TOUCH_DRAG_THRESHOLD) {
            break;
          }
          touch_dragging = true;
        }

        if (ldx == 0 && ldy == 0) break;

        int x = static_cast<int>(touch_last_x *
                                 static_cast<float>(logical_w));
        int y = static_cast<int>(touch_last_y *
                                 static_cast<float>(logical_h));
        notify_drag(x, y, -ldx, -ldy, Event::ButtonLeft);

        touch_last_x = event.tfinger.x;
        touch_last_y = event.tfinger.y;
        break;
      }
#endif  /* ANDROID || EMSCRIPTEN */
      case SDL_MOUSEBUTTONUP:
        if (drag_button == event.button.button) {
          drag_button = 0;
        }

        if (event.button.button <= 3) {
          int x = static_cast<int>(static_cast<float>(event.button.x) *
                                   screen_factor_x);
          int y = static_cast<int>(static_cast<float>(event.button.y) *
                                   screen_factor_y);
          notify_click(x, y, (Event::Button)event.button.button);

          if (current_ticks - last_click[event.button.button] <
                MOUSE_TIME_SENSITIVITY &&
              event.button.x >= (last_click_x - MOUSE_MOVE_SENSITIVITY) &&
              event.button.x <= (last_click_x + MOUSE_MOVE_SENSITIVITY) &&
              event.button.y >= (last_click_y - MOUSE_MOVE_SENSITIVITY) &&
              event.button.y <= (last_click_y + MOUSE_MOVE_SENSITIVITY)) {
            notify_dbl_click(x, y, (Event::Button)event.button.button);
          }

          last_click[event.button.button] = current_ticks;
          last_click_x = event.button.x;
          last_click_y = event.button.y;
        }
        break;
      case SDL_MOUSEBUTTONDOWN:
        break;
      case SDL_MOUSEMOTION:
        for (int button = 1; button <= 3; button++) {
          if (event.motion.state & SDL_BUTTON(button)) {
            if (drag_button == 0) {
              drag_button = button;
              drag_x = event.motion.x;
              drag_y = event.motion.y;
              break;
            }

            int dx = event.motion.x - drag_x;
            int dy = event.motion.y - drag_y;
            if ((dx == 0) && (dy == 0)) {
                break;
            }

            int x = static_cast<int>(static_cast<float>(drag_x) *
                                     screen_factor_x);
            int y = static_cast<int>(static_cast<float>(drag_y) *
                                     screen_factor_y);

            notify_drag(x, y, dx, dy, (Event::Button)drag_button);

            SDL_WarpMouseInWindow(nullptr, drag_x, drag_y);

            break;
          }
        }
        break;
      case SDL_MOUSEWHEEL: {
        /* Each wheel tick zooms by ~20% multiplicatively */
        float wheel_ratio = (event.wheel.y > 0) ? 1.2f : (1.f / 1.2f);
        notify_zoom(wheel_ratio);
        /* Restart the debounce timer — the real re-render fires
           150ms after the last wheel tick. */
        if (zoom_debounce_timer != 0) {
          SDL_RemoveTimer(zoom_debounce_timer);
        }
        zoom_debounce_timer = SDL_AddTimer(150, zoom_debounce_callback,
                                                nullptr);
        break;
      }
      case SDL_KEYDOWN: {
        if (event.key.keysym.sym == SDLK_q &&
            (event.key.keysym.mod & KMOD_CTRL)) {
          quit();
          break;
        }

        unsigned char modifier = 0;
        if (event.key.keysym.mod & KMOD_CTRL) {
          modifier |= 1;
        }
        if (event.key.keysym.mod & KMOD_SHIFT) {
          modifier |= 2;
        }
        if (event.key.keysym.mod & KMOD_ALT) {
          modifier |= 4;
        }

        switch (event.key.keysym.sym) {
          // Map scroll
          case SDLK_UP: {
            notify_drag(0, 0, 0, -32, Event::ButtonLeft);
            break;
          }
          case SDLK_DOWN: {
            notify_drag(0, 0, 0, 32, Event::ButtonLeft);
            break;
          }
          case SDLK_LEFT: {
            notify_drag(0, 0, -32, 0, Event::ButtonLeft);
            break;
          }
          case SDLK_RIGHT: {
            notify_drag(0, 0, 32, 0, Event::ButtonLeft);
            break;
          }

          case SDLK_PLUS:
          case SDLK_KP_PLUS:
          case SDLK_EQUALS:
            notify_key_pressed('+', 0);
            break;
          case SDLK_MINUS:
          case SDLK_KP_MINUS:
            notify_key_pressed('-', 0);
            break;

          // Video
          case SDLK_f:
            if (event.key.keysym.mod & KMOD_CTRL) {
              gfx.set_fullscreen(!gfx.is_fullscreen());
            } else {
                // if this isn't handled the 'f' key
                // doesn't work for savegame names
                notify_key_pressed(event.key.keysym.sym, modifier);
            }
            break;
          case SDLK_RIGHTBRACKET:
            notify_zoom(1.f / 1.2f);  /* zoom out 20% */
            notify_zoom_end();
            break;
          case SDLK_LEFTBRACKET:
            notify_zoom(1.2f);  /* zoom in 20% */
            notify_zoom_end();
            break;

          // Misc
          case SDLK_F10:
            notify_key_pressed('n', 1);
            break;

          default:
            notify_key_pressed(event.key.keysym.sym, modifier);
            break;
        }

        break;
      }
      case SDL_QUIT:
        notify_key_pressed('c', 1);
        break;
      case SDL_WINDOWEVENT:
        if (SDL_WINDOWEVENT_SIZE_CHANGED == event.window.event ||
            SDL_WINDOWEVENT_RESIZED == event.window.event) {
#if defined(ANDROID) || defined(__ANDROID__)
          /* On Android, ignore physical resize events - we use a fixed
             logical resolution set in VideoSDL constructor. Only update
             screen factors for touch coordinate mapping. */
          gfx.get_screen_factor(&screen_factor_x, &screen_factor_y);
#else
          unsigned int width = event.window.data1;
          unsigned int height = event.window.data2;
          if (width > 0 && height > 0 &&
              (width != logical_w || height != logical_h)) {
            gfx.set_resolution(width, height, gfx.is_fullscreen());
            gfx.get_resolution(&logical_w, &logical_h);
            notify_resize(width, height);
          }
          gfx.get_screen_factor(&screen_factor_x, &screen_factor_y);
#endif
        }
        break;
      case SDL_USEREVENT:
        switch (event.user.code) {
          case EventUserTypeQuit:
            SDL_RemoveTimer(timer_id);
            if (screen != nullptr) {
              delete screen;
              screen = nullptr;
            }
            return;
          case EventUserTypeCall: {
            while (!deferred_calls.empty()) {
              deferred_calls.front()(nullptr);
              deferred_calls.pop_front();
            }
            break;
          }
          case EventUserTypeZoomEnd:
            zoom_debounce_timer = 0;
            notify_zoom_end();
            break;
          default:
            break;
        }
        break;
      default:
        if (event.type == eventUserTypeStep) {
          // Update and draw interface
          notify_update();

          if (screen == nullptr) {
            screen = gfx.get_screen_frame();
          }
          notify_draw(screen);

          // Swap video buffers
          gfx.swap_buffers();

          SDL_FlushEvent(eventUserTypeStep);
        }
    }
  }

  SDL_RemoveTimer(timer_id);
  if (screen != nullptr) {
    delete screen;
    screen = nullptr;
  }
}

class TimerSDL : public Timer {
 protected:
  SDL_TimerID timer_id;

 public:
  TimerSDL(unsigned int _id, unsigned int _interval, Timer::Handler *_handler)
    : Timer(_id, _interval, _handler), timer_id(0) {}

  virtual ~TimerSDL() {
    stop();
  }

  virtual void run() {
    if (timer_id == 0) {
      timer_id = SDL_AddTimer(interval, TimerSDL::callback, this);
    }
  }

  virtual void stop() {
    if (timer_id != 0) {
      SDL_RemoveTimer(timer_id);
      timer_id = 0;
    }
  }

  static Uint32 callback(Uint32 interval, void *param) {
    TimerSDL *timer = reinterpret_cast<TimerSDL*>(param);
    if (timer->handler != nullptr) {
      timer->handler->on_timer_fired(timer->id);
    }
    return interval;
  }
};

Timer *
Timer::create(unsigned int _id, unsigned int _interval,
              Timer::Handler *_handler) {
  return new TimerSDL(_id, _interval, _handler);
}
