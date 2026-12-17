#include "package_fd.h"
#include "fs/package_file_source.h"
#include <algorithm>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <map>
#include <stdexcept>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

namespace luna {
namespace {
using namespace file;
FileStatus Error(const char *operation) {
  return FileStatus::Error(FileStatusCode::kIoError, operation, "bundle",
      std::strerror(errno), errno);
}
struct Descriptor {
  int fd;
  explicit Descriptor(int original) : fd(fcntl(original, F_DUPFD_CLOEXEC, 0)) {
    if (fd < 0) throw std::runtime_error("Cannot duplicate bundle descriptor");
  }
  ~Descriptor() { close(fd); }
};
struct Mapping {
  void *data;
  size_t size;
  ~Mapping() { munmap(data, size); }
};
class Stream final : public FileStream {
public:
  Stream(std::shared_ptr<Descriptor> fd, FileInfo info)
      : fd_(std::move(fd)), info_(std::move(info)) {}
  const FileInfo &info() const noexcept override { return info_; }
  uint64_t position() const noexcept override { return position_; }
  bool eof() const noexcept override { return position_ >= info_.size; }
  FileStatus Read(std::span<std::byte> output, size_t *read) override {
    *read = 0;
    if (eof() || output.empty()) return {};
    size_t size = static_cast<size_t>(std::min<uint64_t>(output.size(), info_.size - position_));
    size = std::min(size, static_cast<size_t>(std::numeric_limits<ssize_t>::max()));
    ssize_t count;
    do { count = pread(fd_->fd, output.data(), size, static_cast<off_t>(position_)); }
    while (count < 0 && errno == EINTR);
    if (count < 0) return Error("read");
    *read = static_cast<size_t>(count);
    position_ += *read;
    return {};
  }
  FileStatus Seek(int64_t offset, std::ios_base::seekdir whence) override {
    int64_t base = whence == std::ios::beg ? 0 :
        whence == std::ios::cur ? static_cast<int64_t>(position_) : static_cast<int64_t>(info_.size);
    if ((offset < 0 && offset < -base) ||
        (offset >= 0 && offset > std::numeric_limits<int64_t>::max() - base)) {
      return FileStatus::Error(FileStatusCode::kIoError, "seek", "bundle", "Invalid offset");
    }
    position_ = static_cast<uint64_t>(base + offset);
    return {};
  }
private:
  std::shared_ptr<Descriptor> fd_;
  FileInfo info_;
  uint64_t position_ = 0;
};
class DescriptorSource final : public FileSource {
public:
  explicit DescriptorSource(int fd) : fd_(std::make_shared<Descriptor>(fd)) {
    struct stat info{};
    if (fstat(fd_->fd, &info) || !S_ISREG(info.st_mode) || info.st_size <= 0) {
      throw std::runtime_error("Provider must expose a nonempty, seekable bundle file. Use Import bundle instead.");
    }
    info_.path = "bundle";
    info_.size = static_cast<uint64_t>(info.st_size);
  }
  std::string_view DebugName() const noexcept override { return "android-descriptor"; }
  FileStatus Stat(std::string_view, FileInfo *out) override { *out = info_; return {}; }
  FileStatus List(std::string_view, std::vector<FileInfo> *) override {
    return FileStatus::Error(FileStatusCode::kNotADirectory, "list", "bundle", "Not a directory");
  }
  FileStatus OpenFile(std::string_view, const ReadOptions &, std::unique_ptr<FileStream> *out) override {
    *out = std::make_unique<Stream>(fd_, info_);
    return {};
  }
  FileStatus MapFile(std::string_view, const ReadOptions &, MappedFile *out) override {
    if (info_.size > std::numeric_limits<size_t>::max()) {
      return FileStatus::Error(FileStatusCode::kUnsupported, "map", "bundle", "Bundle exceeds address space");
    }
    size_t size = static_cast<size_t>(info_.size);
    void *data = mmap(nullptr, size, PROT_READ, MAP_PRIVATE, fd_->fd, 0);
    if (data == MAP_FAILED) return Error("map");
    auto owner = std::shared_ptr<Mapping>(new Mapping{data, size});
    *out = MappedFile::FromNativeMapping(
        {static_cast<const std::byte *>(data), size}, owner, info_);
    return {};
  }
private:
  std::shared_ptr<Descriptor> fd_;
  FileInfo info_;
};
class CompanionSource final : public FileSource {
public:
  explicit CompanionSource(const std::vector<std::pair<std::string, int>> &files) {
    for (const auto &[name, fd] : files) {
      if (name.empty() || name == "." || name == ".." ||
          name.find_first_of("/\\:") != std::string::npos || name.find('\0') != std::string::npos ||
          sources_.contains(name)) throw std::runtime_error("Invalid companion bundle name");
      sources_.emplace(name, std::make_shared<DescriptorSource>(fd));
    }
  }
  std::string_view DebugName() const noexcept override { return "android-companions"; }
  FileStatus Stat(std::string_view path, FileInfo *out) override {
    auto source = Find(path);
    if (!source) return Missing(path);
    auto status = source->Stat(path, out);
    if (status) out->path = path;
    return status;
  }
  FileStatus List(std::string_view path, std::vector<FileInfo> *) override { return Missing(path); }
  FileStatus OpenFile(std::string_view path, const ReadOptions &options, std::unique_ptr<FileStream> *out) override {
    auto source = Find(path);
    return source ? source->OpenFile(path, options, out) : Missing(path);
  }
  FileStatus MapFile(std::string_view path, const ReadOptions &options, MappedFile *out) override {
    auto source = Find(path);
    return source ? source->MapFile(path, options, out) : Missing(path);
  }
private:
  std::shared_ptr<DescriptorSource> Find(std::string_view path) {
    auto it = sources_.find(path);
    return it == sources_.end() ? nullptr : it->second;
  }
  static FileStatus Missing(std::string_view path) {
    return FileStatus::Error(FileStatusCode::kNotFound, "open", std::string(path), "Companion bundle not found");
  }
  std::map<std::string, std::shared_ptr<DescriptorSource>, std::less<>> sources_;
};
} // namespace
std::shared_ptr<file::FileSource> OpenAndroidPackage(int fd, bool prefer_mapping) {
  DescriptorSource source(fd);
  std::shared_ptr<file::FileSource> package;
  file::PackageOpenOptions options;
  options.prefer_native_mapping = prefer_mapping;
  auto status = file::OpenPackageFileSource(source, "bundle", options, &package);
  if (!status) throw std::runtime_error(status.message());
  return package;
}
std::shared_ptr<file::FileSource> OpenAndroidCompanions(const std::vector<std::pair<std::string, int>> &files) {
  return std::make_shared<CompanionSource>(files);
}
} // namespace luna
