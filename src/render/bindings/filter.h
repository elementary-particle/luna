#ifndef LUNA_FILTER_BINDING_H
#define LUNA_FILTER_BINDING_H
#include "render/common/types.h"
#include "lua/util.h"
#include <cmath>
#include <cstring>
#include <initializer_list>
namespace luna::backend {
namespace filter_binding {
inline void Fields(lua_State *L, std::initializer_list<const char *> names) {
  lua_pushnil(L);
  while (lua_next(L, 2)) {
    const char *key =
        lua_type(L, -2) == LUA_TSTRING ? lua_tostring(L, -2) : nullptr;
    bool found = false;
    for (auto n : names)
      if (key && std::strcmp(key, n) == 0)
        found = true;
    if (!found)
      luaL_error(L, "filter: unknown field '%s'", key ? key : "(non-string)");
    lua_pop(L, 1);
  }
}
inline double Number(lua_State *L, const char *key, float fallback) {
  lua_getfield(L, 2, key);
  double n = lua_isnil(L, -1) ? fallback : luaL_checknumber(L, -1);
  lua_pop(L, 1);
  if (!std::isfinite(n) || std::abs(n) > 1e6)
    luaL_error(L, "filter.%s must be finite and within +/-1000000", key);
  return n;
}
inline int Integer(
    lua_State *L, const char *key, int fallback, int min, int max) {
  double n = Number(L, key, fallback);
  if (n != std::floor(n) || n < min || n > max)
    luaL_error(L, "filter.%s must be an integer in %d..%d", key, min, max);
  return int(n);
}
inline float Nonnegative(
    lua_State *L, const char *key, float fallback, float max) {
  float n = Number(L, key, fallback);
  if (n < 0 || n > max)
    luaL_error(L, "filter.%s must be in 0..%f", key, double(max));
  return n;
}
inline const char *String(lua_State *L, const char *key, const char *fallback) {
  lua_getfield(L, 2, key);
  const char *s = lua_isnil(L, -1) ? fallback : luaL_checkstring(L, -1);
  lua_pop(L, 1);
  return s;
}
inline void Array(lua_State *L, const char *key, float *out, size_t n) {
  lua_getfield(L, 2, key);
  luaL_checktype(L, -1, LUA_TTABLE);
  if (lua_objlen(L, -1) != n)
    luaL_error(L, "filter.%s has incorrect length", key);
  for (size_t i = 0; i < n; ++i) {
    lua_rawgeti(L, -1, int(i + 1));
    double v = luaL_checknumber(L, -1);
    if (!std::isfinite(v) || std::abs(v) > 1e6)
      luaL_error(L, "filter.%s contains an invalid coefficient", key);
    out[i] = float(v);
    lua_pop(L, 1);
  }
  lua_pop(L, 1);
}
inline int Pixel(lua_State *L) {
  luaL_checktype(L, 2, LUA_TTABLE);
  auto *f = lua::New<PixelFilter>(L);
  const char *type = String(L, "type", "matrix");
  if (std::strcmp(type, "matrix") == 0) {
    Fields(L, {"type", "values"});
    Array(L, "values", f->matrix.data(), 20);
  } else {
    Fields(L, {"type", "amount"});
    float v = Number(L, "amount", 1);
    auto &m = f->matrix;
    if (std::strcmp(type, "brightness") == 0)
      m[0] = m[6] = m[12] = v;
    else if (std::strcmp(type, "contrast") == 0) {
      m[0] = m[6] = m[12] = v;
      m[4] = m[9] = m[14] = .5f * (1 - v);
    } else if (std::strcmp(type, "opacity") == 0)
      m[18] = v;
    else if (std::strcmp(type, "invert") == 0) {
      m[0] = m[6] = m[12] = 1 - 2 * v;
      m[4] = m[9] = m[14] = v;
    } else if (std::strcmp(type, "saturate") == 0) {
      const float l[] = {.213f, .715f, .072f};
      for (int i = 0; i < 3; ++i)
        for (int j = 0; j < 3; ++j)
          m[i * 5 + j] = l[j] * (1 - v) + (i == j ? v : 0);
    } else if (std::strcmp(type, "hue_rotate") == 0) {
      float c = std::cos(v * float(3.141592653589793 / 180)),
            s = std::sin(v * float(3.141592653589793 / 180));
      m = {.213f + .787f * c - .213f * s, .715f - .715f * c - .715f * s,
          .072f - .072f * c + .928f * s, 0, 0, .213f - .213f * c + .143f * s,
          .715f + .285f * c + .140f * s, .072f - .072f * c - .283f * s, 0, 0,
          .213f - .213f * c - .787f * s, .715f - .715f * c + .715f * s,
          .072f + .928f * c + .072f * s, 0, 0, 0, 0, 0, 1, 0};
    } else if (std::strcmp(type, "luminance_to_alpha") == 0) {
      m = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, .2125f, .7154f, .0721f,
          0, 0};
    } else
      return luaL_error(L, "unknown pixel filter '%s'", type);
  }
  return 1;
}
inline FilterEdge Edge(lua_State *L, const char *fallback) {
  const char *s = String(L, "edge", fallback);
  if (!std::strcmp(s, "transparent"))
    return FilterEdge::Transparent;
  if (!std::strcmp(s, "clamp"))
    return FilterEdge::Clamp;
  if (!std::strcmp(s, "wrap"))
    return FilterEdge::Wrap;
  luaL_error(L, "filter.edge must be transparent, clamp, or wrap");
  return {};
}
inline int Channel(lua_State *L, const char *key) {
  const char *s = String(L, key, "a");
  if (std::strlen(s) == 1) {
    static constexpr char channels[] = "rgba";
    const char *p = std::strchr(channels, *s);
    if (p)
      return int(p - channels);
  }
  luaL_error(L, "filter.%s must be r, g, b, or a", key);
  return 0;
}
template <class Image> int ImageFactory(lua_State *L) {
  luaL_checktype(L, 2, LUA_TTABLE);
  auto *f = lua::New<ImageFilter<Image>>(L);
  const char *type = String(L, "type", "");
  if (!std::strcmp(type, "blur")) {
    Fields(L, {"type", "sigma_x", "sigma_y", "edge"});
    f->sigma_x = Nonnegative(L, "sigma_x", 0, 256);
    f->sigma_y = Nonnegative(L, "sigma_y", f->sigma_x, 256);
    f->edge = Edge(L, "transparent");
    // Skia's blur does not support repeat sampling.
    if (f->edge == FilterEdge::Wrap)
      return luaL_error(L, "blur.edge supports transparent or clamp");
  } else if (!std::strcmp(type, "erode") || !std::strcmp(type, "dilate")) {
    Fields(L, {"type", "radius_x", "radius_y"});
    f->kind =
        !std::strcmp(type, "erode") ? FilterKind::Erode : FilterKind::Dilate;
    f->radius_x = Integer(L, "radius_x", 0, 0, 256);
    f->radius_y = Integer(L, "radius_y", f->radius_x, 0, 256);
  } else if (!std::strcmp(type, "convolution")) {
    Fields(L,
        {"type", "width", "height", "kernel", "divisor", "bias", "target_x",
            "target_y", "edge", "preserve_alpha"});
    f->kind = FilterKind::Convolution;
    f->width = Integer(L, "width", 3, 1, 31);
    f->height = Integer(L, "height", f->width, 1, 31);
    if (f->width * f->height > 256)
      return luaL_error(L, "filter.kernel supports at most 256 coefficients");
    f->kernel.resize(size_t(f->width) * f->height);
    Array(L, "kernel", f->kernel.data(), f->kernel.size());
    float sum = 0;
    for (float k : f->kernel)
      sum += k;
    f->divisor = Number(L, "divisor", sum == 0 ? 1 : sum);
    if (f->divisor == 0 || !std::isfinite(1.f / f->divisor))
      return luaL_error(
          L, "filter.divisor must be nonzero and have a finite reciprocal");
    double magnitude = 0;
    for (float k : f->kernel)
      magnitude += std::abs(double(k) / f->divisor);
    if (magnitude > 1e6)
      return luaL_error(
          L, "filter normalized kernel magnitude must not exceed 1000000");
    f->bias = Number(L, "bias", 0);
    f->target_x = Integer(L, "target_x", f->width / 2, 0, f->width - 1);
    f->target_y = Integer(L, "target_y", f->height / 2, 0, f->height - 1);
    f->edge = Edge(L, "clamp");
    lua_getfield(L, 2, "preserve_alpha");
    if (!lua_isnil(L, -1) && !lua_isboolean(L, -1))
      return luaL_error(L, "filter.preserve_alpha must be boolean");
    f->preserve_alpha = lua_toboolean(L, -1);
    lua_pop(L, 1);
  } else if (!std::strcmp(type, "displacement")) {
    Fields(L, {"type", "map", "scale", "x_channel", "y_channel"});
    f->kind = FilterKind::Displacement;
    f->scale = Number(L, "scale", 0);
    f->x_channel = Channel(L, "x_channel");
    f->y_channel = Channel(L, "y_channel");
    lua_getfield(L, 2, "map");
    f->map = *lua::Check<Image>(L, -1);
    lua_pop(L, 1);
  } else
    return luaL_error(L, "unknown image filter '%s'", type);
  return 1;
}
} // namespace filter_binding
} // namespace luna::backend
#endif
