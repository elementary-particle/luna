#ifndef LUNA_ASYNC_WORKER_POOL_H
#define LUNA_ASYNC_WORKER_POOL_H

#include "async/job.h"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <thread>
#include <utility>
#include <vector>

namespace luna {

using PromiseId = uint64_t;
using CompletedJob = std::pair<PromiseId, std::unique_ptr<AsyncJob>>;

class CompletionQueue {
public:
  void Push(CompletedJob &&c) {
    std::lock_guard<std::mutex> lock(mu_);
    q_.push_back(std::move(c));
  }

  bool Empty() {
    std::lock_guard<std::mutex> lock(mu_);
    return q_.empty();
  }

  std::vector<CompletedJob> Drain() {
    std::vector<CompletedJob> out;
    std::lock_guard<std::mutex> lock(mu_);
    out.assign(
        std::make_move_iterator(q_.begin()), std::make_move_iterator(q_.end()));
    q_.clear();
    return out;
  }

private:
  std::mutex mu_;
  std::vector<CompletedJob> q_;
};

class WorkerPool {
public:
  ~WorkerPool();

  // Set before starting workers; cleared only after Shutdown.
  std::function<void()> on_completion;
  void Start(std::function<void()> on_worker_exit = {});
  PromiseId ReserveId() { return next_promise_id_.fetch_add(1); }
  PromiseId EnqueueJob(std::unique_ptr<AsyncJob> &&job);
  std::vector<CompletedJob> DrainCompletions();
  void Shutdown();
  bool HasCompletions() { return !completion_queue_.Empty(); }

private:
  static constexpr int WORKER_COUNT = 2;

  std::atomic<PromiseId> next_promise_id_{1};
  CompletionQueue completion_queue_;

  std::mutex jobs_mu_;
  std::condition_variable_any jobs_cv_;
  std::deque<CompletedJob> jobs_;
  std::vector<std::thread> workers_;
  bool shutting_down_ = false;

  void WorkerMain(int i);
};

} // namespace luna

#endif
