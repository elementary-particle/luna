#ifndef LUNA_RUNTIME_PROMISE_H
#define LUNA_RUNTIME_PROMISE_H

#include <functional>
#include <memory>
#include <unordered_map>

#include "async/worker_pool.h"

namespace luna {

class Scheduler;

class PromiseRegistry {
public:
  PromiseRegistry(Scheduler &scheduler, WorkerPool &workers)
      : scheduler_(scheduler), workers_(workers) {}

  void BindLua(lua_State *state);
  int Submit(lua_State *state, std::unique_ptr<AsyncJob> job);
  // Other executors use the same Lua futures. Both calls are main-thread only.
  // Settle consumes the top count values, including nil and err on rejection.
  PromiseId Create(lua_State *state, std::function<void()> cancel);
  void Settle(lua_State *owner, PromiseId id, int count, bool success);
  void Drain(lua_State *owner);
  bool Closed() const { return closed_; }
  void Shutdown();

private:
  struct PromiseState;
  struct LPromise;

  Scheduler &scheduler_;
  WorkerPool &workers_;
  std::unordered_map<PromiseId, std::shared_ptr<PromiseState>> pending_;
  bool closed_ = false;

  void PushPending(
      lua_State *state, PromiseId id, std::function<void()> cancel);
  static int L_PromiseCancel(lua_State *L);
  static int L_PromisePoll(lua_State *L);
  static int L_PromiseResult(lua_State *L);
  static int L_PromiseEvent(lua_State *L);
};

} // namespace luna

#endif
