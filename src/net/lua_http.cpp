#include "net/lua_http.h"

#include <cmath>
#include <string_view>

#include "content/lua_fs.h"
#include "lua/util.h"
#include "net/http_client.h"
#include "runtime/promise.h"

namespace luna::lua_http {
namespace {

std::string_view String(lua_State *L, int index) {
  luaL_checktype(L, index, LUA_TSTRING);
  size_t size;
  const char *s = lua_tolstring(L, index, &size);
  return {s, size};
}

bool Token(std::string_view text) {
  constexpr std::string_view allowed = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLM"
                                       "NOPQRSTUVWXYZ0123456789!#$%&'*+-.^_`|~";
  return !text.empty() && text.find_first_not_of(allowed) == text.npos;
}

// Capture into caller-owned storage under pcall. A Lua argument error can
// longjmp out of any field lookup, even after a body has been copied.
int Capture(lua_State *L) {
  auto &r = *static_cast<HttpRequest *>(lua_touserdata(L, 2));
  luaL_checktype(L, 1, LUA_TTABLE);
  lua_getfield(L, 1, "url");
  r.url = String(L, -1);
  // Keep all owning objects outside this protected Lua call.
  for (size_t i = 0; i < 5 && i < r.url.size(); ++i)
    if (r.url[i] >= 'A' && r.url[i] <= 'Z')
      r.url[i] += 'a' - 'A';
  if ((!r.url.starts_with("http://") && !r.url.starts_with("https://")) ||
      r.url.size() <= r.url.find(':') + 3 ||
      r.url.find_first_of("\r\n\0", 0, 3) != r.url.npos)
    return luaL_error(L, "http.request: expected an HTTP or HTTPS URL");
  lua_pop(L, 1);

  lua_getfield(L, 1, "method");
  if (!lua_isnil(L, -1)) {
    r.method = String(L, -1);
    if (!Token(r.method))
      return luaL_error(L, "http.request: invalid method");
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "timeout");
  if (!lua_isnil(L, -1)) {
    luaL_checktype(L, -1, LUA_TNUMBER);
    double ms = std::ceil(lua_tonumber(L, -1) * 1000);
    if (!(ms > 0 && ms <= 2147483647))
      return luaL_error(L, "http.request: invalid timeout in seconds");
    r.timeout_ms = static_cast<long>(ms);
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "max_bytes");
  if (!lua_isnil(L, -1)) {
    luaL_checktype(L, -1, LUA_TNUMBER);
    double bytes = lua_tonumber(L, -1);
    if (!(bytes >= 0 && bytes <= 16 * 1024 * 1024) ||
        bytes != std::floor(bytes))
      return luaL_error(
          L, "http.request: max_bytes must be an integer in [0, 16 MiB]");
    r.max_bytes = static_cast<size_t>(bytes);
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "headers");
  if (!lua_isnil(L, -1)) {
    luaL_checktype(L, -1, LUA_TTABLE);
    lua_pushnil(L);
    while (lua_next(L, -2)) {
      auto key = String(L, -2);
      auto value = String(L, -1);
      if (!Token(key) || value.find_first_of("\r\n\0", 0, 3) != value.npos)
        return luaL_error(L, "http.request: invalid HTTP header");
      // libcurl uses a trailing semicolon to send an empty field.
      r.headers.emplace_back(
          std::string(key) + (value.empty() ? ";" : ": ") + std::string(value));
      lua_pop(L, 1);
    }
  }
  lua_pop(L, 1);

  lua_getfield(L, 1, "body");
  if (!lua_isnil(L, -1)) {
    if (r.method == "HEAD")
      return luaL_error(L, "http.request: HEAD cannot have a body");
    if (lua_type(L, -1) != LUA_TSTRING && !lua_isuserdata(L, -1))
      return luaL_error(L, "http.request: expected a string or blob body");
    r.body = lua_fs::CheckBytes(L, -1);
  }
  return 0;
}

void Publish(lua_State *L, PromiseRegistry &promises, HttpRequest &r) {
  // A cancellation accepted before publication wins even if the completed
  // transfer was already queued. No partial response is visible to Lua.
  if (r.cancelled)
    r.Fail("cancelled", "HTTP request cancelled");
  if (r.error) {
    lua_pushnil(L);
    lua_createtable(L, 0, 4);
    lua_pushstring(L, r.error);
    lua_setfield(L, -2, "code");
    lua_pushstring(L, r.message);
    lua_setfield(L, -2, "message");
    lua_pushliteral(L, "http.request");
    lua_setfield(L, -2, "operation");
    lua_pushinteger(L, r.native_code);
    lua_setfield(L, -2, "native_code");
    promises.Settle(L, r.id, 2, false);
    return;
  }
  lua_createtable(L, 0, 3);
  lua_pushinteger(L, r.status);
  lua_setfield(L, -2, "status");
  lua_createtable(L, 0, static_cast<int>(r.response_headers.size()));
  for (auto &[key, value] : r.response_headers) {
    lua_pushlstring(L, key.data(), key.size());
    lua_pushlstring(L, value.data(), value.size());
    lua_rawset(L, -3);
  }
  lua_setfield(L, -2, "headers");
  if (r.status != 304 && r.method != "HEAD") {
    lua::AccountNativeAllocation(L, r.response_body.capacity());
    lua_fs::PushBlob(
        L, file::MappedFile::FromOwnedBuffer(std::move(r.response_body), {}));
    lua_setfield(L, -2, "body");
  }
  promises.Settle(L, r.id, 1, true);
}

} // namespace

void Bind(lua_State *L, HttpClient &client, PromiseRegistry &promises) {
  lua_newtable(L);
  lua::PushFunction(L, [&client, &promises](lua_State *L) {
    if (lua_gettop(L) != 1 || !lua_istable(L, 1))
      return luaL_error(L, "http.request: expected one options table");
    if (promises.Closed())
      return luaL_error(L, "http.request: engine is shutting down");
    auto request = std::make_shared<HttpRequest>();
    lua_pushcfunction(L, Capture);
    lua_pushvalue(L, 1);
    lua_pushlightuserdata(L, request.get());
    if (lua_pcall(L, 2, 0, 0) != 0) {
      request.reset();
      return lua_error(L);
    }
    request->id =
        promises.Create(L, [&client, request] { client.Cancel(*request); });
    if (!client.Submit(request))
      Publish(L, promises, *request);
    return 1;
  });
  lua_setfield(L, -2, "request");
  lua_setfield(L, -2, "http");
}

void Drain(lua_State *owner, HttpClient &client, PromiseRegistry &promises) {
  for (auto &request : client.Drain())
    Publish(owner, promises, *request);
}

} // namespace luna::lua_http
