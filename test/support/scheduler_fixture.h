#ifndef LUNA_TEST_SCHEDULER_FIXTURE_H
#define LUNA_TEST_SCHEDULER_FIXTURE_H

#include "lua/util.h"
#include "runtime/scheduler.h"

#include <stdexcept>
#include <utility>

namespace luna::test {

struct SchedulerFixture {
  lua_State *state = luaL_newstate();
  Scheduler scheduler;

  explicit SchedulerFixture(std::function<void()> wake = {}) {
    if (!state)
      throw std::bad_alloc();
    luaL_openlibs(state);
    scheduler.Init(state, std::move(wake));
    lua_newtable(state);
    scheduler.BindLua(state);
    lua_setglobal(state, "luna");
  }

  ~SchedulerFixture() {
    scheduler.Shutdown();
    lua_close(state);
  }

  void Run(const char *script) {
    if (luaL_dostring(state, script) != LUA_OK)
      throw std::runtime_error(lua_tostring(state, -1));
  }

  void RunReady() {
    if (auto error = scheduler.RunReady())
      throw std::runtime_error(*error);
  }

  void Publish(const char *name, const Scheduler::Event &event) {
    Scheduler::PushEvent(state, event);
    lua_setglobal(state, name);
  }
};

} // namespace luna::test

#endif
