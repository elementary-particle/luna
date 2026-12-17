#ifndef LUNA_CONTENT_GAME_STORAGE_H
#define LUNA_CONTENT_GAME_STORAGE_H

#include "fs/vfs.h"

#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace luna {

struct AssetInput;

class StorageRoot {
public:
  file::FileStatus Ref(std::string_view path, AssetInput &input) const;
  file::FileStatus Read(std::string_view path, file::MappedFile *out) const;
  file::FileStatus Open(
      std::string_view path, std::unique_ptr<file::FileStream> *out) const {
    return source_->OpenFile(path, {}, out);
  }
  file::FileStatus Stat(std::string_view path, file::FileInfo *out) const {
    return source_->Stat(path, out);
  }
  file::FileStatus List(
      std::string_view path, std::vector<file::FileInfo> *out) const {
    return source_->List(path, out);
  }
  file::FileStatus Write(
      std::string_view path, std::span<const std::byte> bytes) const;
  file::FileStatus Remove(std::string_view path) const;

private:
  friend class GameStorage;
  StorageRoot(
      std::shared_ptr<file::FileSource> source, std::string writable_root)
      : source_(std::move(source)), writable_root_(std::move(writable_root)) {}

  std::shared_ptr<file::FileSource> source_;
  std::string writable_root_;
};

class GameStorage {
public:
  explicit GameStorage(std::string root = ".", std::string storage_root = "",
      std::string game_id = "");
  explicit GameStorage(std::shared_ptr<file::FileSource> source,
      std::string storage_root = "", std::string game_id = "",
      std::shared_ptr<file::FileSource> mount_source = nullptr);
  file::Vfs &files() { return *game_; }
  const file::Vfs &files() const { return *game_; }
  const std::string &UserRoot() const { return user_root_; }
  const std::string &Entry() const { return entry_; }

  StorageRoot Game() const { return {game_, {}}; }
  StorageRoot User() const { return {user_, user_root_}; }
  StorageRoot Cache() const { return {cache_, cache_root_}; }

private:
  void Initialize(const std::shared_ptr<file::FileSource> &source,
      std::string storage_root, std::string game_id,
      const std::shared_ptr<file::FileSource> &mount_source);

  std::shared_ptr<file::Vfs> game_ = std::make_shared<file::Vfs>();
  std::shared_ptr<file::FileSource> user_, cache_;
  std::string user_root_, cache_root_;
  std::string entry_;
};

} // namespace luna

#endif
