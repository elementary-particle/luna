#ifndef LUNA_RENDER_RENDERER_H
#define LUNA_RENDER_RENDERER_H

#include <memory>
#include <string>

#include "platform/window.h"

struct lua_State;

namespace luna {

class AsyncJob;

enum class AcquireResult { Ready, Unavailable, Failed };

class Renderer {
protected:
  Renderer();
  void ReleaseFrameCanvas(lua_State *L);

  const WindowState *window_ = nullptr;
  lua_State *lua_ = nullptr;
  int window_canvas_ref_;
  int frame_canvas_ref_;

public:
  virtual ~Renderer() = default;

  virtual SDL_WindowFlags WindowFlags() const { return 0; }
  virtual bool Init(const WindowState &window) = 0;
  virtual void ReleaseLua(lua_State *L);
  virtual void Fini() = 0;
  // Service graphics resources without acquiring or drawing a window frame.
  virtual bool Poll() = 0;
  virtual bool FlushWork() { return true; }
  virtual bool PresentationSuspended() const {
    return !window_ || !window_->drawable;
  }
  void PushFrameCanvas(lua_State *L) const;
  bool IsFrameCanvas(lua_State *L, int index) const;
  [[nodiscard]] virtual AcquireResult AcquireFrame(lua_State *L) = 0;
  virtual bool EndFrame() = 0;
  virtual void BindLua(lua_State *L) = 0;
  virtual bool HasFatalError() const = 0;
  virtual const std::string &GetFatalError() const = 0;

  virtual std::unique_ptr<AsyncJob> MakeLoadImageJob() = 0;
  virtual std::unique_ptr<AsyncJob> MakeLoadFontfaceJob() = 0;
};

} // namespace luna

#endif
