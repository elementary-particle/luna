#include "content/game_manifest.h"

#include <cmath>
#include <limits>
#include <memory>
#include <stdexcept>

#include "fs/vfs.h"
#include "lua/json.h"
#include "lua/util.h"

namespace luna {
namespace {

std::string ManifestString(
    lua_State *L, const char *key, std::string fallback = "") {
  lua_getfield(L, -1, key);
  if (lua_isnil(L, -1)) {
    lua_pop(L, 1);
    return fallback;
  }
  if (lua_type(L, -1) != LUA_TSTRING)
    throw std::runtime_error(
        std::string("game.json: expected string for ") + key);
  size_t length;
  const char *value = lua_tolstring(L, -1, &length);
  std::string result(value, length);
  lua_pop(L, 1);
  return result;
}

std::string ManifestPath(std::string_view value, bool allow_root) {
  std::string normalized;
  auto status = file::NormalizePath(value, allow_root, &normalized);
  if (!status)
    throw std::runtime_error(status.operation() + ": " + status.message());
  return normalized;
}

GameMount ParseMount(lua_State *state) {
  if (!lua_istable(state, -1))
    throw std::runtime_error("game.json: invalid mount");
  GameMount mount;
  const auto type = ManifestString(state, "type", "directory");
  if (type == "package")
    mount.type = GameMount::Type::Package;
  else if (type != "directory")
    throw std::runtime_error("game.json: unknown mount type");

  mount.path = ManifestPath(ManifestString(state, "path"), false);
  mount.prefix = ManifestPath(ManifestString(state, "prefix", "/"), true);
  lua_getfield(state, -1, "priority");
  if (!lua_isnil(state, -1)) {
    const auto priority = lua_tonumber(state, -1);
    if (lua_type(state, -1) != LUA_TNUMBER || !std::isfinite(priority) ||
        priority != std::floor(priority) ||
        priority < std::numeric_limits<int>::min() ||
        priority > std::numeric_limits<int>::max())
      throw std::runtime_error("game.json: invalid mount priority");
    mount.priority = static_cast<int>(priority);
  }
  lua_pop(state, 1);
  return mount;
}

} // namespace

GameManifest ParseGameManifest(std::string_view json) {
  std::unique_ptr<lua_State, decltype(&lua_close)> state(
      luaL_newstate(), lua_close);
  if (!state)
    throw std::bad_alloc();
  auto *stack = state.get();
  lua_json::Decode(stack, json);
  if (!lua_istable(stack, -1))
    throw std::runtime_error("game.json: expected object");

  GameManifest manifest;
  manifest.id = ManifestString(stack, "id");
  if (manifest.id.empty())
    throw std::runtime_error("game.json: id is required");
  manifest.entry =
      ManifestPath(ManifestString(stack, "entry", manifest.entry), false);
  lua_getfield(stack, -1, "mounts");
  if (lua_isnil(stack, -1))
    return manifest;
  if (!lua_istable(stack, -1))
    throw std::runtime_error("game.json: mounts must be an array");

  const auto count = lua_objlen(stack, -1);
  manifest.mounts.reserve(count);
  for (size_t index = 1; index <= count; ++index) {
    lua_rawgeti(stack, -1, static_cast<int>(index));
    manifest.mounts.push_back(ParseMount(stack));
    lua_pop(stack, 1);
  }
  return manifest;
}

} // namespace luna
