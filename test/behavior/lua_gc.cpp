#include "lua/util.h"

#include <cassert>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <memory>

namespace {
constexpr double kMB = 1024.0 * 1024.0;
constexpr double kMinDebt = 64.0 * 1024.0;
constexpr double kMaxStepDebt = 4.0 * kMB;

struct LuaCloser {
  void operator()(lua_State *L) const { lua_close(L); }
};
using LuaState = std::unique_ptr<lua_State, LuaCloser>;

LuaState NewState() {
  lua_State *L = luaL_newstate();
  assert(L);
  luaL_openlibs(L);
  return LuaState(L);
}

// Exercise the stricter alignment needed by Android filesystem callbacks
// even on hosts whose std::function only requires pointer alignment.
struct alignas(64) AlignedHandle {
  static constexpr const char *MT = "test.AlignedHandle";
  int *destroyed;
  ~AlignedHandle() { ++*destroyed; }
};

void CheckUserdataAlignment() {
  int destroyed = 0;
  auto owner = NewState();
  lua_State *L = owner.get();
  lua::NewType<AlignedHandle>(L);
  lua_pop(L, 1);
  for (int i = 0; i < 32; ++i) {
    auto *handle = lua::New<AlignedHandle>(L, &destroyed);
    const auto raw = reinterpret_cast<uintptr_t>(lua_touserdata(L, -1));
    const auto address = reinterpret_cast<uintptr_t>(handle);
    assert(address % alignof(AlignedHandle) == 0);
    assert(address >= raw && address + sizeof(*handle) <= raw + lua_objlen(L, -1));
    assert(lua::Check<AlignedHandle>(L, -1) == handle);
    assert(lua::Test<AlignedHandle>(L, -1) == handle);
    lua_pop(L, 1);
  }
  lua_pushnil(L);
  assert(!lua::Test<AlignedHandle>(L, -1));
  lua_pop(L, 1);
  lua_gc(L, LUA_GCCOLLECT, 0);
  assert(destroyed == 32);
}

double ElapsedMs(std::chrono::steady_clock::time_point started) {
  return std::chrono::duration<double, std::milli>(
      std::chrono::steady_clock::now() - started).count();
}
}

int main() {
  CheckUserdataAlignment();

  // Native debt is no longer clamped to 64 MiB, so scheduling can see the
  // full amount produced by several large image uploads.
  {
    auto L = NewState();
    lua::AccountNativeAllocation(L.get(), 40.0 * kMB);
    lua::AccountNativeAllocation(L.get(), 40.0 * kMB);
    assert(std::abs(lua::NativeGCDebt(L.get()) - 80.0 * kMB) < 1.0);
    assert(std::abs(lua::StepNativeGC(L.get(), 0.0) - 80.0 * kMB) < 1.0);
  }

  // One bounded step must not consume the old 16 MiB single-step budget.
  {
    auto L = NewState();
    lua::AccountNativeAllocation(L.get(), 64.0 * kMB);
    const double before = lua::NativeGCDebt(L.get());
    const auto started = std::chrono::steady_clock::now();
    const double remaining = lua::StepNativeGC(L.get(), 0.5);
    const double consumed = before - remaining;
    assert(consumed > 0.0);
    assert(consumed <= kMaxStepDebt + 1.0);
    assert(remaining > 0.0);
    // Generous CI bound; the deterministic consumed bound above is the real
    // regression check against an unbounded LUA_GCSTEP.
    assert(ElapsedMs(started) < 50.0);
  }

  // Repeated bounded calls make progress and eventually drain the debt.
  {
    auto L = NewState();
    lua::AccountNativeAllocation(L.get(), 64.0 * kMB);
    int calls = 0;
    while (lua::NativeGCDebt(L.get()) >= kMinDebt && calls < 1000) {
      lua::StepNativeGC(L.get(), 2.0);
      ++calls;
    }
    assert(lua::NativeGCDebt(L.get()) < kMinDebt);
    assert(calls > 0 && calls < 1000);
  }

  // Exercise a real LuaJIT heap as well as the native debt counter.
  {
    auto L = NewState();
    for (int i = 0; i < 20000; ++i) {
      lua_newtable(L.get());
      lua_pushinteger(L.get(), i);
      lua_setfield(L.get(), -2, "n");
      lua_pop(L.get(), 1);
    }
    lua::AccountNativeAllocation(L.get(), 16.0 * kMB);
    const auto started = std::chrono::steady_clock::now();
    lua::StepNativeGC(L.get(), 1.0);
    assert(ElapsedMs(started) < 50.0);
  }
}
