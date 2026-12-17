#ifndef LUNA_LUA_UTIL_H
#define LUNA_LUA_UTIL_H

extern "C" {
#include "lauxlib.h"
#include "lua.h"
#include "lualib.h"
}

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <functional>
#include <memory>
#include <utility>

namespace lua {

// Allocation pressure shared by all coroutines of one Lua state. Native image
// storage is invisible to Lua's allocator. Defer GC until the frame boundary,
// after bindings and renderer submissions have finished using their objects.
inline char native_allocation_key;
inline double NativeGCDebt(lua_State *L) {
  lua_pushlightuserdata(L, &native_allocation_key);
  lua_rawget(L, LUA_REGISTRYINDEX);
  const double pending = lua_tonumber(L, -1);
  lua_pop(L, 1);
  return pending;
}
inline void AccountNativeAllocation(lua_State *L, size_t bytes) {
  const double pending = NativeGCDebt(L);
  lua_pushlightuserdata(L, &native_allocation_key);
  // Keep the full debt. The per-frame budget below bounds pause time; capping
  // the counter here would make a large allocation look smaller than it is.
  lua_pushnumber(L, pending + double(bytes));
  lua_rawset(L, LUA_REGISTRYINDEX);
}
// Perform bounded incremental work for allocations invisible to LuaJIT's
// collector. A single large LUA_GCSTEP can block the main thread for tens of
// milliseconds; small steps with a time budget keep the tail bounded and carry
// the remaining debt into later frames.
inline double StepNativeGC(lua_State *L, double budget_ms) {
  constexpr double kMinDebt = 64.0 * 1024.0;
  constexpr double kStepKB = 32.0;
  constexpr int kMaxSteps = 128;
  double pending = NativeGCDebt(L);
  // LuaJIT already schedules collection for Lua allocations. Only add work
  // for native allocations invisible to that collector, not for every wake.
  if (pending < kMinDebt || budget_ms <= 0.0) return pending;
  const auto started = std::chrono::steady_clock::now();
  for (int step = 0; step < kMaxSteps && pending >= kMinDebt; ++step) {
    const int kb = static_cast<int>(
        std::min(kStepKB, pending / 1024.0));
    if (kb <= 0) break;
    lua_gc(L, LUA_GCSTEP, kb);
    pending -= double(kb) * 1024.0;
    const double elapsed = std::chrono::duration<double, std::milli>(
        std::chrono::steady_clock::now() - started).count();
    if (elapsed >= budget_ms) break;
  }
  lua_pushlightuserdata(L, &native_allocation_key);
  lua_pushnumber(L, pending);
  lua_rawset(L, LUA_REGISTRYINDEX);
  return pending;
}

// LuaJIT userdata can be only pointer-aligned. Android libc++ callbacks and
// filesystem handles containing them can require 16-byte alignment. Reserve
// padding only for stricter types and recover the same address on every access.
template <typename T>
inline constexpr size_t UserdataSize =
    sizeof(T) + (alignof(T) > alignof(void *) ? alignof(T) - 1 : 0);

template <typename T> T *UserdataPointer(void *raw) {
  if constexpr (alignof(T) > alignof(void *)) {
    if (!raw)
      return nullptr;
    size_t space = UserdataSize<T>;
    raw = std::align(alignof(T), sizeof(T), raw, space);
  }
  return static_cast<T *>(raw);
}

template <typename T, typename... Args>
T *NewUserdata(lua_State *L, Args &&...args) {
  void *raw = lua_newuserdata(L, UserdataSize<T>);
  return std::construct_at(UserdataPointer<T>(raw), std::forward<Args>(args)...);
}

using Function = std::function<int(lua_State *)>;

inline int DestroyFunction(lua_State *L) {
  std::destroy_at(UserdataPointer<Function>(lua_touserdata(L, 1)));
  return 0;
}

inline void PushFunction(lua_State *L, Function &&v) {
  NewUserdata<Function>(L, std::move(v));

  if (luaL_newmetatable(L, "luna.std_function")) {
    lua_pushcfunction(L, &DestroyFunction);
    lua_setfield(L, -2, "__gc");
  }
  lua_setmetatable(L, -2);

  lua_pushcclosure(
      L,
      [](lua_State *L) {
        auto *f = UserdataPointer<Function>(
            lua_touserdata(L, lua_upvalueindex(1)));
        return (*f)(L);
      },
      1);
}

template <typename T> T *Test(lua_State *L, int i) {
  return UserdataPointer<T>(luaL_testudata(L, i, T::MT));
}

template <typename T> T *Check(lua_State *L, int i) {
  return UserdataPointer<T>(luaL_checkudata(L, i, T::MT));
}

template <typename T, typename... Args>
T *New(lua_State *L, Args &&...args) {
  T *p = NewUserdata<T>(L, std::forward<Args>(args)...);
  luaL_getmetatable(L, T::MT);
  lua_setmetatable(L, -2);
  return p;
}

/* The caller is responsible for popping the metatable from the stack */
template <typename T> int NewType(lua_State *L) {
  if (luaL_newmetatable(L, T::MT)) {
    lua_pushcfunction(L, [](lua_State *L) {
      T *p = Check<T>(L, 1);
      p->~T();
      return 0;
    });
    lua_setfield(L, -2, "__gc");

    lua_pushvalue(L, -1);
    lua_setfield(L, -2, "__index");

    return 1;
  }
  return 0;
}

}; // namespace lua

#endif
