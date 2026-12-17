#include "render/blend2d/renderer.h"

#include <cstring>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>
#include <tracy/Tracy.hpp>

#include "log.h"
#include "lua/util.h"
#include "render/blend2d/canvas.h"
#include "render/blend2d/font_manager.h"

namespace luna::backend::blend2d {

Blend2dRenderer::Blend2dRenderer(uint32_t thread_count)
    : font_mgr_(MakeRuntimeFontManager()), thread_count_(thread_count) {}

void Blend2dRenderer::SetFatalError(std::string message) {
  fatal_error_ = true;
  fatal_error_message_ = std::move(message);
  log::Error("renderer", "fatal: {}", fatal_error_message_);
}

bool Blend2dRenderer::Init(const WindowState &window) {
  window_ = &window;
  log::Info("renderer", "window created pixels={}x{} threads={}",
      window_->pixel_width, window_->pixel_height, thread_count_);
  return true;
}

void Blend2dRenderer::CreatePresentationResources() {
  if (!sdl_renderer_) {
    sdl_renderer_ = SDL_CreateRenderer(window_->handle, nullptr);
    if (!sdl_renderer_) {
      throw std::runtime_error(
          fmt::format("SDL_CreateRenderer failed: {}", SDL_GetError()));
    }
    if (!SDL_SetRenderVSync(sdl_renderer_, 1)) {
      log::Warn("renderer", "SDL_SetRenderVSync failed: {}", SDL_GetError());
    }
  }

  if (texture_) {
    SDL_DestroyTexture(texture_);
    texture_ = nullptr;
  }
  framebuffer_.reset();
  locked_texture_pixels_ = nullptr;
  locked_texture_pitch_ = 0;

  texture_ = SDL_CreateTexture(sdl_renderer_, SDL_PIXELFORMAT_ARGB8888,
      SDL_TEXTUREACCESS_STREAMING, window_->pixel_width, window_->pixel_height);
  if (!texture_) {
    throw std::runtime_error(
        fmt::format("SDL_CreateTexture failed: {}", SDL_GetError()));
  }
  texture_revision_ = window_->revision;
  clear_locked_texture_ = true;
}

void Blend2dRenderer::DestroyPresentationResources() {
  UnlockFramebufferTexture();
  framebuffer_.reset();
  if (texture_) {
    SDL_DestroyTexture(texture_);
    texture_ = nullptr;
  }
  if (sdl_renderer_) {
    SDL_DestroyRenderer(sdl_renderer_);
    sdl_renderer_ = nullptr;
  }
}

bool Blend2dRenderer::EnsureGraphicsReady() {
  if (fatal_error_) {
    return false;
  }
  if (graphics_ready_) {
    return true;
  }

  try {
    CreatePresentationResources();
  } catch (std::exception const &e) {
    SetFatalError(fmt::format("graphics initialization failed: {}", e.what()));
    return false;
  }

  graphics_ready_ = true;
  return true;
}

void Blend2dRenderer::RecreatePresentationResources() {
  try {
    CreatePresentationResources();
  } catch (std::exception const &e) {
    SetFatalError(fmt::format("presentation recreation failed: {}", e.what()));
    return;
  }

  log::Info("renderer", "recreated presentation resources pixels={}x{}",
      window_->pixel_width, window_->pixel_height);
}

bool Blend2dRenderer::LockFramebufferTexture() {
  if (!texture_) {
    SetFatalError("missing framebuffer texture");
    return false;
  }
  if (locked_texture_pixels_ != nullptr) {
    return true;
  }
  if (!SDL_LockTexture(
          texture_, nullptr, &locked_texture_pixels_, &locked_texture_pitch_)) {
    SetFatalError(fmt::format("SDL_LockTexture failed: {}", SDL_GetError()));
    return false;
  }
  if (locked_texture_pixels_ == nullptr || locked_texture_pitch_ <= 0) {
    UnlockFramebufferTexture();
    SetFatalError("SDL_LockTexture returned invalid framebuffer memory");
    return false;
  }
  if (clear_locked_texture_) {
    std::memset(locked_texture_pixels_, 0,
        static_cast<size_t>(locked_texture_pitch_) *
            static_cast<size_t>(window_->pixel_height));
    clear_locked_texture_ = false;
  }
  if (framebuffer_.create_from_data_mut(window_->pixel_width,
          window_->pixel_height, BL_FORMAT_PRGB32, locked_texture_pixels_,
          locked_texture_pitch_) != BL_SUCCESS) {
    UnlockFramebufferTexture();
    SetFatalError("failed to create Blend2D framebuffer from locked texture");
    return false;
  }
  return true;
}

void Blend2dRenderer::UnlockFramebufferTexture() {
  framebuffer_.reset();
  if (locked_texture_pixels_ == nullptr) {
    locked_texture_pitch_ = 0;
    return;
  }
  SDL_UnlockTexture(texture_);
  locked_texture_pixels_ = nullptr;
  locked_texture_pitch_ = 0;
}

void Blend2dRenderer::Fini() {
  frame_active_ = false;
  DestroyPresentationResources();
  graphics_ready_ = false;
  window_ = nullptr;
}

bool Blend2dRenderer::Poll() {
  ZoneScopedN("PollRenderer");

  if (PresentationSuspended()) {
    return !fatal_error_;
  }
  if (!EnsureGraphicsReady()) {
    return false;
  }

  if (texture_revision_ != window_->revision) {
    RecreatePresentationResources();
    if (fatal_error_) {
      return false;
    }
  }
  return !fatal_error_;
}

AcquireResult Blend2dRenderer::AcquireFrame(lua_State *L) {
  ZoneScopedN("AcquireFrame");
  frame_active_ = false;
  if (!Poll())
    return AcquireResult::Failed;
  if (PresentationSuspended())
    return AcquireResult::Unavailable;
  if (!LockFramebufferTexture()) {
    return AcquireResult::Failed;
  }

  auto *canvas = lua::New<Canvas>(L);
  canvas->is_frame = true;
  canvas->Init(std::move(framebuffer_), font_mgr_, BLMatrix2D::make_identity(),
      thread_count_);
  frame_canvas_ref_ = luaL_ref(L, LUA_REGISTRYINDEX);
  frame_active_ = true;
  return AcquireResult::Ready;
}

bool Blend2dRenderer::EndFrame() {
  ZoneScopedN("EndFrame");
  if (!frame_active_) {
    return !fatal_error_;
  }

  frame_active_ = false;
  bool took_framebuffer = false;
  lua_rawgeti(lua_, LUA_REGISTRYINDEX, frame_canvas_ref_);
  if (!lua_isnil(lua_, -1)) {
    auto *canvas = lua::Check<Canvas>(lua_, -1);
    canvas->Flush();
    framebuffer_ = canvas->TakeTopImage();
    took_framebuffer = true;
  }
  lua_pop(lua_, 1);
  ReleaseFrameCanvas(lua_);

  if (!took_framebuffer || framebuffer_.is_empty() ||
      locked_texture_pixels_ == nullptr) {
    SetFatalError("failed to access texture-backed framebuffer");
    return false;
  }

  UnlockFramebufferTexture();
  if (!SDL_RenderClear(sdl_renderer_)) {
    SetFatalError(fmt::format("SDL_RenderClear failed: {}", SDL_GetError()));
    return false;
  }
  if (!SDL_RenderTexture(sdl_renderer_, texture_, nullptr, nullptr)) {
    SetFatalError(fmt::format("SDL_RenderTexture failed: {}", SDL_GetError()));
    return false;
  }
  if (!SDL_RenderPresent(sdl_renderer_)) {
    SetFatalError(fmt::format("SDL_RenderPresent failed: {}", SDL_GetError()));
    return false;
  }
  FrameMark;

  return true;
}

} // namespace luna::backend::blend2d
