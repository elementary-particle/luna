#ifndef LUNA_ASYNC_JOB_H
#define LUNA_ASYNC_JOB_H

#include "fs/vfs.h"

#include <string>
#include <utility>

struct lua_State;

namespace luna {

class AsyncJob {
protected:
  file::FileStatus status_;
  void DecodeError(std::string path, std::string message) {
    status_ = file::FileStatus::Error(file::FileStatusCode::kFormatError,
        "decode", std::move(path), std::move(message));
  }

public:
  virtual ~AsyncJob() = default;
  virtual void Invoke(lua_State *L) = 0;
  virtual void Run() = 0;
  virtual int Finish(lua_State *L) = 0;
  const file::FileStatus &GetError() const { return status_; }
  bool Rejected() const { return !status_; }
  void Fail(std::string message) {
    status_ = file::FileStatus::Error(
        file::FileStatusCode::kIoError, "job", "", std::move(message));
  }
};

}

#endif
