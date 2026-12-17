#include "runtime/display_clock.h"

#include <cassert>

int main() {
  using Seconds = luna::DisplayClock::Seconds;
  luna::DisplayClock clock;
  const auto &timing = clock.timing();
  constexpr double interval = 0.125;
  assert(!clock.Deadline());
  assert(!clock.Poll(Seconds(1), interval));
  assert(timing.sequence == 0 && timing.observed == 0 && timing.target == 0);

  clock.Subscribe(Seconds(1), interval);
  clock.Subscribe(Seconds(1.0625), interval);
  assert(clock.Deadline() == Seconds(1.125));
  assert(!clock.Poll(Seconds(1.0625), interval));
  assert(clock.Poll(Seconds(1.125), interval));
  assert(timing.sequence == 1 && timing.observed == 1.125);
  assert(timing.target == 1.25 && timing.skipped == 0);

  assert(clock.Poll(Seconds(1.6875), interval));
  assert(timing.sequence == 2 && timing.skipped == 3);
  assert(timing.target == 1.75 && timing.observed == 1.6875);
  assert(!clock.Poll(Seconds(1.6875), interval));

  constexpr double faster = interval / 2;
  assert(!clock.Poll(Seconds(1.75), faster));
  assert(timing.sequence == 2 && timing.interval == faster);
  assert(clock.Deadline() == Seconds(1.8125));
  assert(clock.Poll(Seconds(1.8125), faster));
  assert(timing.sequence == 3 && timing.skipped == 0);

  clock.Unsubscribe();
  assert(!clock.Deadline());
  assert(!clock.Poll(Seconds(120), faster));
  clock.Subscribe(Seconds(120), interval);
  assert(!clock.Poll(Seconds(120), interval));
  assert(clock.Poll(Seconds(120.125), interval));
  assert(timing.sequence == 4 && timing.skipped == 0);
}
