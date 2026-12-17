#ifndef LUNA_CONTENT_GAME_MANIFEST_H
#define LUNA_CONTENT_GAME_MANIFEST_H

#include <string>
#include <string_view>
#include <vector>

namespace luna {

struct GameMount {
  enum class Type { Directory, Package };
  Type type = Type::Directory;
  std::string path;
  std::string prefix;
  int priority = 0;
};

struct GameManifest {
  std::string id;
  std::string entry = "main.lua";
  std::vector<GameMount> mounts;
};

GameManifest ParseGameManifest(std::string_view json);

} // namespace luna

#endif
