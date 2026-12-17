#include "render/skia/swapchain_resize.h"
#include <stdexcept>

using luna::backend::skia::SwapchainResize;
static void Check(bool condition) {
  if (!condition) throw std::runtime_error("swapchain resize coalescing regression");
}

int main() {
  SwapchainResize resize;
  resize.Built(800, 600);
  // Duplicate SDL events and persistent SUBOPTIMAL do not rebuild matching sizes.
  for (uint64_t t = 0; t < 1000; ++t) resize.Request(800, 600, t);
  Check(!resize.Pending());

  // A short burst waits for quiet, including duplicate events after the last size.
  resize.Request(900, 600, 1000);
  resize.Request(1000, 650, 1020);
  resize.Request(1000, 650, 1060);
  Check(!resize.Ready(1094));
  Check(resize.Ready(1095));
  resize.Built(1000, 650);

  // A continuous one-second drag is bounded to four rebuilds, never starves,
  // and eventually applies the final requested size when dragging stops.
  int builds = 0;
  for (uint64_t t = 2000; t < 3000; t += 5) {
    resize.Request(1000 + int(t - 2000), 650, t);
    if (resize.Ready(t)) {
      ++builds;
      resize.Built(1000 + int(t - 2000), 650);
    }
  }
  Check(builds == 3);
  Check(resize.Ready(3070));
  resize.Built(1995, 650);

  // An out-of-date surface must rebuild even without a pixel-size change.
  resize.Request(1995, 650, 4000, true);
  resize.Request(1995, 650, 4050, true);
  Check(!resize.Ready(4074));
  Check(resize.Ready(4075));
  resize.Built(1995, 650);

  // Returning to the original size during a burst cancels redundant work.
  resize.Request(900, 700, 5000);
  resize.Request(1995, 650, 5020);
  Check(!resize.Pending());
}
