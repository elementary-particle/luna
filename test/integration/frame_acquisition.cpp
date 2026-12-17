#include <cassert>

#include <SDL3/SDL.h>

#include "lua/util.h"
#include "render/renderer.h"
#include "render/renderer_factory.h"

int main() {
  using luna::AcquireResult;

  assert(SDL_Init(SDL_INIT_VIDEO));
  auto renderer = luna::MakeRendererBackend();
  assert(renderer);
  luna::WindowState window;
  window.pixel_width = 64;
  window.pixel_height = 48;
  window.handle = SDL_CreateWindow("frame acquisition", window.pixel_width,
      window.pixel_height, renderer->WindowFlags());
  assert(window.handle);
  assert(renderer->Init(window));

  lua_State *state = luaL_newstate();
  assert(state);
  luaL_openlibs(state);
  lua_newtable(state);
  renderer->BindLua(state);
  lua_pop(state, 1);

  for (int turn = 0; turn < 2; ++turn) {
    window.drawable = false;
    assert(renderer->Poll());
    assert(renderer->AcquireFrame(state) == AcquireResult::Unavailable);
    assert(!renderer->HasFatalError());
    assert(lua_gettop(state) == turn);

    window.drawable = true;
    assert(renderer->AcquireFrame(state) == AcquireResult::Ready);
    renderer->PushFrameCanvas(state);
    assert(renderer->IsFrameCanvas(state, -1));
    if (turn > 0)
      assert(!renderer->IsFrameCanvas(state, -2));
    assert(renderer->EndFrame());
    assert(!renderer->IsFrameCanvas(state, -1));
  }

  window.pixel_width = 0;
  ++window.revision;
  assert(renderer->AcquireFrame(state) == AcquireResult::Failed);
  assert(renderer->HasFatalError());
  assert(!renderer->GetFatalError().empty());
  assert(!renderer->IsFrameCanvas(state, -1));
  assert(!renderer->Poll());

  renderer->ReleaseLua(state);
  lua_close(state);
  renderer->Fini();
  SDL_DestroyWindow(window.handle);
  SDL_Quit();
}
