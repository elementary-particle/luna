#include "render/blend2d/renderer.h"

#include <utility>

#include <fmt/format.h>
#include <tracy/Tracy.hpp>

#include "async/job.h"
#include "content/asset_input.h"
#include "content/lua_fs.h"
#include "fs/vfs.h"
#include "lua/util.h"
#include "render/blend2d/canvas.h"
#include "render/blend2d/font_manager.h"

namespace luna::backend::blend2d {

class Blend2dRenderer::LoadImageJob final : public AsyncJob {
public:
  void Invoke(lua_State *L) override;
  void Run() override;
  int Finish(lua_State *L) override;

private:
  AssetInput input_;
  std::string path_;
  file::MappedFile mapping_;
  Image image_;
};

class Blend2dRenderer::LoadFontfaceJob final : public AsyncJob {
public:
  explicit LoadFontfaceJob(BLFontManager font_mgr)
      : font_mgr_(std::move(font_mgr)) {}
  void Invoke(lua_State *L) override;
  void Run() override;
  int Finish(lua_State *L) override;

private:
  BLFontManager font_mgr_;
  AssetInput input_;
  std::string path_;
  file::MappedFile mapping_;
};

std::unique_ptr<AsyncJob> Blend2dRenderer::MakeLoadImageJob() {
  return std::make_unique<LoadImageJob>();
}

void Blend2dRenderer::LoadImageJob::Invoke(lua_State *L) {
  input_ = lua_fs::CheckAssetInput(L, 2);
  path_ = input_.path;
}

void Blend2dRenderer::LoadImageJob::Run() {
  status_ = input_.Map(&mapping_);
  if (!status_)
    return;
  ZoneScopedN("LoadImage");
  if (image_.image.read_from_data(mapping_.data(),
          static_cast<size_t>(mapping_.size())) != BL_SUCCESS ||
      image_.image.is_empty()) {
    DecodeError(path_, fmt::format("failed to decode image: {}", path_));
  }
}

int Blend2dRenderer::LoadImageJob::Finish(lua_State *L) {
  ZoneScopedN("FinishLoadImage");
  auto *image = lua::New<Image>(L, std::move(image_));
  lua::AccountNativeAllocation(L, image->NativeBytes());
  lua_pushnumber(L, image->image.width());
  lua_pushnumber(L, image->image.height());
  return 3;
}

std::unique_ptr<AsyncJob> Blend2dRenderer::MakeLoadFontfaceJob() {
  return std::make_unique<LoadFontfaceJob>(font_mgr_);
}

void Blend2dRenderer::LoadFontfaceJob::Invoke(lua_State *L) {
  input_ = lua_fs::CheckAssetInput(L, 2);
  path_ = input_.path;
}

void Blend2dRenderer::LoadFontfaceJob::Run() {
  status_ = input_.Map(&mapping_);
  if (!status_)
    return;
  if (!RegisterRuntimeFont(&font_mgr_, std::move(mapping_))) {
    DecodeError(path_, fmt::format("failed to register font '{}'", path_));
  }
}

int Blend2dRenderer::LoadFontfaceJob::Finish(lua_State *L) {
  lua_pushboolean(L, true);
  return 1;
}

} // namespace luna::backend::blend2d
