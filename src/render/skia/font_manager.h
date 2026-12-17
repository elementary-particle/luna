#ifndef LUNA_SKIA_FONT_MANAGER_H
#define LUNA_SKIA_FONT_MANAGER_H

#include <memory>

#include <skia/core/SkFontMgr.h>
#include <skia/core/SkFontStyle.h>

#include "fs/vfs.h"

namespace luna::backend::skia {

sk_sp<SkFontMgr> MakeRuntimeFontManager();
bool RegisterRuntimeFont(const sk_sp<SkFontMgr> &font_mgr,
                         file::MappedFile mapping);

} // namespace luna

#endif
