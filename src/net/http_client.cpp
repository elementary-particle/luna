#include "net/http_client.h"

#include <cstdlib>
#include <exception>
#include <mutex>
#include <new>
#include <string_view>
#include <thread>
#include <utility>

#include <curl/curl.h>
#ifndef _WIN32
#include <pthread.h>
#include <signal.h>
#endif
#ifdef __ANDROID__
#include "ca_bundle.h"
#endif

namespace luna {
namespace {

constexpr size_t kMaxRequests = 8;
constexpr size_t kMaxHeaderBytes = 64 * 1024;

struct CurlRuntime {
  CURLcode status = curl_global_init(CURL_GLOBAL_DEFAULT);
  ~CurlRuntime() {
    if (status == CURLE_OK)
      curl_global_cleanup();
  }
};

void SetError(HttpRequest &request, CURLcode code) {
  if (request.error || code == CURLE_OK)
    return;
  const char *name = "network_error";
  switch (code) {
  case CURLE_OPERATION_TIMEDOUT:
    name = "timeout";
    break;
  case CURLE_URL_MALFORMAT:
    name = "invalid_url";
    break;
  case CURLE_COULDNT_RESOLVE_HOST:
  case CURLE_COULDNT_RESOLVE_PROXY:
    name = "dns_error";
    break;
  case CURLE_COULDNT_CONNECT:
    name = "connect_error";
    break;
  case CURLE_SSL_CONNECT_ERROR:
  case CURLE_PEER_FAILED_VERIFICATION:
  case CURLE_SSL_CACERT_BADFILE:
  case CURLE_SSL_CERTPROBLEM:
    name = "tls_error";
    break;
  default:
    break;
  }
  request.Fail(name, curl_easy_strerror(code), code);
}

// Every easy handle and its borrowed buffers live on the network thread.
struct Transfer {
  HttpClient::Request request;
  CURL *easy = curl_easy_init();
  curl_slist *headers = nullptr;
  size_t header_bytes = 0;

  explicit Transfer(HttpClient::Request r) : request(std::move(r)) {}
  ~Transfer() {
    curl_easy_cleanup(easy);
    curl_slist_free_all(headers);
  }

  static size_t Write(
      char *ptr, size_t size, size_t count, void *data) noexcept {
    auto &r = *static_cast<Transfer *>(data)->request;
    const size_t bytes = size * count;
    if (bytes > r.max_bytes - r.response_body.size()) {
      r.Fail("budget_exceeded", "HTTP response exceeds max_bytes");
      return 0;
    }
    try {
      auto *begin = reinterpret_cast<std::byte *>(ptr);
      r.response_body.insert(r.response_body.end(), begin, begin + bytes);
      return bytes;
    } catch (...) {
      r.Fail("budget_exceeded", "Cannot allocate HTTP response");
      return 0;
    }
  }

  static size_t Header(
      char *ptr, size_t size, size_t count, void *data) noexcept {
    auto &transfer = *static_cast<Transfer *>(data);
    auto &r = *transfer.request;
    const size_t bytes = size * count;
    if (bytes > kMaxHeaderBytes - transfer.header_bytes) {
      r.Fail("budget_exceeded", "HTTP response headers exceed 64 KiB");
      return 0;
    }
    transfer.header_bytes += bytes;
    try {
      std::string_view line(ptr, bytes);
      if (line.starts_with("HTTP/")) {
        // Discard proxy and informational responses (e.g. 100 Continue).
        r.response_headers.clear();
      } else if (auto colon = line.find(':'); colon != line.npos) {
        std::string name(line.substr(0, colon));
        for (char &c : name)
          if (c >= 'A' && c <= 'Z')
            c += 'a' - 'A';
        line.remove_prefix(colon + 1);
        while (!line.empty() && (line.front() == ' ' || line.front() == '\t'))
          line.remove_prefix(1);
        auto last = line.find_last_not_of(" \t\r\n");
        r.response_headers[std::move(name)] = line.substr(0, last + 1);
      }
      return bytes;
    } catch (...) {
      r.Fail("budget_exceeded", "Cannot allocate HTTP headers");
      return 0;
    }
  }

  bool Configure() {
    auto &r = *request;
    if (!easy) {
      r.Fail("network_error", "Cannot initialize HTTP transfer");
      return false;
    }
    auto set = [&](CURLoption option, auto value) {
      if (!r.error)
        SetError(r, curl_easy_setopt(easy, option, value));
    };
    set(CURLOPT_URL, r.url.c_str());
    set(CURLOPT_PROTOCOLS_STR, "http,https");
    set(CURLOPT_FOLLOWLOCATION, 0L);
    set(CURLOPT_NOSIGNAL, 1L);
    set(CURLOPT_CONNECTTIMEOUT_MS, 5000L);
    set(CURLOPT_TIMEOUT_MS, r.timeout_ms);
    set(CURLOPT_SSL_VERIFYPEER, 1L);
    set(CURLOPT_SSL_VERIFYHOST, 2L);
#ifdef __ANDROID__
    curl_blob ca{
        const_cast<char *>(kCaBundle), sizeof(kCaBundle) - 1, CURL_BLOB_NOCOPY};
    set(CURLOPT_CAINFO_BLOB, &ca);
#elif defined(__linux__)
    // Honor a host-supplied trust bundle, otherwise use the distribution roots.
    if (const char *ca = std::getenv("SSL_CERT_FILE"); ca && *ca)
      set(CURLOPT_CAINFO, ca);
#endif
    set(CURLOPT_ACCEPT_ENCODING, "gzip");
    set(CURLOPT_WRITEFUNCTION, &Write);
    set(CURLOPT_WRITEDATA, this);
    set(CURLOPT_HEADERFUNCTION, &Header);
    set(CURLOPT_HEADERDATA, this);
    for (const auto &header : r.headers) {
      auto *list = curl_slist_append(headers, header.c_str());
      if (!list) {
        r.Fail("budget_exceeded", "Cannot allocate HTTP request headers");
        return false;
      }
      headers = list;
    }
    set(CURLOPT_HTTPHEADER, headers);
    if (r.method == "HEAD")
      set(CURLOPT_NOBODY, 1L);
    if (r.body || r.method == "POST") {
      const auto bytes =
          r.body ? r.body->bytes() : std::span<const std::byte>{};
      set(CURLOPT_POSTFIELDSIZE_LARGE, static_cast<curl_off_t>(bytes.size()));
      set(CURLOPT_POSTFIELDS,
          bytes.empty() ? "" : reinterpret_cast<const char *>(bytes.data()));
    }
    set(CURLOPT_CUSTOMREQUEST, r.method.c_str());
    return !r.error;
  }
};

} // namespace

struct HttpClient::State {
  CURLM *multi = curl_multi_init();
  std::mutex mutex;
  std::vector<Request> incoming, completed;
  bool failed = false; // protected by mutex
  std::atomic<bool> stopping = false;
  std::thread thread;
  std::vector<std::unique_ptr<Transfer>> active;
  std::function<void()> notify;

  ~State() {
    if (thread.joinable()) {
      stopping = true;
      curl_multi_wakeup(multi);
      thread.join();
    }
    if (multi)
      curl_multi_cleanup(multi);
  }

  void Complete(Request r) {
    {
      std::lock_guard lock(mutex);
      completed.push_back(std::move(r));
    }
    if (notify)
      notify();
  }

  void Start(Request r) {
    if (!r->cancelled) {
      std::unique_ptr<Transfer> transfer(new (std::nothrow) Transfer(r));
      if (!transfer) {
        r->Fail("budget_exceeded", "Cannot allocate HTTP transfer");
      } else if (transfer->Configure()) {
        auto code = curl_multi_add_handle(multi, transfer->easy);
        if (code == CURLM_OK) {
          active.push_back(std::move(transfer));
          return;
        }
        r->Fail("network_error", curl_multi_strerror(code));
      }
    }
    Complete(std::move(r));
  }

  void Finish(size_t index, CURLcode code) {
    auto &transfer = *active[index];
    auto r = transfer.request;
    SetError(*r, code);
    curl_easy_getinfo(transfer.easy, CURLINFO_RESPONSE_CODE, &r->status);
    curl_multi_remove_handle(multi, transfer.easy);
    active.erase(active.begin() + index);
    Complete(std::move(r));
  }

  void Run() {
#ifndef _WIN32
    // CURLOPT_NOSIGNAL avoids process-wide signal handlers. Keep broken-pipe
    // signals from a disconnected TLS peer confined to this thread.
    sigset_t signals;
    sigemptyset(&signals);
    sigaddset(&signals, SIGPIPE);
    pthread_sigmask(SIG_BLOCK, &signals, nullptr);
#endif
    while (!stopping) {
      std::vector<Request> pending;
      {
        std::lock_guard lock(mutex);
        incoming.swap(pending);
      }
      for (size_t i = active.size(); i-- > 0;)
        if (active[i]->request->cancelled)
          Finish(i, CURLE_ABORTED_BY_CALLBACK);
      for (auto &r : pending)
        Start(std::move(r));

      int running = 0;
      CURLMcode code = curl_multi_perform(multi, &running);
      int left = 0;
      while (auto *msg = curl_multi_info_read(multi, &left)) {
        if (msg->msg != CURLMSG_DONE)
          continue;
        for (size_t i = 0; i < active.size(); ++i) {
          if (active[i]->easy == msg->easy_handle) {
            Finish(i, msg->data.result);
            break;
          }
        }
      }
      if (code == CURLM_OK && !stopping)
        code = curl_multi_poll(multi, nullptr, 0, 60000, nullptr);
      if (code != CURLM_OK) {
        // A multi error leaves the handle unusable. Close admission under
        // the queue lock so no racing submission is stranded on thread exit.
        {
          std::lock_guard lock(mutex);
          failed = true;
          pending.clear();
          incoming.swap(pending);
        }
        for (auto &r : pending) {
          r->Fail("network_error", curl_multi_strerror(code));
          Complete(std::move(r));
        }
        while (!active.empty()) {
          active.back()->request->Fail(
              "network_error", curl_multi_strerror(code));
          Finish(active.size() - 1, CURLE_FAILED_INIT);
        }
        return;
      }
    }
    for (auto &transfer : active)
      curl_multi_remove_handle(multi, transfer->easy);
    active.clear();
  }
};

HttpClient::HttpClient() = default;
HttpClient::~HttpClient() = default;

bool HttpClient::Submit(const Request &request) {
  if (closed_) {
    request->Fail("network_error", "HTTP client is shutting down");
    return false;
  }
  if (outstanding_ >= kMaxRequests) {
    request->Fail("budget_exceeded", "Too many outstanding HTTP requests");
    return false;
  }
  try {
    if (!state_) {
      static CurlRuntime runtime;
      auto *info = curl_version_info(CURLVERSION_NOW);
      if (runtime.status != CURLE_OK || !info ||
          !(info->features & CURL_VERSION_ASYNCHDNS) ||
          !(info->features & CURL_VERSION_SSL) ||
          !(info->features & CURL_VERSION_LIBZ)) {
        request->Fail("unsupported",
            "HTTP requires libcurl with asynchronous DNS, TLS and zlib");
        return false;
      }
      auto state = std::make_unique<State>();
      if (!state->multi) {
        request->Fail("network_error", "Cannot initialize libcurl multi");
        return false;
      }
      state->notify = on_completion;
      state->active.reserve(kMaxRequests);
      state->completed.reserve(kMaxRequests);
      state->thread = std::thread([s = state.get(), exit = on_thread_exit] {
        s->Run();
        if (exit)
          exit();
      });
      state_ = std::move(state);
    }
    {
      std::lock_guard lock(state_->mutex);
      if (state_->failed) {
        request->Fail("network_error", "HTTP client stopped");
        return false;
      }
      state_->incoming.push_back(request);
    }
    ++outstanding_;
    curl_multi_wakeup(state_->multi);
    return true;
  } catch (const std::exception &) {
    request->Fail("network_error", "Cannot start HTTP request");
    return false;
  }
}

void HttpClient::Cancel(HttpRequest &request) {
  request.cancelled = true;
  if (state_)
    curl_multi_wakeup(state_->multi);
}

bool HttpClient::HasCompletions() {
  if (!state_)
    return false;
  std::lock_guard lock(state_->mutex);
  return !state_->completed.empty();
}

std::vector<HttpClient::Request> HttpClient::Drain() {
  std::vector<Request> ready;
  if (state_) {
    std::lock_guard lock(state_->mutex);
    // Keep the bounded queue's reserved storage on the network thread.
    ready.assign(state_->completed.begin(), state_->completed.end());
    state_->completed.clear();
    outstanding_ -= ready.size();
  }
  return ready;
}

void HttpClient::Shutdown() {
  closed_ = true;
  state_.reset();
}

} // namespace luna
