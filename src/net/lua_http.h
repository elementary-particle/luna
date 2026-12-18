#ifndef LUNA_NET_LUA_HTTP_H
#define LUNA_NET_LUA_HTTP_H

struct lua_State;

namespace luna {
class HttpClient;
class PromiseRegistry;

namespace lua_http {
void Bind(lua_State *L, HttpClient &client, PromiseRegistry &promises);
void Drain(lua_State *owner, HttpClient &client, PromiseRegistry &promises);
} // namespace lua_http
} // namespace luna

#endif
