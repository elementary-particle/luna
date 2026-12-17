#include "runtime/display_clock.h"

#include <cmath>

namespace luna {

void DisplayClock::Subscribe(Seconds now, double interval) {
  if (deadline_)
    return;
  timing_.interval = interval;
  deadline_ = now + Seconds(interval);
}

bool DisplayClock::Poll(Seconds now, double interval) {
  if (!deadline_)
    return false;
  if (std::abs(interval - timing_.interval) > 0.000001) {
    timing_.interval = interval;
    deadline_ = now + Seconds(interval);
    return false;
  }
  if (now < *deadline_)
    return false;
  timing_.skipped =
      static_cast<uint64_t>(std::floor((now - *deadline_).count() / interval));
  *deadline_ += Seconds((timing_.skipped + 1) * interval);
  timing_.target = deadline_->count();
  timing_.observed = now.count();
  ++timing_.sequence;
  return true;
}

} // namespace luna
