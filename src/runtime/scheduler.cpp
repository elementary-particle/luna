#include "runtime/scheduler.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include <tracy/Tracy.hpp>

#include "lua/util.h"

namespace luna {

struct Scheduler::EventState {
  WaitLink *waiters_head = nullptr;
  std::function<bool()> ready;
};

namespace {

struct LEvent {
  static constexpr const char *MT = "luna.Event";
  Scheduler::Event state;
};

Scheduler *GetScheduler(lua_State *state) {
  return static_cast<Scheduler *>(lua_touserdata(state, lua_upvalueindex(1)));
}

} // namespace

void Scheduler::Init(lua_State *owner, std::function<void()> wake) {
  owner_ = owner;
  wake_ = std::move(wake);
}

void Scheduler::BindLua(lua_State *state) {
  auto bind = [this, state](const char *name, lua_CFunction function) {
    lua_pushlightuserdata(state, this);
    lua_pushcclosure(state, function, 1);
    lua_setfield(state, -2, name);
  };
  if (lua::NewType<LEvent>(state))
    bind("signal", L_EventSignal);
  lua_pop(state, 1);
  bind("start", L_Start);
  bind("make_event", L_MakeEvent);
  bind("wait", L_Wait);
  bind("now", L_Now);
  bind("after", L_After);
}

void Scheduler::Shutdown() {
  owner_ = nullptr;
  CancelAll();
}

void Scheduler::SignalExpiredTimers() {
  std::erase_if(timers_, [this](const TimerEntry &timer) {
    if (now_ < timer.deadline)
      return false;
    SignalEvent(timer.event);
    return true;
  });
}

std::optional<Scheduler::Seconds> Scheduler::NextDeadline() const {
  if (timers_.empty())
    return std::nullopt;
  auto earliest = std::min_element(timers_.begin(), timers_.end(),
      [](const TimerEntry &left, const TimerEntry &right) {
        return left.deadline < right.deadline;
      });
  return earliest->deadline;
}

bool Scheduler::IsTask(lua_State *thread) const {
  return live_tasks_.contains(thread);
}

bool Scheduler::HasReadyTasks() const {
  std::scoped_lock lock(mutex_);
  return !ready_tasks_.empty();
}

std::optional<std::string> Scheduler::RunReady(
    const std::function<const char *()> &check_resume) {
  ZoneScopedN("Lua");
  while (true) {
    Task *task;
    {
      std::scoped_lock lock(mutex_);
      if (ready_tasks_.empty())
        return std::nullopt;
      task = ready_tasks_.front();
      ready_tasks_.pop_front();
    }

    const int ready_index = std::exchange(task->ready_index, 0);
    if (ready_index != 0)
      lua_pushinteger(task->co, ready_index);
    int status = lua_resume(task->co, ready_index != 0 ? 1 : 0);
    if (check_resume) {
      if (const char *error = check_resume()) {
        lua_pushstring(task->co, error);
        status = LUA_ERRRUN;
      }
    }
    if (status == LUA_OK) {
      std::scoped_lock lock(mutex_);
      live_tasks_.erase(task->co);
    } else if (status != LUA_YIELD) {
      const char *message = lua_tostring(task->co, -1);
      luaL_traceback(task->co, task->co, message ? message : "(unknown)", 1);
      const char *trace = lua_tostring(task->co, -1);
      std::string error = trace ? trace : "(unknown)";
      lua_pop(task->co, 2);
      CancelAll();
      return error;
    }
  }
}

void Scheduler::CancelAll() {
  std::scoped_lock lock(mutex_);
  ready_tasks_.clear();
  live_tasks_.clear();
  timers_.clear();
}

bool Scheduler::HasWaiters(const Event &event) const {
  std::scoped_lock lock(mutex_);
  return event->waiters_head != nullptr;
}

Scheduler::Task::~Task() {
  UnlinkAllEvents();
  luaL_unref(owner_, LUA_REGISTRYINDEX, co_ref_);
}

void Scheduler::Task::UnlinkAllEvents() {
  for (auto &link : waits) {
    if (link.prev_task) {
      link.prev_task->next_task = link.next_task;
    } else {
      link.event->waiters_head = link.next_task;
    }
    if (link.next_task) {
      link.next_task->prev_task = link.prev_task;
    }
  }
  waits.clear();
}

Scheduler::Event Scheduler::CreateEvent(std::function<bool()> ready) {
  auto event = std::make_shared<EventState>();
  event->ready = std::move(ready);
  return event;
}

void Scheduler::PushEvent(lua_State *state, const Event &event) {
  lua::New<LEvent>(state, event);
}

void Scheduler::SignalEvent(const Event &event) {
  if (!event)
    return;
  {
    std::scoped_lock lock(mutex_);
    if (!event->waiters_head)
      return;
    while (WaitLink *link = event->waiters_head) {
      Task *task = link->task;
      task->ready_index = link->index;
      task->UnlinkAllEvents();
      ready_tasks_.push_back(task);
    }
  }
  if (wake_)
    wake_();
}

int Scheduler::L_Start(lua_State *L) {
  auto *scheduler = GetScheduler(L);
  if (!scheduler->owner_) {
    return luaL_error(L, "start: engine is shutting down");
  }
  luaL_checktype(L, 1, LUA_TFUNCTION);

  lua_State *co = lua_newthread(L);
  const int co_ref = luaL_ref(L, LUA_REGISTRYINDEX);
  lua_pushvalue(L, 1);
  lua_xmove(L, co, 1);

  std::scoped_lock lock(scheduler->mutex_);
  auto task =
      scheduler->live_tasks_.try_emplace(co, scheduler->owner_, co, co_ref)
          .first;
  scheduler->ready_tasks_.push_back(&task->second);
  return 0;
}

int Scheduler::L_MakeEvent(lua_State *L) {
  lua::New<LEvent>(L, CreateEvent());
  return 1;
}

int Scheduler::L_Wait(lua_State *L) {
  auto *scheduler = GetScheduler(L);
  const int arg_count = lua_gettop(L);
  if (arg_count <= 0) {
    return luaL_error(L, "wait: expected at least one event");
  }

  auto found = scheduler->live_tasks_.find(L);
  if (found == scheduler->live_tasks_.end()) {
    return luaL_error(L, "yield can only be called from coroutine");
  }
  Task *task = &found->second;
  if (!task->waits.empty()) {
    return luaL_error(L, "internal error: task wait event list not cleared");
  }

  // Validate every argument before linking (Lua errors may longjmp).
  int ready_index = 0;
  for (int index = 1; index <= arg_count; ++index) {
    auto *event = lua::Check<LEvent>(L, index);
    if (!ready_index && event->state->ready && event->state->ready()) {
      ready_index = index;
    }
  }
  if (ready_index) {
    lua_pushinteger(L, ready_index);
    return 1;
  }
  {
    std::scoped_lock lock(scheduler->mutex_);
    task->waits.resize(arg_count);
    for (int index = 1; index <= arg_count; ++index) {
      auto &link = task->waits[index - 1];
      link.task = task;
      link.event = lua::UserdataPointer<LEvent>(lua_touserdata(L, index))->state;
      link.index = index;
      link.next_task = link.event->waiters_head;
      if (link.next_task) {
        link.next_task->prev_task = &link;
      }
      link.event->waiters_head = &link;
    }
  }

  return lua_yield(L, 0);
}

int Scheduler::L_Now(lua_State *L) {
  lua_pushnumber(L, GetScheduler(L)->Now().count());
  return 1;
}

int Scheduler::L_After(lua_State *L) {
  auto *scheduler = GetScheduler(L);
  if (!scheduler->owner_)
    return luaL_error(L, "after: engine is shutting down");
  const double seconds = luaL_checknumber(L, 1);
  if (!std::isfinite(seconds) || seconds < 0.0) {
    return luaL_error(L, "after: seconds must be >= 0");
  }

  const Seconds deadline = scheduler->Now() + Seconds(seconds);
  auto event = CreateEvent();
  scheduler->timers_.push_back(TimerEntry{deadline, event});

  lua_pushnumber(L, deadline.count());
  lua::New<LEvent>(L, std::move(event));
  return 2;
}

int Scheduler::L_EventSignal(lua_State *L) {
  auto *event = lua::Check<LEvent>(L, 1);
  GetScheduler(L)->SignalEvent(event->state);
  return 0;
}

} // namespace luna
