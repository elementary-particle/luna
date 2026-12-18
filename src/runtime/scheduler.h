#ifndef LUNA_RUNTIME_SCHEDULER_H
#define LUNA_RUNTIME_SCHEDULER_H

#include <chrono>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

struct lua_State;

namespace luna {

class Scheduler {
  struct EventState;

public:
  using Event = std::shared_ptr<EventState>;
  using Seconds = std::chrono::duration<double>;

  void Init(lua_State *owner, std::function<void()> wake = {});
  void BindLua(lua_State *state);
  void Shutdown();

  static Event CreateEvent(std::function<bool()> ready = {});
  static void PushEvent(lua_State *state, const Event &event);
  void SignalEvent(const Event &event);
  bool HasWaiters(const Event &event) const;

  lua_State *Owner() const { return owner_; }
  bool IsTask(lua_State *thread) const;
  bool HasTasks() const { return !live_tasks_.empty(); }
  bool HasReadyTasks() const;
  std::optional<std::string> RunReady(
      const std::function<const char *()> &check_resume = {});
  void CancelAll();

  Seconds Now() const { return now_; }
  void AdvanceTime(Seconds elapsed) { now_ += elapsed; }
  void SignalExpiredTimers();
  std::optional<Seconds> NextDeadline() const;

private:
  struct Task;
  struct WaitLink {
    Task *task = nullptr;
    Event event;
    int index = 0; // 1-based Lua index for ready_index

    WaitLink *prev_task = nullptr;
    WaitLink *next_task = nullptr;
  };

  struct Task {
    Task(lua_State *owner, lua_State *thread, int ref)
        : co(thread), owner_(owner), co_ref_(ref) {}
    Task(const Task &) = delete;
    Task &operator=(const Task &) = delete;
    ~Task();

    void UnlinkAllEvents();

    lua_State *const co;
    std::vector<WaitLink> waits;
    int ready_index = 0;

  private:
    lua_State *const owner_;
    const int co_ref_;
  };

  struct TimerEntry {
    Seconds deadline;
    Event event;
  };

  lua_State *owner_ = nullptr;
  std::function<void()> wake_;
  mutable std::mutex mutex_;
  std::unordered_map<lua_State *, Task> live_tasks_;
  std::deque<Task *> ready_tasks_;
  std::vector<TimerEntry> timers_;
  Seconds now_{};

  static int L_Start(lua_State *L);
  static int L_MakeEvent(lua_State *L);
  static int L_Wait(lua_State *L);
  static int L_Now(lua_State *L);
  static int L_After(lua_State *L);
  static int L_EventSignal(lua_State *L);
};

} // namespace luna

#endif
