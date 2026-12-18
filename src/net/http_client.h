#ifndef LUNA_NET_HTTP_CLIENT_H
#define LUNA_NET_HTTP_CLIENT_H

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "fs/vfs.h"

namespace luna {

// Lua captures the input, the HTTP thread fills the result, then the main
// thread publishes it. Only the cancellation flag is accessed concurrently.
struct HttpRequest {
  uint64_t id = 0;
  std::string url;
  std::string method = "GET";
  std::vector<std::string> headers;
  std::optional<file::MappedFile> body;
  long timeout_ms = 15000;
  size_t max_bytes = 4 * 1024 * 1024;
  std::atomic<bool> cancelled = false;

  long status = 0;
  std::map<std::string, std::string> response_headers;
  std::vector<std::byte> response_body;
  const char *error = nullptr;
  const char *message = nullptr;
  int native_code = 0;

  void Fail(const char *code, const char *description, int native = 0) {
    error = code;
    message = description;
    native_code = native;
  }
};

class HttpClient {
public:
  using Request = std::shared_ptr<HttpRequest>;
  HttpClient();
  ~HttpClient();
  std::function<void()> on_completion;
  std::function<void()> on_thread_exit;
  // False means an immediate error is already stored in the request.
  bool Submit(const Request &request);
  void Cancel(HttpRequest &request);
  bool HasCompletions();
  std::vector<Request> Drain();
  void Shutdown();

private:
  struct State;
  std::unique_ptr<State> state_;
  size_t outstanding_ = 0;
  bool closed_ = false;
};

} // namespace luna

#endif
