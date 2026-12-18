#ifndef LUNA_CONTENT_LUA_FS_H
#define LUNA_CONTENT_LUA_FS_H

#include "async/job.h"
#include "content/asset_input.h"

#include <functional>
#include <memory>

namespace luna {

class GameStorage;

namespace lua_fs {

using StartJob = std::function<int(lua_State *, std::unique_ptr<AsyncJob>)>;

void Bind(lua_State *L, const GameStorage &storage, StartJob start);
void BindSearcher(lua_State *L, const GameStorage &storage);
AssetInput CheckAssetInput(lua_State *L, int index);
file::MappedFile CheckBytes(lua_State *L, int index);
void PushBlob(lua_State *L, file::MappedFile bytes);
void PushFileError(lua_State *L, const file::FileStatus &status);

} // namespace lua_fs
} // namespace luna

#endif
