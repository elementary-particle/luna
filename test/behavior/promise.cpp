#include "runtime/promise.h"
#include "scheduler_fixture.h"

#include <cassert>
#include <memory>
#include <stdexcept>

namespace {

class TestJob final : public luna::AsyncJob {
public:
  explicit TestJob(int &live) : live_(live) { ++live_; }
  ~TestJob() override { --live_; }

  void Invoke(lua_State *state) override {
    argument_ = luaL_checkinteger(state, 1);
  }

  void Run() override {
    if (argument_ < 0)
      DecodeError("test", "worker failure");
  }

  int Finish(lua_State *state) override {
    lua_newtable(state);
    if (argument_ == 0)
      throw std::runtime_error("finish failure");
    lua_pushnil(state);
    lua_pushinteger(state, argument_);
    return 3;
  }

private:
  int &live_;
  int argument_ = 0;
};

} // namespace

int main() {
  int live = 0;
  luna::WorkerPool workers;
  luna::test::SchedulerFixture fixture;
  luna::PromiseRegistry promises(fixture.scheduler, workers);
  auto *state = fixture.state;
  lua_getglobal(state, "luna");
  promises.BindLua(state);
  lua_pop(state, 1);
  lua::PushFunction(state, [&](lua_State *thread) {
    return promises.Submit(thread, std::make_unique<TestJob>(live));
  });
  lua_setglobal(state, "submit");

  workers.Start();
  fixture.Run("assert(not pcall(submit, false))");
  assert(live == 0);
  fixture.Run(R"(
    success, rejected, broken = submit(42), submit(-1), submit(0)
    consumers = 0
    local function consume()
      local result, middle, number = luna.await(success)
      assert(type(result) == "table" and middle == nil and number == 42)
      if first then assert(first == result) end
      first = result
      consumers = consumers + 1
    end
    luna.start(consume)
    luna.start(consume)
    luna.start(function()
      local value, err = luna.await(rejected)
      assert(value == nil and err.code == "format_error" and err.path == "test")
      local _, failure = luna.await(broken)
      assert(failure.code == "io_error" and failure.message == "finish failure")
    end)
  )");
  workers.Shutdown();
  fixture.RunReady();
  fixture.Run(R"(
    assert(not success:poll() and not pcall(success.result, success))
    assert(consumers == 0)
  )");
  assert(live == 3 && fixture.scheduler.HasTasks());

  lua_pushliteral(state, "sentinel");
  promises.Drain(state);
  assert(lua_gettop(state) == 1 && lua_isstring(state, -1));
  lua_pop(state, 1);
  assert(live == 0 && fixture.scheduler.HasReadyTasks());
  fixture.Run("assert(consumers == 0)");
  fixture.RunReady();
  assert(!fixture.scheduler.HasTasks());
  // External executors share IDs, completion events and result retention with
  // worker jobs. A cancellation request must reach the executor only once.
  int cancellations = 0;
  const auto id = promises.Create(state, [&] { ++cancellations; });
  lua_setglobal(state, "external");
  fixture.Run(R"(
    assert(external:cancel() and not external:cancel())
    assert(not external:poll())
    luna.start(function()
      local result, err = luna.await(external)
      assert(result == nil and err.code == "cancelled")
    end)
  )");
  fixture.RunReady();
  assert(cancellations == 1 && fixture.scheduler.HasTasks());
  lua_pushnil(state);
  lua_newtable(state);
  lua_pushliteral(state, "cancelled");
  lua_setfield(state, -2, "code");
  promises.Settle(state, id, 2, false);
  lua_pushliteral(state, "late completion");
  promises.Settle(state, id, 1, true);
  assert(lua_gettop(state) == 0);
  fixture.RunReady();
  assert(!fixture.scheduler.HasTasks());
  fixture.Run("assert(not external:cancel() and not select(2, external:poll()))");
  fixture.Run(R"(
    assert(consumers == 2)
    collectgarbage()
    assert(success:result() == first)
    local done, ok = success:poll()
    assert(done and ok)
    done, ok = rejected:poll()
    assert(done and not ok)
    local value, err = rejected:result()
    assert(value == nil and err.message == "worker failure")
    local weak = setmetatable({first}, {__mode = "v"})
    first = nil
    collectgarbage()
    assert(weak[1] == success:result())
    success = nil
    collectgarbage()
    collectgarbage()
    assert(weak[1] == nil)
  )");
  workers.Start();
  fixture.Run("unclaimed = submit(1)");
  workers.Shutdown();
  assert(live == 1 && workers.HasCompletions());
  promises.Shutdown();
  assert(live == 0 && !workers.HasCompletions());
  fixture.Run("assert(not pcall(submit, 1))");
  assert(live == 0);
}
