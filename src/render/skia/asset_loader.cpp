#include "render/skia/renderer.h"

#include <tuple>
#include <utility>

#include <fmt/format.h>
#include <skia/codec/SkCodec.h>
#include <skia/core/SkData.h>
#include <skia/core/SkStream.h>
#include <skia/gpu/graphite/Image.h>
#include <tracy/Tracy.hpp>

#include "async/job.h"
#include "content/asset_input.h"
#include "content/lua_fs.h"
#include "fs/vfs.h"
#include "lua/util.h"
#include "render/skia/canvas.h"
#include "render/skia/font_manager.h"

namespace luna::backend::skia {

class SkiaRenderer::LoadImageJob final : public AsyncJob {
public:
  explicit LoadImageJob(SkiaRenderer *renderer) : renderer_(renderer) {}
  void Invoke(lua_State *L) override;
  void Run() override;
  int Finish(lua_State *L) override;

private:
  SkiaRenderer *renderer_;
  AssetInput input_;
  std::string path_;
  file::MappedFile mapping_;
  sk_sp<SkImage> image_;
};

class SkiaRenderer::LoadFontfaceJob final : public AsyncJob {
public:
  explicit LoadFontfaceJob(sk_sp<SkFontMgr> font_mgr)
      : font_mgr_(std::move(font_mgr)) {}
  void Invoke(lua_State *L) override;
  void Run() override;
  int Finish(lua_State *L) override;

private:
  sk_sp<SkFontMgr> font_mgr_;
  AssetInput input_;
  std::string path_;
  file::MappedFile mapping_;
};

std::unique_ptr<AsyncJob> SkiaRenderer::MakeLoadImageJob() {
  return std::make_unique<LoadImageJob>(this);
}

void SkiaRenderer::LoadImageJob::Invoke(lua_State *L) {
  input_ = lua_fs::CheckAssetInput(L, 2);
  path_ = input_.path;
}

void SkiaRenderer::LoadImageJob::Run() {
  status_ = input_.Map(&mapping_);
  if (!status_)
    return;
  auto data = SkData::MakeWithProc(
      mapping_.data(), mapping_.size(),
      [](const void *, void *owner) {
        delete static_cast<file::MappedFile *>(owner);
      },
      new file::MappedFile(mapping_));
  auto stream = std::make_unique<SkMemoryStream>(std::move(data));
  ZoneScopedN("LoadImage");
  std::unique_ptr<SkCodec> codec = SkCodec::MakeFromStream(std::move(stream));
  if (!codec) {
    DecodeError(path_, fmt::format("unrecognized image format: {}", path_));
    return;
  }
  SkCodec::Result result;
  std::tie(image_, result) = codec->getImage();
  if (result != SkCodec::kSuccess) {
    DecodeError(path_,
        fmt::format(
            "failed to decode image: {}, {}", path_, fmt::underlying(result)));
    return;
  }
}

int SkiaRenderer::LoadImageJob::Finish(lua_State *L) {
  ZoneScopedN("FinishLoadImage");
  if (!renderer_->EnsureGraphicsReady()) {
    Fail(renderer_->GetFatalError());
    return 0;
  }
  image_ = SkImages::TextureFromImage(renderer_->sk_recorder_.get(), image_);
  if (!image_) {
    Fail("failed to upload decoded image");
    return 0;
  }
  auto *image = lua::New<Image>(L, std::move(image_));
  lua::AccountNativeAllocation(L, image->NativeBytes());

  lua_pushnumber(L, image->sk->width());
  lua_pushnumber(L, image->sk->height());

  return 3;
}

std::unique_ptr<AsyncJob> SkiaRenderer::MakeLoadFontfaceJob() {
  return std::make_unique<LoadFontfaceJob>(font_mgr_);
}

void SkiaRenderer::LoadFontfaceJob::Invoke(lua_State *L) {
  input_ = lua_fs::CheckAssetInput(L, 2);
  path_ = input_.path;
}

void SkiaRenderer::LoadFontfaceJob::Run() {
  status_ = input_.Map(&mapping_);
  if (!status_)
    return;
  ZoneScopedN("LoadFontface");
  if (!font_mgr_ || !RegisterRuntimeFont(font_mgr_, std::move(mapping_))) {
    DecodeError(path_, fmt::format("failed to register font '{}'", path_));
  }
}

int SkiaRenderer::LoadFontfaceJob::Finish(lua_State *L) {
  lua_pushboolean(L, true);
  return 1;
}

} // namespace luna::backend::skia
