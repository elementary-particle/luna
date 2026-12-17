#include "render/skia/renderer.h"

#include <exception>
#include <utility>

#include <fmt/format.h>
#include <tracy/Tracy.hpp>

#include "log.h"
#include "lua/util.h"
#include "render/skia/canvas.h"
#include "render/skia/font_manager.h"

namespace luna::backend::skia {

SkiaRenderer::SkiaRenderer() = default;
SkiaRenderer::~SkiaRenderer() = default;

void SkiaRenderer::SetFatalError(std::string message) {
  fatal_error_ = true;
  fatal_error_message_ = std::move(message);
  log::Error("renderer", "fatal: {}", fatal_error_message_);
}

bool SkiaRenderer::Init(const WindowState &window) {
  window_ = &window;
  font_mgr_ = MakeRuntimeFontManager();
  log::Info("renderer", "window created pixels={}x{}", window_->pixel_width,
      window_->pixel_height);

#if defined(__ANDROID__)
  // Android queues these events on the SDL thread inside SDL_PumpEvents,
  // which may then block until resume. A polling handler runs too late.
  if (!SDL_AddEventWatch(WatchLifecycle, this)) {
    SetFatalError(
        fmt::format("cannot watch Android lifecycle: {}", SDL_GetError()));
    return false;
  }
#endif
  log::Info("renderer", "initialized window state; graphics init deferred");
  return true;
}

bool SkiaRenderer::EnsureGraphicsReady() {
  if (fatal_error_) {
    return false;
  }
  if (graphics_ready_) {
    return true;
  }

  try {
    InitVulkan();
    InitSkia();
  } catch (const std::exception &e) {
    SetFatalError(fmt::format("graphics initialization failed: {}", e.what()));
    return false;
  }

  graphics_ready_ = true;
  if (lua_ && window_canvas_ref_ != LUA_NOREF) {
    lua_rawgeti(lua_, LUA_REGISTRYINDEX, window_canvas_ref_);
    auto *window = lua::Check<Canvas>(lua_, -1);
    window->set_recorder(sk_recorder_.get());
    window->set_font_manager(font_mgr_);
    lua_pop(lua_, 1);
  }
  swapchain_resize_.Built(window_->pixel_width, window_->pixel_height);
  swapchain_revision_ = window_->revision;
  return true;
}

void SkiaRenderer::Fini() {
#if defined(__ANDROID__)
  if (window_)
    SDL_RemoveEventWatch(WatchLifecycle, this);
#endif
  frame_active_ = false;

  if (sk_context_ || sk_recorder_) {
    FiniSkia();
  }
  if (swapchain_) {
    DestroySwapchain();
  }
  if (tracy_vk_ready_ || tracy_vk_ctx_ || tracy_command_pool_) {
    FiniTracyVulkan();
  }

  FiniVulkan();
  graphics_ready_ = false;

  window_ = nullptr;
}

bool SDLCALL SkiaRenderer::WatchLifecycle(void *userdata, SDL_Event *event) {
  auto &renderer = *static_cast<SkiaRenderer *>(userdata);
  if (event->type == SDL_EVENT_WILL_ENTER_BACKGROUND) {
    renderer.app_backgrounded_ = true;
    try {
      renderer.ReleasePresentation();
      log::Info("renderer", "released Vulkan presentation for background");
    } catch (const std::exception &e) {
      // Never unwind through SDL's C event callback.
      renderer.SetFatalError(
          fmt::format("surface suspension failed: {}", e.what()));
    }
  } else if (event->type == SDL_EVENT_DID_ENTER_FOREGROUND) {
    renderer.app_backgrounded_ = false;
    // Recreate only after SDL has finished restoring its native window.
  }
  return true;
}

AcquireResult SkiaRenderer::PreparePresentation() {
  ZoneScopedN("Poll renderer");
  if (fatal_error_)
    return AcquireResult::Failed;
  if (PresentationSuspended())
    return AcquireResult::Unavailable;
  if (!EnsureGraphicsReady()) {
    return AcquireResult::Failed;
  }
  if (surface_invalid_ || !surface_) {
    try {
      ReleasePresentation();
      CreateSurface();
      surface_invalid_ = false;
      RecreateSwapchain();
    } catch (const std::exception &e) {
      SetFatalError(fmt::format("surface recovery failed: {}", e.what()));
    }
    if (fatal_error_)
      return AcquireResult::Failed;
    if (surface_invalid_)
      return AcquireResult::Unavailable;
  }

  if (swapchain_revision_ != window_->revision) {
    swapchain_resize_.Request(
        window_->pixel_width, window_->pixel_height, SDL_GetTicks());
    swapchain_revision_ = window_->revision;
  }
  if (swapchain_resize_.Pending()) {
    if (!swapchain_resize_.Ready(SDL_GetTicks())) {
      return AcquireResult::Unavailable;
    }
    RecreateSwapchain();
    if (fatal_error_)
      return AcquireResult::Failed;
    if (surface_invalid_)
      return AcquireResult::Unavailable;
  }

  return AcquireResult::Ready;
}

bool SkiaRenderer::Poll() {
  return PreparePresentation() != AcquireResult::Failed;
}

AcquireResult SkiaRenderer::AcquireFrame(lua_State *L) {
  ZoneScopedN("AcquireFrame");
  frame_active_ = false;
  const auto preparation = PreparePresentation();
  if (preparation != AcquireResult::Ready)
    return preparation;
  const auto acquisition = AcquireSwapchainImage();
  if (acquisition != AcquireResult::Ready)
    return acquisition;

  SkCanvas *sk = sk_recorder_->makeDeferredCanvas(
      MakeSurfaceImageInfo(static_cast<int>(surface_extent_.width),
          static_cast<int>(surface_extent_.height)),
      skgpu::graphite::TextureInfos::MakeVulkan(texture_info_));
  if (!sk) {
    SetFatalError("failed to create deferred canvas");
    return AcquireResult::Failed;
  }

  auto *canvas = lua::New<Canvas>(L);
  canvas->is_frame = true;
  canvas->set_recorder(sk_recorder_.get());
  canvas->set_font_manager(font_mgr_);
  canvas->set_sk(sk);
  frame_canvas_ref_ = luaL_ref(L, LUA_REGISTRYINDEX);
  frame_active_ = true;
  return AcquireResult::Ready;
}

bool SkiaRenderer::EndFrame() {
  ZoneScopedN("EndFrame");
  if (frame_canvas_ref_ == LUA_NOREF) {
    return !fatal_error_;
  }

  // Deferred canvases are invalid after snap(). Never expose one to script
  // tasks between requested draws.
  lua_rawgeti(lua_, LUA_REGISTRYINDEX, frame_canvas_ref_);
  lua::Check<Canvas>(lua_, -1)->set_sk(nullptr);
  lua_pop(lua_, 1);
  ReleaseFrameCanvas(lua_);
  if (!frame_active_)
    return !fatal_error_;
  frame_active_ = false;
  if (!SubmitFrame())
    return false;
  return Present(EndTracyFrame(rendered_sems_[image_index_]));
}

} // namespace luna::backend::skia
