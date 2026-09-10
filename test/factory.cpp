#include "factory.h"

#include <atomic>
#include <cassert>
#include <stdexcept>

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
  luna::Factory factory;
  // Shutdown drains queued work and joins workers; exceptions become completions.
  factory.Start();
  for (int i = 0; i < 64; ++i) {
    factory.EnqueueJob(std::make_unique<Job>(count, i == 0));
  }
  factory.Shutdown();
  assert(count == 64);
  auto completed = factory.DrainCompletions();
  assert(completed.size() == 64);
  int failures = 0;
  for (const auto &job : completed) failures += job.second->Rejected();
  assert(failures == 1);
  bool rejected = false;
  try { factory.EnqueueJob(std::make_unique<Job>(count, false)); }
  catch (const std::runtime_error &) { rejected = true; }
  assert(rejected);
  // Waking idle workers and repeated shutdown/restart must not hang.
  factory.Shutdown();
  factory.Start();
  factory.Shutdown();
  factory.Start();
  factory.EnqueueJob(std::make_unique<Job>(count, false));
  factory.Shutdown();
  assert(count == 65);
  assert(factory.DrainCompletions().size() == 1);
}
