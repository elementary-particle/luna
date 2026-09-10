#ifndef LUNA_SKIA_SWAPCHAIN_RESIZE_H
#define LUNA_SKIA_SWAPCHAIN_RESIZE_H

#include <cstdint>

namespace luna::backend::skia {

// Coalesce a burst of resize events, but refresh periodically during a long drag.
// Time is monotonic milliseconds; duplicate size/suboptimal events do not extend
// the quiet period or force a rebuild of an already matching swapchain.
class SwapchainResize {
public:
  static constexpr uint64_t kQuietMs = 75;
  static constexpr uint64_t kMaxWaitMs = 250;

  void Built(int width, int height) {
    width_ = wanted_width_ = width;
    height_ = wanted_height_ = height;
    pending_ = false;
    forced_ = false;
  }

  void Request(int width, int height, uint64_t now, bool force = false) {
    if (!pending_) {
      if (!force && width == width_ && height == height_) return;
      pending_ = true;
      first_change_ = last_change_ = now;
    } else if (width != wanted_width_ || height != wanted_height_) {
      last_change_ = now;
    }
    wanted_width_ = width;
    wanted_height_ = height;
    forced_ |= force;
    if (!forced_ && width == width_ && height == height_) pending_ = false;
  }

  bool Pending() const { return pending_; }
  bool Ready(uint64_t now) const {
    return pending_ && (now - last_change_ >= kQuietMs ||
                          now - first_change_ >= kMaxWaitMs);
  }

private:
  int width_ = 0, height_ = 0, wanted_width_ = 0, wanted_height_ = 0;
  uint64_t first_change_ = 0, last_change_ = 0;
  bool pending_ = false, forced_ = false;
};

} // namespace luna::backend::skia
#endif
