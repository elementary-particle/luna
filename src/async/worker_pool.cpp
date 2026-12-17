#include "async/worker_pool.h"

#include <stdexcept>

#include <fmt/format.h>
#include <tracy/Tracy.hpp>

namespace luna {

WorkerPool::~WorkerPool() { Shutdown(); }

void WorkerPool::Start(std::function<void()> on_worker_exit) {
  if (workers_.empty()) {
    shutting_down_ = false;
    for (int i = 0; i < WORKER_COUNT; ++i) {
      workers_.emplace_back([this, i, on_worker_exit] {
        WorkerMain(i);
        if (on_worker_exit)
          on_worker_exit();
      });
    }
  }
}

PromiseId WorkerPool::EnqueueJob(std::unique_ptr<AsyncJob> &&job) {
  const PromiseId id = next_promise_id_.fetch_add(1);

  {
    std::lock_guard<std::mutex> lock(jobs_mu_);
    if (shutting_down_) {
      throw std::runtime_error("worker pool is shutting down");
    }
    jobs_.push_back({id, std::move(job)});
  }
  jobs_cv_.notify_one();
  return id;
}

std::vector<CompletedJob> WorkerPool::DrainCompletions() {
  return completion_queue_.Drain();
}

void WorkerPool::Shutdown() {
  {
    std::lock_guard<std::mutex> lock(jobs_mu_);
    if (workers_.empty()) {
      shutting_down_ = true;
      return;
    }
    shutting_down_ = true;
  }

  jobs_cv_.notify_all();
  for (auto &worker : workers_) {
    worker.join();
  }
  workers_.clear();
}

void WorkerPool::WorkerMain(int i) {
  std::string thread_name(fmt::format("Worker {}", i));
#if defined(TRACY_ENABLE)
  tracy::SetThreadName(thread_name.c_str());
#endif
  while (true) {
    CompletedJob job;

    {
      std::unique_lock<std::mutex> lock(jobs_mu_);
      jobs_cv_.wait(lock,
          [&]() { return !jobs_.empty() || shutting_down_; });
      if (jobs_.empty()) {
        return;
      }
      job = std::move(jobs_.front());
      jobs_.pop_front();
    }
    try {
      job.second->Run();
    } catch (const std::exception &ex) {
      job.second->Fail(ex.what());
    } catch (...) {
      job.second->Fail("unexpected worker exception");
    }

    completion_queue_.Push(std::move(job));
    if (on_completion) on_completion();
  }
}

} // namespace luna
