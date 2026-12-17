#include "content/game_storage.h"

#if defined(__ANDROID__)
#include <SDL3/SDL_system.h>
#else
#include <SDL3/SDL_filesystem.h>
#endif
#include <stdexcept>

#include "content/asset_input.h"
#include "content/game_manifest.h"
#include "fs/native_file_source.h"
#include "fs/package_file_source.h"

namespace luna {
namespace {

void RequireStatus(const file::FileStatus &status) {
  if (!status)
    throw std::runtime_error(status.operation() + ": " + status.message());
}

// A view keeps resolution anchored to the original native source, including
// its descriptor-based symlink checks. Manifest paths never become new roots.
class DirectoryView final : public file::FileSource {
public:
  DirectoryView(std::shared_ptr<file::FileSource> source, std::string prefix)
      : source_(std::move(source)), prefix_(std::move(prefix)) {}
  std::string_view DebugName() const noexcept override {
    return "directory_view";
  }
  file::FileStatus Stat(std::string_view path, file::FileInfo *out) override {
    return source_->Stat(Path(path), out);
  }
  file::FileStatus List(
      std::string_view path, std::vector<file::FileInfo> *out) override {
    auto status = source_->List(Path(path), out);
    if (status)
      for (auto &entry : *out)
        entry.path.erase(0, prefix_.size() + 1);
    return status;
  }
  file::FileStatus OpenFile(std::string_view path,
      const file::ReadOptions &options,
      std::unique_ptr<file::FileStream> *out) override {
    return source_->OpenFile(Path(path), options, out);
  }
  file::FileStatus MapFile(std::string_view path,
      const file::ReadOptions &options, file::MappedFile *out) override {
    return source_->MapFile(Path(path), options, out);
  }

private:
  std::string Path(std::string_view path) const {
    return prefix_ + "/" + std::string(path);
  }
  std::shared_ptr<file::FileSource> source_;
  std::string prefix_;
};

GameManifest ReadManifest(file::FileSource &source) {
  file::MappedFile bytes;
  const auto status = source.MapFile("game.json", {}, &bytes);
  if (status.code() == file::FileStatusCode::kNotFound)
    return {};
  RequireStatus(status);
  return ParseGameManifest(
      {bytes.empty() ? "" : reinterpret_cast<const char *>(bytes.data()),
          bytes.size()});
}

struct StoragePaths {
  std::string user;
  std::string cache;
};

StoragePaths ResolveStoragePaths(std::string root, const std::string &game_id) {
  if (root.empty()) {
#if defined(__ANDROID__)
    // SDL_GetPrefPath ignores the game ID on Android. Scope both app-private
    // directories by the validated ID, independently of the bundle location.
    const char *files = SDL_GetAndroidInternalStoragePath();
    const char *cache = SDL_GetAndroidCachePath();
    if (!files || !*files || !cache || !*cache)
      throw std::runtime_error("cannot locate Android application storage");
    const auto suffix = "/luna/" + game_id;
    return {files + suffix, cache + suffix};
#else
    std::unique_ptr<char, decltype(&SDL_free)> pref(
        SDL_GetPrefPath("luna", game_id.c_str()), SDL_free);
    if (!pref)
      throw std::runtime_error("cannot locate application storage");
    root = pref.get();
#endif
  }
  return {root + "/user", root + "/cache"};
}

void MountContent(file::Vfs &game, const GameMount &mount,
    std::shared_ptr<file::FileSource> source,
    const std::shared_ptr<file::FileSource> &mount_source) {
  file::FileInfo info;
  auto status = source->Stat(mount.path, &info);
  // A launchable archive can name companion packages beside itself.
  // Keep the native directory private; only explicit mounts are exposed.
  if (status.code() == file::FileStatusCode::kNotFound && mount_source) {
    source = mount_source;
    status = source->Stat(mount.path, &info);
  }
  RequireStatus(status);

  std::shared_ptr<file::FileSource> mounted;
  if (mount.type == GameMount::Type::Package) {
    RequireStatus(
        file::OpenPackageFileSource(*source, mount.path, {}, &mounted));
  } else {
    if (info.kind != file::FileKind::kDirectory)
      throw std::runtime_error("game.json: directory mount is not a directory");
    mounted = std::make_shared<DirectoryView>(source, mount.path);
  }
  RequireStatus(game.Mount(mount.prefix, mounted, {mount.priority}));
}

file::FileStatus ReadOnlyError(std::string_view path, const char *operation) {
  std::string normalized;
  auto status = file::NormalizePath(path, false, &normalized);
  if (!status)
    return status;
  return file::FileStatus::Error(file::FileStatusCode::kPermissionDenied,
      operation, std::string(path), "filesystem is read-only");
}

} // namespace

file::FileStatus StorageRoot::Ref(
    std::string_view path, AssetInput &input) const {
  std::string normalized;
  auto status = file::NormalizePath(path, false, &normalized);
  if (status)
    input = {source_, std::move(normalized), {}};
  return status;
}

file::FileStatus StorageRoot::Read(
    std::string_view path, file::MappedFile *out) const {
  // Mutable roots bypass the VFS cache: replacement must be immediately
  // visible.
  file::ReadOptions options;
  if (!writable_root_.empty())
    options.cache_policy = file::CachePolicy::kBypassCache;
  return source_->MapFile(path, options, out);
}

file::FileStatus StorageRoot::Write(
    std::string_view path, std::span<const std::byte> bytes) const {
  if (writable_root_.empty())
    return ReadOnlyError(path, "write");
  return file::NativeAtomicWriteUnderRoot(writable_root_, path, bytes);
}

file::FileStatus StorageRoot::Remove(std::string_view path) const {
  if (writable_root_.empty())
    return ReadOnlyError(path, "remove");
  return file::NativeRemoveFileUnderRoot(writable_root_, path);
}

GameStorage::GameStorage(
    std::string root, std::string storage_root, std::string game_id) {
  std::shared_ptr<file::FileSource> source, mount_source;
  auto status = file::OpenNativeFileSource(root, {}, &source);
  if (status.code() == file::FileStatusCode::kNotADirectory) {
    RequireStatus(file::OpenPackageFileSource(root, {}, &source));
    const auto slash = root.find_last_of("/\\");
    const auto parent =
        slash == std::string::npos ? "." : root.substr(0, slash + 1);
    RequireStatus(file::OpenNativeFileSource(parent, {}, &mount_source));
  } else {
    RequireStatus(status);
  }
  Initialize(source, std::move(storage_root), std::move(game_id), mount_source);
}

GameStorage::GameStorage(std::shared_ptr<file::FileSource> source,
    std::string storage_root, std::string game_id,
    std::shared_ptr<file::FileSource> mount_source) {
  Initialize(source, std::move(storage_root), std::move(game_id), mount_source);
}

void GameStorage::Initialize(const std::shared_ptr<file::FileSource> &source,
    std::string storage_root, std::string game_id,
    const std::shared_ptr<file::FileSource> &mount_source) {
  RequireStatus(game_->Mount("/", source));
  game_->SetMemoryBudget(64 * 1024 * 1024);

  auto manifest = ReadManifest(*source);
  entry_ = std::move(manifest.entry);
  for (const auto &mount : manifest.mounts)
    MountContent(*game_, mount, source, mount_source);

  if (game_id.empty())
    game_id = manifest.id.empty() ? "luna-development" : manifest.id;
  if (game_id.find_first_not_of(
          "abcdefghijklmnopqrstuvwxyz"
          "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-_.") != std::string::npos ||
      game_id == "." || game_id == "..")
    throw std::invalid_argument(
        "game id must contain only letters, digits, '.', '-' or '_'");
  auto paths = ResolveStoragePaths(std::move(storage_root), game_id);
  user_root_ = std::move(paths.user);
  cache_root_ = std::move(paths.cache);
  RequireStatus(file::NativeCreateDirectories(user_root_));
  RequireStatus(file::NativeCreateDirectories(cache_root_));
  RequireStatus(file::OpenNativeFileSource(user_root_, {}, &user_));
  RequireStatus(file::OpenNativeFileSource(cache_root_, {}, &cache_));
}

} // namespace luna
