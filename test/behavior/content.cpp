#include "content/asset_input.h"
#include "content/game_manifest.h"
#include "content/game_storage.h"
#include "temp_directory.h"

#include <cassert>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string_view>

namespace {

void CheckManifest() {
  const auto defaults = luna::ParseGameManifest(R"({"id":"demo"})");
  assert(defaults.id == "demo" && defaults.entry == "main.lua");
  assert(defaults.mounts.empty());

  const auto manifest = luna::ParseGameManifest(R"({
    "id":"demo", "entry":"./src//start.lua", "mounts":[
      {"path":"./data"},
      {"path":"packs/art.luna","type":"package","prefix":"art/./","priority":-7}
    ]
  })");
  assert(manifest.entry == "src/start.lua" && manifest.mounts.size() == 2);
  const auto &directory = manifest.mounts.front();
  assert(directory.type == luna::GameMount::Type::Directory);
  assert(directory.path == "data" && directory.prefix.empty());
  assert(directory.priority == 0);
  const auto &package = manifest.mounts.back();
  assert(package.type == luna::GameMount::Type::Package);
  assert(package.path == "packs/art.luna" && package.prefix == "art");
  assert(package.priority == -7);

  for (const char *json :
      {"{", "false", "{}", R"({"id":42})", R"({"id":""})",
          R"({"id":"demo","entry":"../escape"})",
          R"({"id":"demo","entry":"a\u0000b"})", R"({"id":"demo","mounts":1})",
          R"({"id":"demo","mounts":[false]})",
          R"({"id":"demo","mounts":[{"path":"../escape"}]})",
          R"({"id":"demo","mounts":[{"path":"dir","type":"unknown"}]})",
          R"({"id":"demo","mounts":[{"path":"dir","prefix":"/abs"}]})",
          R"({"id":"demo","mounts":[{"path":"dir","priority":1.5}]})",
          R"({"id":"demo","mounts":[{"path":"dir","priority":"1"}]})",
          R"({"id":"demo","mounts":[{"path":"dir","priority":2147483648}]})"}) {
    try {
      luna::ParseGameManifest(json);
      assert(false);
    } catch (const std::runtime_error &) {
    }
  }
}

void CheckStorage() {
  luna::test::TempDirectory temp;
  const auto root = temp.path() / "game";
  const auto storage = (temp.path() / "storage").string();
  std::filesystem::create_directories(root / "data");
  std::filesystem::create_directory(root / "base");
  assert(luna::GameStorage(root.string(), storage).Entry() == "main.lua");
  std::ofstream(root / "game.json") << R"({"id":"demo","entry":"./start.lua",
    "mounts":[{"path":"base"},{"path":"data","priority":5}]})";
  std::ofstream(root / "start.lua") << "root";
  std::ofstream(root / "base/start.lua") << "base";
  std::ofstream(root / "data/start.lua") << "mounted";

  using luna::file::FileStatusCode;
  luna::AssetInput ref;
  {
    luna::GameStorage game(root.string(), storage);
    assert(game.Entry() == "start.lua");
    // An explicitly supplied storage directory is already game-specific.
    assert(std::filesystem::equivalent(
        game.UserRoot(), temp.path() / "storage/user"));
    assert(std::filesystem::is_directory(temp.path() / "storage/cache"));
    assert(game.Game().Write("start.lua", {}).code() ==
        FileStatusCode::kPermissionDenied);
    assert(
        game.Game().Remove("../escape").code() == FileStatusCode::kInvalidPath);
    assert(game.Game().Ref("../escape", ref).code() ==
        FileStatusCode::kInvalidPath);
    assert(game.Game().Ref("./start.lua", ref));
    assert(ref.path == "start.lua");
    assert(game.User().Write("empty", {}));
    luna::file::MappedFile empty;
    assert(game.User().Read("empty", &empty) && empty.empty());
    assert(
        game.Cache().Read("empty", &empty).code() == FileStatusCode::kNotFound);
    assert(game.User().Remove("empty"));
  }

  luna::file::MappedFile mapped;
  assert(ref.Map(&mapped));
  assert(std::string_view(reinterpret_cast<const char *>(mapped.data()),
             mapped.size()) == "mounted");

  for (const char *id : {".", "..", "a/b", "a\\b", "../other", "a:b"}) {
    try {
      luna::GameStorage invalid(root.string(), storage, id);
      assert(false && "game ID must be a single safe directory component");
    } catch (const std::invalid_argument &) {
    }
  }
}

} // namespace

int main() {
  CheckManifest();
  CheckStorage();
}
