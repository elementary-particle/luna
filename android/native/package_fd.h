#pragma once
#include "fs/vfs.h"
#include <utility>

namespace luna {
std::shared_ptr<file::FileSource> OpenAndroidCompanions(const std::vector<std::pair<std::string, int>> &files);
// Duplicates a caller-owned provider descriptor; never reopens its pathname.
std::shared_ptr<file::FileSource> OpenAndroidPackage(int fd, bool prefer_mapping = true);
}
