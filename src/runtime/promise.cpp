#include "runtime/promise.h"

#include <exception>
#include <utility>
#include <vector>

#include "content/lua_fs.h"
#include "log.h"
#include "lua/util.h"
#include "runtime/scheduler.h"

namespace luna {

struct PromiseRegistry::PromiseState {
  enum class Settlement {
    PENDING = 0,
    FULFILLED,
    REJECTED,
  };

  lua_State *owner = nullptr;
  Settlement settlement = Settlement::PENDING;
  Scheduler::Event event;
  file::FileStatus error;
  std::vector<int> result_refs;

  ~PromiseState();
};

struct PromiseRegistry::LPromise {
  static constexpr const char *MT = "luna.Promise";
  std::shared_ptr<PromiseState> state;
};

PromiseRegistry::PromiseState::~PromiseState() {
  if (!owner) {
    return;
  }
  for (int ref : result_refs) {
    luaL_unref(owner, LUA_REGISTRYINDEX, ref);
  }
  result_refs.clear();
}

void PromiseRegistry::BindLua(lua_State *L) {
  if (lua::NewType<LPromise>(L)) {
    lua_pushcfunction(L, &PromiseRegistry::L_PromisePoll);
    lua_setfield(L, -2, "poll");
    lua_pushcfunction(L, &PromiseRegistry::L_PromiseResult);
    lua_setfield(L, -2, "result");
    lua_pushcfunction(L, &PromiseRegistry::L_PromiseEvent);
    lua_setfield(L, -2, "event");
  }
  lua_pop(L, 1);

  // Lua owns the yield boundary; C functions must not yield across C++ frames.
  static constexpr const char *await_source =
      "local luna = ...; return function(future) "
      "while not future:poll() do luna.wait(future:event()) end "
      "return future:result() end";
  if (luaL_loadstring(L, await_source) != 0)
    lua_error(L);
  lua_pushvalue(L, -2);
  lua_call(L, 1, 1);
  lua_setfield(L, -2, "await");
}

int PromiseRegistry::Submit(lua_State *L, std::unique_ptr<AsyncJob> job) {
  if (closed_) {
    job.reset();
    return luaL_error(L, "async job: engine is shutting down");
  }
  // Keep ownership outside Lua's protected call so argument errors cannot
  // leak a partially captured job on platforms using longjmp.
  const int arguments = lua_gettop(L);
  lua_pushlightuserdata(L, job.get());
  lua_pushcclosure(
      L,
      [](lua_State *L) {
        auto *job =
            static_cast<AsyncJob *>(lua_touserdata(L, lua_upvalueindex(1)));
        job->Invoke(L);
        return 0;
      },
      1);
  for (int i = 1; i <= arguments; ++i)
    lua_pushvalue(L, i);
  if (lua_pcall(L, arguments, 0, 0) != 0) {
    job.reset();
    return lua_error(L);
  }

  const PromiseId promise_id = workers_.EnqueueJob(std::move(job));
  auto promise = std::make_shared<PromiseState>();
  promise->event = Scheduler::CreateEvent();
  pending_[promise_id] = promise;
  lua::New<LPromise>(L, promise);
  return 1;
}

void PromiseRegistry::Drain(lua_State *owner) {
  for (auto &[promise_id, job] : workers_.DrainCompletions()) {
    auto it = pending_.find(promise_id);
    if (it == pending_.end()) {
      continue;
    }

    std::shared_ptr<PromiseState> promise = std::move(it->second);
    pending_.erase(it);
    promise->owner = owner;

    // Publish once on the main Lua state, before signaling waiters. Resource
    // finalization and releasing stream busy flags are part of settlement.
    const int top = lua_gettop(owner);
    if (!job->Rejected()) {
      try {
        const int produced = job->Finish(owner);
        if (!job->Rejected()) {
          const int first = lua_gettop(owner) - produced + 1;
          for (int i = 0; i < produced; ++i) {
            lua_pushvalue(owner, first + i);
            promise->result_refs.push_back(luaL_ref(owner, LUA_REGISTRYINDEX));
          }
        }
      } catch (const std::exception &ex) {
        job->Fail(ex.what());
      }
    }
    lua_settop(owner, top);

    if (job->Rejected()) {
      promise->settlement = PromiseState::Settlement::REJECTED;
      promise->error = job->GetError();
      // A missing optional save/settings file is ordinary first-run control
      // flow. The typed error is still delivered unchanged to every consumer.
      if (promise->error.code() == file::FileStatusCode::kNotFound) {
        log::Debug("engine", "async job {} rejected: {}", promise_id,
            promise->error.message());
      } else {
        log::Warn("engine", "async job {} rejected: {}", promise_id,
            promise->error.message());
      }
    } else {
      promise->settlement = PromiseState::Settlement::FULFILLED;
    }

    job.reset();
    scheduler_.SignalEvent(promise->event);
  }
}

void PromiseRegistry::Shutdown() {
  closed_ = true;
  // Unclaimed jobs may own mixer/renderer resources. Release them while those
  // subsystems (and Lua registry references) are still alive.
  workers_.DrainCompletions().clear();
  pending_.clear();
}

int PromiseRegistry::L_PromisePoll(lua_State *L) {
  LPromise *promise_ud = lua::Check<LPromise>(L, 1);
  std::shared_ptr<PromiseState> &promise = promise_ud->state;

  if (!promise || promise->settlement == PromiseState::Settlement::PENDING) {
    lua_pushboolean(L, 0);
    return 1;
  }

  lua_pushboolean(L, 1);
  lua_pushboolean(
      L, promise->settlement == PromiseState::Settlement::FULFILLED);
  return 2;
}

int PromiseRegistry::L_PromiseResult(lua_State *L) {
  auto &promise = lua::Check<LPromise>(L, 1)->state;
  if (promise->settlement == PromiseState::Settlement::PENDING)
    return luaL_error(L, "future.result: future is not settled");

  if (promise->settlement == PromiseState::Settlement::REJECTED) {
    lua_pushnil(L);
    lua_fs::PushFileError(L, promise->error);
    return 2;
  }
  for (int ref : promise->result_refs)
    lua_rawgeti(L, LUA_REGISTRYINDEX, ref);
  return static_cast<int>(promise->result_refs.size());
}

int PromiseRegistry::L_PromiseEvent(lua_State *L) {
  LPromise *promise_ud = lua::Check<LPromise>(L, 1);
  std::shared_ptr<PromiseState> &promise = promise_ud->state;
  Scheduler::PushEvent(L, promise->event);
  return 1;
}

} // namespace luna
