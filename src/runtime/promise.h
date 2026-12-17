#ifndef LUNA_RUNTIME_PROMISE_H
#define LUNA_RUNTIME_PROMISE_H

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
  void Drain(lua_State *owner);
  void Shutdown();

private:
  struct PromiseState;
  struct LPromise;

  Scheduler &scheduler_;
  WorkerPool &workers_;
  std::unordered_map<PromiseId, std::shared_ptr<PromiseState>> pending_;
  bool closed_ = false;

  static int L_PromisePoll(lua_State *L);
  static int L_PromiseResult(lua_State *L);
  static int L_PromiseEvent(lua_State *L);
};

} // namespace luna

#endif
