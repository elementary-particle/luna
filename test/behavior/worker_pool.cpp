#include "async/worker_pool.h"

#include <atomic>
#include <cassert>
#include <stdexcept>
#include <thread>

namespace {
class Job final : public luna::AsyncJob {
public:
  Job(std::atomic<int> &count, bool fail) : count_(count), fail_(fail) {}
  void Invoke(lua_State *) override {}
  int Finish(lua_State *) override { return 0; }
  void Run() override {
    ++count_;
    if (fail_) throw std::runtime_error("expected job failure");
  }
private:
  std::atomic<int> &count_;
  bool fail_;
};
}

int main() {
  std::atomic<int> count{0};
  luna::WorkerPool pool;
  // Shutdown drains queued work and joins workers; exceptions become completions.
  const auto owner = std::this_thread::get_id();
  std::atomic<int> exits{0};
  pool.Start([&] {
    assert(std::this_thread::get_id() != owner);
    ++exits;
  });
  for (int i = 0; i < 64; ++i) {
    pool.EnqueueJob(std::make_unique<Job>(count, i == 0));
  }
  pool.Shutdown();
  assert(exits > 0);
  assert(count == 64);
  auto completed = pool.DrainCompletions();
  assert(completed.size() == 64);
  int failures = 0;
  for (const auto &job : completed) failures += job.second->Rejected();
  assert(failures == 1);
  bool rejected = false;
  try { pool.EnqueueJob(std::make_unique<Job>(count, false)); }
  catch (const std::runtime_error &) { rejected = true; }
  assert(rejected);
  // Waking idle workers and repeated shutdown/restart must not hang.
  pool.Shutdown();
  pool.Start();
  pool.Shutdown();
  pool.Start();
  pool.EnqueueJob(std::make_unique<Job>(count, false));
  pool.Shutdown();
  assert(count == 65);
  assert(pool.DrainCompletions().size() == 1);
}
