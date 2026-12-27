/*
 * event_loop-dummy.cc - Dummy event loop for headless/Android builds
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

#include "src/event_loop.h"

class EventLoopDummy : public EventLoop {
 public:
  EventLoopDummy() {}
  virtual ~EventLoopDummy() {}

  virtual void run() {}
  virtual void quit() {}
  virtual void deferred_call(DeferredCall call, void *data) {
    if (call) {
      call(data);
    }
  }
};

EventLoop &
EventLoop::get_instance() {
  if (instance == nullptr) {
    instance = new EventLoopDummy();
  }
  return *instance;
}

class TimerDummy : public Timer {
 public:
  TimerDummy(unsigned int id, unsigned int interval, Handler *handler)
    : Timer(id, interval, handler) {}
  virtual ~TimerDummy() {}

  virtual void run() {}
  virtual void stop() {}
};

Timer *
Timer::create(unsigned int id, unsigned int interval, Handler *handler) {
  return new TimerDummy(id, interval, handler);
}
