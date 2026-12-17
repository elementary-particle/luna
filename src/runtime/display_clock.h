#ifndef LUNA_RUNTIME_DISPLAY_CLOCK_H
#define LUNA_RUNTIME_DISPLAY_CLOCK_H

#include <chrono>
#include <cstdint>
#include <optional>

namespace luna {

class DisplayClock {
public:
  using Seconds = std::chrono::duration<double>;

  struct Timing {
    double target = 0;
    double interval = 1.0 / 60.0;
    uint64_t sequence = 0;
    uint64_t skipped = 0;
    double observed = 0;
  };

  void Subscribe(Seconds now, double interval);
  void Unsubscribe() { deadline_.reset(); }
  bool Poll(Seconds now, double interval);
  std::optional<Seconds> Deadline() const { return deadline_; }
  const Timing &timing() const { return timing_; }

private:
  Timing timing_;
  std::optional<Seconds> deadline_;
};

} // namespace luna

#endif
