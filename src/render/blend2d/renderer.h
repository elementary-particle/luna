#ifndef LUNA_BLEND2D_RENDERER_H
#define LUNA_BLEND2D_RENDERER_H

#include <SDL3/SDL.h>

#include <memory>
#include <string>

#include <blend2d/blend2d.h>

#include "render/renderer.h"

namespace luna::backend::blend2d {

class Blend2dRenderer final : public Renderer {
private:
  class LoadImageJob;
  class LoadFontfaceJob;

  void CreatePresentationResources();
  void DestroyPresentationResources();
  bool EnsureGraphicsReady();
  void RecreatePresentationResources();
  bool LockFramebufferTexture();
  void UnlockFramebufferTexture();
  void SetFatalError(std::string message);

  static int L_MakeCanvas(lua_State *L);

  SDL_Renderer *sdl_renderer_ = nullptr;
  SDL_Texture *texture_ = nullptr;
  uint64_t texture_revision_ = 0;
  BLImage framebuffer_;
  BLFontManager font_mgr_;
  void *locked_texture_pixels_ = nullptr;
  int locked_texture_pitch_ = 0;
  bool clear_locked_texture_ = false;

  bool graphics_ready_ = false;
  bool frame_active_ = false;
  bool fatal_error_ = false;
  uint32_t thread_count_ = 0;
  std::string fatal_error_message_;

public:
  explicit Blend2dRenderer(uint32_t thread_count = 0);
  ~Blend2dRenderer() override = default;

  bool Init(const WindowState &window) override;
  void ReleaseLua(lua_State *L) override;
  void Fini() override;
  bool Poll() override;
  [[nodiscard]] AcquireResult AcquireFrame(lua_State *L) override;
  bool EndFrame() override;
  void BindLua(lua_State *L) override;
  bool HasFatalError() const override { return fatal_error_; }
  const std::string &GetFatalError() const override {
    return fatal_error_message_;
  }

  std::unique_ptr<AsyncJob> MakeLoadImageJob() override;
  std::unique_ptr<AsyncJob> MakeLoadFontfaceJob() override;
};

} // namespace luna::backend::blend2d

#endif
