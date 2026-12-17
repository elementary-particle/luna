#include "scheduler_fixture.h"

#include <atomic>
#include <cassert>
#include <thread>

namespace {

using luna::Scheduler;
using luna::test::SchedulerFixture;
using Seconds = Scheduler::Seconds;

void CheckTimersAndOrder() {
  SchedulerFixture fixture;
  auto &scheduler = fixture.scheduler;
  fixture.Run(R"(
    assert(luna.now() == 0)
    assert(not pcall(luna.after, -1))
    assert(not pcall(luna.after, math.huge))
    assert(not pcall(luna.after, 0/0))
    order = ""
    luna.start(function()
      order = order .. "a"
      luna.start(function() order = order .. "c" end)
      local deadline, late = luna.after(3)
      assert(deadline == 3)
      assert(luna.wait(late) == 1 and luna.now() == 3)
      order = order .. "e"
    end)
    luna.start(function()
      order = order .. "b"
      local _, turn = luna.after(0)
      assert(luna.wait(turn) == 1)
      local deadline, early = luna.after(1.25)
      assert(deadline == 1.25)
      luna.wait(early)
      order = order .. "d"
    end)
  )");
  assert(scheduler.HasReadyTasks());
  fixture.RunReady();
  assert(scheduler.HasTasks() && !scheduler.HasReadyTasks());
  assert(scheduler.NextDeadline() == Seconds(0));
  scheduler.SignalExpiredTimers();
  fixture.RunReady();
  assert(scheduler.NextDeadline() == Seconds(1.25));
  scheduler.AdvanceTime(Seconds(1));
  scheduler.SignalExpiredTimers();
  assert(!scheduler.HasReadyTasks());
  fixture.Run("assert(order == 'abc')");
  scheduler.AdvanceTime(Seconds(0.25));
  scheduler.SignalExpiredTimers();
  fixture.RunReady();
  fixture.Run("assert(order == 'abcd')");
  assert(scheduler.NextDeadline() == Seconds(3));
  scheduler.AdvanceTime(Seconds(1.75));
  scheduler.SignalExpiredTimers();
  fixture.RunReady();
  fixture.Run("assert(order == 'abcde')");
  assert(!scheduler.HasTasks() && !scheduler.NextDeadline());
}

void CheckWaits() {
  std::atomic<int> wakes{0};
  SchedulerFixture fixture([&] { ++wakes; });
  auto &scheduler = fixture.scheduler;
  auto first = Scheduler::CreateEvent();
  auto second = Scheduler::CreateEvent();
  bool input_ready = true;
  fixture.Publish("first", first);
  fixture.Publish("second", second);
  fixture.Publish("input", Scheduler::CreateEvent([&] { return input_ready; }));
  fixture.Run(R"(
    assert(not pcall(luna.wait, first))
    resumed = 0
    luna.start(function()
      assert(not pcall(luna.wait))
      assert(not pcall(luna.wait, input, false))
      assert(luna.wait(first, input) == 2)
      local index = luna.wait(first, second, second)
      assert(index == 2 or index == 3)
      resumed = resumed + 1
    end)
    luna.start(function()
      assert(luna.wait(first, second) == 2)
      resumed = resumed + 1
    end)
  )");
  fixture.RunReady();
  assert(scheduler.HasWaiters(first) && scheduler.HasWaiters(second));
  input_ready = false;
  std::thread signal([&] { scheduler.SignalEvent(second); });
  signal.join();
  scheduler.SignalEvent(first);
  assert(wakes == 1 && scheduler.HasReadyTasks());
  assert(!scheduler.HasWaiters(first) && !scheduler.HasWaiters(second));
  fixture.Run("assert(resumed == 0)");
  fixture.RunReady();
  fixture.Run("assert(resumed == 2)");
  fixture.Run(R"(
    luna.start(function()
      assert(luna.wait(input, first) == 2)
      resumed = resumed + 1
    end)
  )");
  fixture.RunReady();
  assert(scheduler.HasWaiters(first));
  scheduler.SignalEvent(first);
  fixture.RunReady();
  fixture.Run("assert(resumed == 3)");
  assert(!scheduler.HasTasks());
}

void CheckFailureAndShutdown() {
  SchedulerFixture fixture;
  auto &scheduler = fixture.scheduler;
  auto event = Scheduler::CreateEvent();
  fixture.Publish("shared", event);
  fixture.Run(R"(
    ran = false
    luna.start(function()
      local _, pending = luna.after(60)
      luna.wait(shared, pending)
      ran = true
    end)
    luna.start(function() error("stop dispatch") end)
    luna.start(function() ran = true end)
  )");
  auto error = scheduler.RunReady();
  assert(error && error->find("stop dispatch") != std::string::npos);
  assert(!scheduler.HasTasks() && !scheduler.HasReadyTasks());
  assert(!scheduler.HasWaiters(event) && !scheduler.NextDeadline());
  scheduler.SignalEvent(event);
  fixture.RunReady();
  fixture.Run("assert(not ran)");
  scheduler.Shutdown();
  fixture.Run(R"(
    assert(not pcall(luna.start, function() end))
    assert(not pcall(luna.after, 0))
  )");
}

} // namespace

int main() {
  CheckTimersAndOrder();
  CheckWaits();
  CheckFailureAndShutdown();
}
