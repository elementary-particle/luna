#include "content/game_storage.h"
#include "content/lua_fs.h"
#include "fs/native_file_source.h"
#include "fs/package_file_source.h"
#include "lua/util.h"
#include "temp_directory.h"

#include <array>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {
void Require(bool condition, const std::string &message) {
  if (!condition)
    throw std::runtime_error(message);
}
void Run(lua_State *L, const char *script) {
  if (luaL_dostring(L, script) == LUA_OK)
    return;
  // assert(fs:...) can propagate a structured file error instead of a string.
  if (lua_istable(L, -1)) {
    const int error = lua_gettop(L);
    for (const char *key : {"operation", "path", "message", "native_code"})
      lua_getfield(L, error, key);
    lua_pushfstring(L, "%s(%s) failed with %s (native error %d)",
        lua_tostring(L, -4), lua_tostring(L, -3), lua_tostring(L, -2),
        static_cast<int>(lua_tointeger(L, -1)));
  }
  const char *message = lua_tostring(L, -1);
  throw std::runtime_error(message ? message : "unexpected Lua error");
}
void CheckFilesystem() {
  luna::test::TempDirectory temp;
  auto *L = luaL_newstate();
  luaL_openlibs(L);
  luna::GameStorage storage(
      temp.path().string(), (temp.path() / "storage").string());
  lua_newtable(L);
  // Inline executor isolates storage/serialization semantics. Real futures,
  // concurrency and await are exercised separately by the engine integration
  // suite.
  luna::lua_fs::Bind(
      L, storage, [](lua_State *L, std::unique_ptr<luna::AsyncJob> job) {
        job->Invoke(L);
        job->Run();
        if (job->Rejected()) {
          lua_pushnil(L);
          luna::lua_fs::PushFileError(L, job->GetError());
          return 2;
        }
        return job->Finish(L);
      });
  lua_setglobal(L, "luna");
  Run(L, R"(
    assert(luna.save == nil)
    local fs, json = luna.fs.user, luna.json
    assert(fs:write('nested/a', 'hello'))
    local old = assert(fs:read('nested/a'))
    assert(old:size() == 5 and old:string() == 'hello')
    assert(fs:write('nested/a', 'replacement'))
    assert(old:string() == 'hello') -- replacement cannot mutate live mappings
    assert(fs:read('nested/a'):string() == 'replacement')
    assert(fs:write('copy', old))
    assert(fs:read('copy'):string() == 'hello')
    assert(fs:write('empty', ''))
    assert(fs:read('empty'):size() == 0)
    assert(fs:stat('nested').kind == 'directory')
    assert(fs:stat('copy').size == 5)
    assert(#fs:list('nested') == 1)
    local stream = assert(fs:open('copy'))
    assert(stream:read(2):string() == 'he')
    assert(stream:seek('end', -1) == 4)
    assert(stream:read(20):string() == 'o')
    assert(stream:read(20):size() == 0)
    assert(stream:close())
    assert(stream:close())
    local value, err = stream:read(1)
    assert(value == nil and err.code == 'io_error')
    local data = assert(json.encode({n=3, ok=true}))
    assert(fs:write('data.json', data))
    local decoded = assert(json.decode(assert(fs:read('data.json'))))
    assert(decoded.n == 3 and decoded.ok)
    value, err = json.decode('{bad')
    assert(value == nil and err.code == 'format_error')
    for _, path in ipairs({'../escape', '/absolute', 'bad' .. string.char(0) .. 'name'}) do
      value, err = fs:write(path, 'bad')
      assert(value == nil and err.code == 'invalid_path')
      value, err = fs:read(path)
      assert(value == nil and err.code == 'invalid_path')
      value, err = fs:remove(path)
      assert(value == nil and err.code == 'invalid_path')
    end
    value, err = luna.fs.game:write('no', 'bad')
    assert(value == nil and err.code == 'permission_denied')
    value, err = luna.fs.game:remove('copy')
    assert(value == nil and err.code == 'permission_denied')
    value, err = fs:read('missing')
    assert(value == nil and err.code == 'not_found')
    local retained = assert(fs:read('copy'))
    local reader = assert(fs:open('copy'))
    assert(fs:remove('copy'))
    value, err = fs:read('copy')
    assert(value == nil and err.code == 'not_found')
    assert(fs:write('copy', 'new'))
    assert(fs:read('copy'):string() == 'new')
    assert(retained:string() == 'hello')
    assert(reader:read(5):string() == 'hello')
    assert(reader:close())
    value, err = fs:remove('nested') -- never recursive
    assert(value == nil and err)
    assert(luna.fs.cache:write('only-cache', 'disposable'))
    assert(fs:read('only-cache') == nil)
  )");

  auto outside = temp.path() / "outside";
  std::filesystem::create_directory(outside);
  std::ofstream(outside / "data") << "original";
  std::error_code ec;
  std::filesystem::create_directory_symlink(
      outside, std::filesystem::path(storage.UserRoot()) / "link", ec);
#if defined(_WIN32)
  Require(!ec || ec == std::errc::permission_denied || ec.value() == 1314,
      "symlink privilege");
#else
  Require(!ec, "create symlink");
#endif
  if (!ec) {
    std::filesystem::create_symlink(outside / "data",
        std::filesystem::path(storage.UserRoot()) / "file-link", ec);
    Require(!ec, "create file symlink");
    Run(L, R"(
      local fs = luna.fs.user
      assert(fs:write('link/data', 'bad') == nil)
      assert(fs:read('link/data') == nil)
      assert(fs:remove('link/data') == nil)
      assert(fs:write('file-link', 'bad') == nil)
      assert(fs:read('file-link') == nil)
      assert(fs:remove('file-link') == nil)
    )");
    std::string value;
    std::ifstream(outside / "data") >> value;
    Require(value == "original", "outside target unchanged");
  }
  Run(L, R"(
    local fs = luna.fs.user
    assert(fs:write("asset", "old"))
    local ref, blob = fs:ref("asset"), assert(fs:read("asset"))
    assert(fs:write("asset", "new"))
    return ref, blob
  )");
  auto ref = luna::lua_fs::CheckAssetInput(L, -2);
  auto blob = luna::lua_fs::CheckAssetInput(L, -1);
  lua_close(L);

  luna::file::MappedFile bytes;
  Require(bool(ref.Map(&bytes)) && bytes.size() == 3 &&
          std::string_view(reinterpret_cast<const char *>(bytes.data()),
              bytes.size()) == "new",
      "file reference resolves after Lua closes");
  std::unique_ptr<luna::file::FileStream> stream;
  Require(bool(blob.Open(&stream)), "blob opens after Lua closes");
  std::array<std::byte, 3> buffer;
  size_t count = 0;
  Require(bool(stream->Read(buffer, &count)) && count == buffer.size() &&
          std::string_view(
              reinterpret_cast<const char *>(buffer.data()), count) == "old" &&
          stream->eof(),
      "blob retains the original contents");
}
void CheckPackageStartup() {
  luna::test::TempDirectory temp;
  auto input = temp.path() / "input";
  auto ship = temp.path() / "ship";
  std::filesystem::create_directory(input);
  std::filesystem::create_directory(ship);
  std::ofstream(input / "game.json")
      << R"({"id":"archive-test","entry":"main.lua"})";
  std::ofstream(input / "main.lua") << "return {value=42}";
  std::shared_ptr<luna::file::FileSource> source;
  Require(bool(luna::file::OpenNativeFileSource(input.string(), {}, &source)),
      "input source");
  auto pack = [&](const char *name, std::vector<std::string> paths) {
    std::ofstream out(ship / name, std::ios::binary);
    Require(bool(luna::file::WritePackage(out, *source, std::move(paths))),
        "write package");
  };
  pack("game.luna", {"game.json", "main.lua"});
  pack("scripts.luna", {"main.lua"});
  pack("extra.luna", {"main.lua"});
  auto check = [&](const std::filesystem::path &root, bool multi) {
    luna::GameStorage storage(
        root.string(), (temp.path() / "storage").string());
    Require(storage.Entry() == "main.lua", "package manifest entry");
    luna::file::MappedFile file;
    Require(bool(storage.files().MapFile("main.lua", &file)),
        "package entry accessible");
    if (multi)
      Require(bool(storage.files().MapFile("extra/main.lua", &file)),
          "second archive prefix");
    auto *L = luaL_newstate();
    luaL_openlibs(L);
    luna::lua_fs::BindSearcher(L, storage);
    Run(L, "assert(require('main').value == 42)");
    lua_close(L);
  };
  check(ship / "game.luna", false);
  std::ofstream(ship / "game.json") << R"({"id":"archive-test","mounts":[
    {"type":"package","path":"scripts.luna"},
    {"type":"package","path":"extra.luna","prefix":"extra"}]})";
  check(ship, true);
  std::ofstream(input / "game.json") << R"({"id":"archive-test","mounts":[
    {"type":"package","path":"extra.luna","prefix":"extra"}]})";
  pack("launch.luna", {"game.json", "main.lua"});
  check(ship / "launch.luna", true);
  {
    luna::GameStorage storage(
        (ship / "launch.luna").string(), (temp.path() / "storage").string());
    luna::file::FileInfo info;
    Require(storage.files().Stat("extra.luna", &info).code() ==
            luna::file::FileStatusCode::kNotFound,
        "companion lookup does not expose the host directory");
  }
  std::filesystem::remove(ship / "extra.luna");
  bool rejected = false;
  try {
    luna::GameStorage storage(
        ship.string(), (temp.path() / "storage").string());
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  Require(rejected, "missing declared archive fails startup");
  rejected = false;
  try {
    luna::GameStorage storage(
        (ship / "launch.luna").string(), (temp.path() / "storage").string());
  } catch (const std::runtime_error &) {
    rejected = true;
  }
  Require(rejected, "missing companion archive fails startup");
}
} // namespace
int main() {
  try {
    CheckFilesystem();
    CheckPackageStartup();
  } catch (const std::exception &error) {
    std::fprintf(stderr, "Filesystem test failed: %s\n", error.what());
    return 1;
  }
}
