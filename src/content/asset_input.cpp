#include "content/asset_input.h"

#include <algorithm>
#include <cstring>
#include <utility>

namespace luna {
namespace {

class BlobStream final : public file::FileStream {
public:
  explicit BlobStream(file::MappedFile data) : data_(std::move(data)) {}
  const file::FileInfo &info() const noexcept override { return data_.info(); }
  uint64_t position() const noexcept override { return position_; }
  bool eof() const noexcept override { return position_ >= data_.size(); }
  file::FileStatus Read(std::span<std::byte> out, size_t *read) override {
    *read = static_cast<size_t>(
        std::min<uint64_t>(out.size(), data_.size() - position_));
    if (*read)
      std::memcpy(out.data(), data_.data() + position_, *read);
    position_ += *read;
    return {};
  }
  file::FileStatus Seek(int64_t offset, std::ios::seekdir origin) override {
    auto base = origin == std::ios::beg ? 0
        : origin == std::ios::cur       ? position_
                                        : data_.size();
    if ((offset < 0 && static_cast<uint64_t>(-(offset + 1)) + 1 > base) ||
        (offset >= 0 && static_cast<uint64_t>(offset) > data_.size() - base))
      return file::FileStatus::Error(
          file::FileStatusCode::kIoError, "seek", "", "seek outside blob");
    position_ = base + offset;
    return {};
  }

private:
  file::MappedFile data_;
  uint64_t position_ = 0;
};

} // namespace

file::FileStatus AssetInput::Map(file::MappedFile *out) const {
  if (source)
    return source->MapFile(path, {}, out);
  *out = blob;
  return {};
}

file::FileStatus AssetInput::Open(
    std::unique_ptr<file::FileStream> *out) const {
  if (source)
    return source->OpenFile(path, {}, out);
  *out = std::make_unique<BlobStream>(blob);
  return {};
}

} // namespace luna
