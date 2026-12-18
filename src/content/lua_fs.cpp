#include "content/lua_fs.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <exception>
#include <utility>
#include <vector>

#include "content/game_storage.h"
#include "lua/json.h"
#include "lua/util.h"

namespace luna::lua_fs {
namespace {

struct Blob {
  static constexpr const char *MT = "luna.Blob";
  file::MappedFile data;
};
struct FileRef {
  static constexpr const char *MT = "luna.FileRef";
  AssetInput input;
};
struct Root {
  static constexpr const char *MT = "luna.Filesystem";
  StorageRoot storage;
  StartJob start;
};
struct StreamState {
  std::unique_ptr<file::FileStream> stream;
  bool busy = false; // Lua-thread only; one outstanding operation per stream.
};
struct Stream {
  static constexpr const char *MT = "luna.ReadStream";
  std::shared_ptr<StreamState> state;
  StartJob start;
};

std::string CheckString(lua_State *L, int index) {
  size_t size;
  const char *data = luaL_checklstring(L, index, &size);
  return {data, size};
}

void PushInfo(lua_State *L, const file::FileInfo &info) {
  lua_newtable(L);
  lua_pushlstring(L, info.path.data(), info.path.size());
  lua_setfield(L, -2, "path");
  lua_pushstring(
      L, info.kind == file::FileKind::kDirectory ? "directory" : "file");
  lua_setfield(L, -2, "kind");
  lua_pushnumber(L, static_cast<lua_Number>(info.size));
  lua_setfield(L, -2, "size");
}

enum class Operation { Read, Open, Stat, List, Write, Remove };
class FileJob final : public AsyncJob {
public:
  FileJob(Root root, Operation op) : root_(std::move(root)), op_(op) {}
  void Invoke(lua_State *L) override {
    path_ = CheckString(L, 2);
    if (op_ == Operation::Write)
      bytes_ = CheckBytes(L, 3);
  }
  void Run() override {
    switch (op_) {
    case Operation::Read:
      status_ = root_.storage.Read(path_, &bytes_);
      break;
    case Operation::Open:
      status_ = root_.storage.Open(path_, &stream_);
      break;
    case Operation::Stat:
      status_ = root_.storage.Stat(path_, &info_);
      break;
    case Operation::List:
      status_ = root_.storage.List(path_, &entries_);
      break;
    case Operation::Write:
      status_ = root_.storage.Write(path_, bytes_.bytes());
      break;
    case Operation::Remove:
      status_ = root_.storage.Remove(path_);
      break;
    }
  }
  int Finish(lua_State *L) override {
    switch (op_) {
    case Operation::Read:
      PushBlob(L, std::move(bytes_));
      break;
    case Operation::Open: {
      auto state = std::make_shared<StreamState>();
      state->stream = std::move(stream_);
      lua::New<Stream>(L, std::move(state), root_.start);
      break;
    }
    case Operation::Stat:
      PushInfo(L, info_);
      break;
    case Operation::List:
      lua_newtable(L);
      for (size_t i = 0; i < entries_.size(); ++i) {
        PushInfo(L, entries_[i]);
        lua_rawseti(L, -2, static_cast<int>(i + 1));
      }
      break;
    default:
      lua_pushboolean(L, true);
      break;
    }
    return 1;
  }

private:
  Root root_;
  Operation op_;
  std::string path_;
  file::MappedFile bytes_;
  std::unique_ptr<file::FileStream> stream_;
  file::FileInfo info_;
  std::vector<file::FileInfo> entries_;
};

enum class StreamOp { Read, Seek, Close };
class StreamJob final : public AsyncJob {
public:
  StreamJob(std::shared_ptr<StreamState> state, StreamOp op)
      : state_(std::move(state)), op_(op) {}
  ~StreamJob() override {
    if (claimed_)
      state_->busy = false;
  }
  void Invoke(lua_State *L) override {
    if (state_->busy)
      luaL_error(L, "stream already has an outstanding operation");
    if (op_ == StreamOp::Read) {
      const auto size = luaL_checknumber(L, 2);
      // Bound individual allocations. Large reads should be performed in
      // chunks.
      if (!(size >= 0 && size <= 64 * 1024 * 1024) || size != std::floor(size))
        luaL_argerror(L, 2, "expected byte count in [0, 64 MiB]");
      count_ = static_cast<size_t>(size);
    } else if (op_ == StreamOp::Seek) {
      const char *origins[] = {"set", "cur", "end", nullptr};
      int origin = luaL_checkoption(L, 2, "set", origins);
      origin_ = origin == 0 ? std::ios::beg
          : origin == 1     ? std::ios::cur
                            : std::ios::end;
      const auto offset = luaL_optnumber(L, 3, 0);
      if (!std::isfinite(offset) || offset != std::floor(offset) ||
          offset < -9007199254740991.0 || offset > 9007199254740991.0)
        luaL_argerror(L, 3, "expected exact integer offset");
      offset_ = static_cast<int64_t>(offset);
    }
    claimed_ = state_->busy = true;
  }
  void Run() override {
    if (op_ == StreamOp::Close) {
      state_->stream.reset();
      return;
    }
    if (!state_->stream) {
      status_ = file::FileStatus::Error(
          file::FileStatusCode::kIoError, "stream", "", "stream is closed");
      return;
    }
    if (op_ == StreamOp::Seek) {
      status_ = state_->stream->Seek(offset_, origin_);
      position_ = state_->stream->position();
    } else {
      bytes_.resize(count_);
      size_t read = 0;
      status_ = state_->stream->Read(bytes_, &read);
      bytes_.resize(read);
    }
  }
  int Finish(lua_State *L) override {
    if (op_ == StreamOp::Read)
      lua::New<Blob>(
          L, file::MappedFile::FromOwnedBuffer(std::move(bytes_), {}));
    else if (op_ == StreamOp::Seek)
      lua_pushnumber(L, static_cast<lua_Number>(position_));
    else
      lua_pushboolean(L, true);
    return 1;
  }

private:
  std::shared_ptr<StreamState> state_;
  StreamOp op_;
  bool claimed_ = false;
  size_t count_ = 0;
  int64_t offset_ = 0;
  uint64_t position_ = 0;
  std::ios::seekdir origin_ = std::ios::beg;
  std::vector<std::byte> bytes_;
};

} // namespace

file::MappedFile CheckBytes(lua_State *L, int index) {
  if (auto *blob = lua::Test<Blob>(L, index))
    return blob->data;
  size_t size;
  const char *data = luaL_checklstring(L, index, &size);
  std::vector<std::byte> bytes(size);
  if (size)
    std::memcpy(bytes.data(), data, size);
  return file::MappedFile::FromOwnedBuffer(std::move(bytes), {});
}

void PushBlob(lua_State *L, file::MappedFile bytes) {
  lua::New<Blob>(L, std::move(bytes));
}

void PushFileError(lua_State *L, const file::FileStatus &status) {
  static constexpr const char *codes[] = {"ok", "not_found", "invalid_path",
      "not_a_file", "is_directory", "not_a_directory", "permission_denied",
      "io_error", "format_error", "unsupported", "budget_exceeded"};
  lua_newtable(L);
  lua_pushstring(L, codes[static_cast<size_t>(status.code())]);
  lua_setfield(L, -2, "code");
  lua_pushstring(L, status.operation().c_str());
  lua_setfield(L, -2, "operation");
  lua_pushlstring(L, status.path().data(), status.path().size());
  lua_setfield(L, -2, "path");
  lua_pushstring(L, status.message().c_str());
  lua_setfield(L, -2, "message");
  lua_pushnumber(L, static_cast<lua_Number>(status.native_code()));
  lua_setfield(L, -2, "native_code");
}

AssetInput CheckAssetInput(lua_State *L, int index) {
  if (auto *ref = lua::Test<FileRef>(L, index))
    return ref->input;
  auto *blob = lua::Check<Blob>(L, index);
  return {nullptr, "", blob->data};
}

void Bind(lua_State *L, const GameStorage &storage, StartJob start) {
  lua::NewType<Blob>(L);
  lua_pushcfunction(L, [](lua_State *L) {
    auto &data = lua::Check<Blob>(L, 1)->data;
    lua_pushlstring(L,
        data.empty() ? "" : reinterpret_cast<const char *>(data.data()),
        data.size());
    return 1;
  });
  lua_setfield(L, -2, "string");
  lua_pushcfunction(L, [](lua_State *L) {
    lua_pushnumber(L, lua::Check<Blob>(L, 1)->data.size());
    return 1;
  });
  lua_setfield(L, -2, "size");
  lua_pop(L, 1);
  lua::NewType<FileRef>(L);
  lua_pop(L, 1);
  lua::NewType<Root>(L);
  for (auto [name, op] :
      {std::pair{"read", Operation::Read}, {"open", Operation::Open},
          {"stat", Operation::Stat}, {"list", Operation::List},
          {"write", Operation::Write}, {"remove", Operation::Remove}}) {
    lua::PushFunction(L, [op](lua_State *L) {
      auto *root = lua::Check<Root>(L, 1);
      return root->start(L, std::make_unique<FileJob>(*root, op));
    });
    lua_setfield(L, -2, name);
  }
  lua_pushcfunction(L, [](lua_State *L) {
    auto *root = lua::Check<Root>(L, 1);
    AssetInput input;
    auto status = root->storage.Ref(CheckString(L, 2), input);
    if (!status)
      return luaL_argerror(L, 2, status.message().c_str());
    lua::New<FileRef>(L, std::move(input));
    return 1;
  });
  lua_setfield(L, -2, "ref");
  lua_pop(L, 1);
  lua::NewType<Stream>(L);
  for (auto [name, op] : {std::pair{"read", StreamOp::Read},
           {"seek", StreamOp::Seek}, {"close", StreamOp::Close}}) {
    lua::PushFunction(L, [op](lua_State *L) {
      auto *stream = lua::Check<Stream>(L, 1);
      return stream->start(L, std::make_unique<StreamJob>(stream->state, op));
    });
    lua_setfield(L, -2, name);
  }
  lua_pop(L, 1);

  lua_newtable(L);
  lua::New<Root>(L, storage.Game(), start);
  lua_setfield(L, -2, "game");
  lua::New<Root>(L, storage.User(), start);
  lua_setfield(L, -2, "user");
  lua::New<Root>(L, storage.Cache(), start);
  lua_setfield(L, -2, "cache");
  lua_setfield(L, -2, "fs");

  lua_newtable(L);
  lua_pushcfunction(L, [](lua_State *L) {
    try {
      auto json = lua_json::Encode(L, 1);
      lua_pushlstring(L, json.data(), json.size());
      return 1;
    } catch (const std::exception &ex) {
      lua_pushnil(L);
      PushFileError(L,
          file::FileStatus::Error(file::FileStatusCode::kFormatError,
              "json.encode", "", ex.what()));
      return 2;
    }
  });
  lua_setfield(L, -2, "encode");
  lua_pushcfunction(L, [](lua_State *L) {
    std::string text;
    if (auto *blob = lua::Test<Blob>(L, 1)) {
      if (!blob->data.empty())
        text.assign(reinterpret_cast<const char *>(blob->data.data()),
            blob->data.size());
    } else
      text = CheckString(L, 1);
    try {
      lua_json::Decode(L, text);
      return 1;
    } catch (const std::exception &ex) {
      lua_pushnil(L);
      PushFileError(L,
          file::FileStatus::Error(file::FileStatusCode::kFormatError,
              "json.decode", "", ex.what()));
      return 2;
    }
  });
  lua_setfield(L, -2, "decode");
  lua_setfield(L, -2, "json");
}

void BindSearcher(lua_State *L, const GameStorage &storage) {
  lua_getglobal(L, "package");
  lua_getfield(L, -1, "loaders");
  // Preserve preload (including luna), replace host Lua/C searchers.
  lua::PushFunction(L, [game = storage.Game()](lua_State *L) {
    auto module = CheckString(L, 1);
    std::replace(module.begin(), module.end(), '.', '/');
    for (const auto &suffix : {std::string(".lua"), std::string("/init.lua")}) {
      file::MappedFile bytes;
      auto status = game.Read(module + suffix, &bytes);
      if (!status) {
        if (status.code() == file::FileStatusCode::kNotFound)
          continue;
        return luaL_error(L, "require: %s", status.message().c_str());
      }
      auto name = "@" + module + suffix;
      if (luaL_loadbuffer(L,
              bytes.empty() ? "" : reinterpret_cast<const char *>(bytes.data()),
              bytes.size(), name.c_str()) != 0)
        return lua_error(L);
      return 1;
    }
    lua_pushfstring(L, "\n\tno game module '%s'", module.c_str());
    return 1;
  });
  lua_rawseti(L, -2, 2);
  const int count = static_cast<int>(lua_objlen(L, -1));
  for (int i = 3; i <= count; ++i) {
    lua_pushnil(L);
    lua_rawseti(L, -2, i);
  }
  lua_pop(L, 2);
}
} // namespace luna::lua_fs
