#pragma once
#include "file_vfs.h"

namespace luna {
// Duplicates a caller-owned provider descriptor; never reopens its pathname.
std::shared_ptr<file::FileSource> OpenAndroidPackage(int fd, bool prefer_mapping = true);
}
