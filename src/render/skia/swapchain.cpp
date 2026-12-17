#include "render/skia/renderer.h"

#include <algorithm>
#include <limits>
#include <stdexcept>

#include <SDL3/SDL_vulkan.h>
#include <fmt/format.h>
#include <tracy/Tracy.hpp>

#include "log.h"

namespace luna::backend::skia {

void SkiaRenderer::CreateSurface() {
  VkSurfaceKHR surface = VK_NULL_HANDLE;
  if (!SDL_Vulkan_CreateSurface(
          window_->handle, vk_instance_, nullptr, &surface)) {
    throw std::runtime_error(
        fmt::format("SDL_Vulkan_CreateSurface failed: {}", SDL_GetError()));
  }
  surface_ = surface;
}

void SkiaRenderer::ReleasePresentation() {
  // Keep the device, recorder, and game-owned textures alive across suspension.
  // Drain recording callbacks before destroying the semaphores they recycle.
  if (sk_context_)
    sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
  if (device_)
    device_.waitIdle();
  DestroySwapchain();
  if (surface_) {
    SDL_Vulkan_DestroySurface(vk_instance_, surface_, nullptr);
    surface_ = vk::SurfaceKHR{};
  }
  frame_active_ = false;
}

void SkiaRenderer::CreateSwapchain() {
  // Get surface extent
  auto surface_caps = physical_device_.getSurfaceCapabilitiesKHR(surface_);
  bool fixed_extent =
      surface_caps.currentExtent.height != std::numeric_limits<uint32_t>::max();
#if defined(__ANDROID__)
  // Android may retain the natural-orientation currentExtent after rotation.
  // With identity preTransform, use SDL's oriented drawable size, matching our
  // canvas and input viewport. Android permits any extent within the limits.
  // https://docs.vulkan.org/spec/latest/chapters/VK_KHR_surface/wsi.html
  fixed_extent = false;
#endif
  if (fixed_extent) {
    surface_extent_ = surface_caps.currentExtent;
  } else {
    surface_extent_.width = std::clamp(
        static_cast<uint32_t>(window_->pixel_width),
        surface_caps.minImageExtent.width, surface_caps.maxImageExtent.width);
    surface_extent_.height = std::clamp(
        static_cast<uint32_t>(window_->pixel_height),
        surface_caps.minImageExtent.height, surface_caps.maxImageExtent.height);
  }

  // Create swapchain
  vk::SwapchainCreateInfoKHR swapchain_info;
  swapchain_info.surface = surface_;
  swapchain_info.minImageCount = surface_caps.minImageCount;
  swapchain_info.imageFormat = device_caps_.surface_format.format;
  swapchain_info.imageColorSpace = device_caps_.surface_format.colorSpace;
  swapchain_info.imageExtent = surface_extent_;
  swapchain_info.imageArrayLayers = 1;
  swapchain_info.imageUsage = surface_caps.supportedUsageFlags &
      (vk::ImageUsageFlagBits::eTransferSrc |
          vk::ImageUsageFlagBits::eTransferDst |
          vk::ImageUsageFlagBits::eInputAttachment |
          vk::ImageUsageFlagBits::eColorAttachment);
  swapchain_info.imageSharingMode = vk::SharingMode::eExclusive;

  // Canvas coordinates already follow SDL's current display orientation. Do
  // not claim pre-rotation: that would require rotating our drawing matrix and
  // keeping the swapchain extent in the display's natural orientation.
  if (!(surface_caps.supportedTransforms &
          vk::SurfaceTransformFlagBitsKHR::eIdentity)) {
    throw std::runtime_error(
        "Vulkan surface does not support unrotated presentation");
  }
  swapchain_info.preTransform = vk::SurfaceTransformFlagBitsKHR::eIdentity;
  for (auto alpha : {vk::CompositeAlphaFlagBitsKHR::eOpaque,
           vk::CompositeAlphaFlagBitsKHR::eInherit,
           vk::CompositeAlphaFlagBitsKHR::ePreMultiplied,
           vk::CompositeAlphaFlagBitsKHR::ePostMultiplied}) {
    if (surface_caps.supportedCompositeAlpha & alpha) {
      swapchain_info.compositeAlpha = alpha;
      break;
    }
  }
  swapchain_info.presentMode = device_caps_.present_mode;
  swapchain_info.clipped = true;

  swapchain_ = device_.createSwapchainKHR(swapchain_info);
  swapchain_images_ = device_.getSwapchainImagesKHR(swapchain_);
  image_count_ = swapchain_images_.size();
  log::Info("renderer", "created swapchain extent={}x{} images={}",
      surface_extent_.width, surface_extent_.height, image_count_);

  swapchain_image_views_.resize(image_count_);
  // Create swapchain image views
  for (uint32_t i = 0; i < swapchain_image_views_.size(); i++) {
    vk::ImageViewCreateInfo view_info{};
    view_info.image = swapchain_images_[i];
    view_info.viewType = vk::ImageViewType::e2D;
    view_info.format = device_caps_.surface_format.format;
    view_info.subresourceRange = {vk::ImageAspectFlagBits::eColor, 0, 1, 0, 1};
    swapchain_image_views_[i] = device_.createImageView(view_info);
  }

  // Create synchronization objects
  rendered_sems_.resize(image_count_);
  for (uint32_t i = 0; i < image_count_; i++) {
    acquired_sems_.push_back(device_.createSemaphore({}));
    rendered_sems_[i] = device_.createSemaphore({});
  }
  CreateTracySwapchainResources();

  texture_info_ = {
      static_cast<VkSampleCountFlagBits>(vk::SampleCountFlagBits::e1),
      skgpu::Mipmapped::kNo, 0,
      static_cast<VkFormat>(device_caps_.surface_format.format),
      static_cast<VkImageTiling>(vk::ImageTiling::eOptimal),
      static_cast<VkImageUsageFlags>(swapchain_info.imageUsage),
      static_cast<VkSharingMode>(vk::SharingMode::eExclusive),
      static_cast<VkImageAspectFlags>(vk::ImageAspectFlagBits::eColor), {}};
}

void SkiaRenderer::DestroySwapchain() {
  if (!device_ || !swapchain_) {
    surface_extent_ = vk::Extent2D{};
    return;
  }

  DestroyTracySwapchainResources();

  // Destroy synchronization objects
  for (uint32_t i = 0; i < image_count_; i++) {
    device_.destroySemaphore(rendered_sems_[i]);
    while (!acquired_sems_.empty()) {
      auto sem = acquired_sems_.front();
      acquired_sems_.pop_front();
      device_.destroySemaphore(sem);
    }
  }
  rendered_sems_.clear();

  // Destroy swapchain image views
  for (uint32_t i = 0; i < swapchain_images_.size(); i++) {
    device_.destroyImageView(swapchain_image_views_[i]);
  }
  swapchain_image_views_.clear();

  // Destroy swapchain
  swapchain_images_.clear();
  device_.destroySwapchainKHR(swapchain_);
  swapchain_ = vk::SwapchainKHR{};
  surface_extent_ = vk::Extent2D{};
  image_count_ = 0;
}

void SkiaRenderer::RecreateSwapchain() {
  if (sk_context_)
    sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
  if (device_) {
    device_.waitIdle();
  }
  DestroySwapchain();
  try {
    CreateSwapchain();
  } catch (const vk::SurfaceLostKHRError &) {
    // Android can withdraw the window between pumping events and rebuilding.
    surface_invalid_ = true;
    return;
  } catch (const std::exception &e) {
    SetFatalError(fmt::format("swapchain recreation failed: {}", e.what()));
    return;
  }
  swapchain_resize_.Built(window_->pixel_width, window_->pixel_height);
  swapchain_revision_ = window_->revision;
  log::Info("renderer", "recreated swapchain pixels={}x{}",
      window_->pixel_width, window_->pixel_height);
}

AcquireResult SkiaRenderer::AcquireSwapchainImage() {
  // Acquire before recording any drawing or asset work. OUT_OF_DATE can then
  // defer the entire frame without dropping uploads or exposing a stale canvas.
  if (acquired_sems_.empty()) {
    sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
  }
  if (acquired_sems_.empty()) {
    SetFatalError("no available Vulkan acquire semaphore");
    return AcquireResult::Failed;
  }
  frame_acquired_ = acquired_sems_.front();
  auto result = device_.acquireNextImageKHR(
      swapchain_, 1000000, frame_acquired_, {}, &image_index_);
  if (result == vk::Result::eErrorSurfaceLostKHR) {
    surface_invalid_ = true;
    return AcquireResult::Unavailable;
  }
  if (result == vk::Result::eErrorOutOfDateKHR) {
    swapchain_resize_.Request(
        window_->pixel_width, window_->pixel_height, SDL_GetTicks(), true);
    return AcquireResult::Unavailable;
  }
  if (result == vk::Result::eTimeout || result == vk::Result::eNotReady) {
    return AcquireResult::Unavailable;
  }
  if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR) {
    SetFatalError(
        fmt::format("acquireNextImageKHR failed: {}", vk::to_string(result)));
    return AcquireResult::Failed;
  }
  acquired_sems_.pop_front();
  signaled_sems_.push_back(frame_acquired_);
  // SUBOPTIMAL alone is still presentable. Actual SDL size changes and
  // OUT_OF_DATE request rebuilding; persistent driver hints must not loop.
  return AcquireResult::Ready;
}

bool SkiaRenderer::Present(vk::Semaphore present_wait) {
  vk::PresentInfoKHR present_info{{present_wait}, {swapchain_}, {image_index_}};
  const auto result = [&] {
    ZoneScopedN("QueuePresent");
    return graphics_queue_.presentKHR(&present_info);
  }();
  if (result == vk::Result::eErrorSurfaceLostKHR) {
    surface_invalid_ = true;
    return true;
  }
  if (result == vk::Result::eErrorOutOfDateKHR) {
    swapchain_resize_.Request(
        window_->pixel_width, window_->pixel_height, SDL_GetTicks(), true);
    return true;
  }
  if (result != vk::Result::eSuccess && result != vk::Result::eSuboptimalKHR) {
    SetFatalError(fmt::format("presentKHR failed for image_index={}: {}",
        image_index_, vk::to_string(result)));
    return false;
  }
  FrameMark;
  return true;
}

} // namespace luna::backend::skia
