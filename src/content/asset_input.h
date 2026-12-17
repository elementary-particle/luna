#ifndef LUNA_CONTENT_ASSET_INPUT_H
#define LUNA_CONTENT_ASSET_INPUT_H

#include "fs/vfs.h"

#include <memory>
#include <string>

namespace luna {

// Capture on the Lua thread; resolve/open on a worker.
struct AssetInput {
  std::shared_ptr<file::FileSource> source;
  std::string path;
  file::MappedFile blob;

  file::FileStatus Map(file::MappedFile *out) const;
  file::FileStatus Open(std::unique_ptr<file::FileStream> *out) const;
};

} // namespace luna

#endif
