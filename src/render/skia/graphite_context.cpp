#include "render/skia/renderer.h"

#include <functional>
#include <stdexcept>
#include <utility>

#include <fmt/format.h>
#include <skia/core/SkColorSpace.h>
#include <skia/core/SkImageInfo.h>
#include <skia/core/SkSurface.h>
#include <skia/gpu/MutableTextureState.h>
#include <skia/gpu/graphite/BackendSemaphore.h>
#include <skia/gpu/graphite/ContextOptions.h>
#include <skia/gpu/graphite/Recorder.h>
#include <skia/gpu/graphite/Surface.h>
#include <skia/gpu/graphite/vk/VulkanGraphiteContext.h>
#include <skia/gpu/vk/VulkanBackendContext.h>
#include <skia/gpu/vk/VulkanMutableTextureState.h>
#include <tracy/Tracy.hpp>

#include "log.h"
#include "render/skia/vma.h"

namespace luna::backend::skia {

namespace {
SkColorType ToSkColorType(vk::Format format) {
  switch (format) {
  case vk::Format::eB8G8R8A8Unorm:
    return kBGRA_8888_SkColorType;
  case vk::Format::eR8G8B8A8Unorm:
    return kRGBA_8888_SkColorType;
  default:
    return kUnknown_SkColorType;
  }
}

sk_sp<SkColorSpace> ToSkColorSpace(vk::ColorSpaceKHR color_space) {
  if (color_space == vk::ColorSpaceKHR::eSrgbNonlinear) {
    static sk_sp<SkColorSpace> srgb = SkColorSpace::MakeSRGB();
    return srgb;
  }
  return nullptr;
}

} // namespace

SkImageInfo SkiaRenderer::MakeSurfaceImageInfo(int width, int height) const {
  const auto &surface_format = device_caps_.surface_format;
  return SkImageInfo::Make(width, height, ToSkColorType(surface_format.format),
      kPremul_SkAlphaType, ToSkColorSpace(surface_format.colorSpace));
}

void SkiaRenderer::InitSkia() {
  skgpu::VulkanBackendContext vk_context;
  vk_context.fInstance = vk_instance_;
  vk_context.fPhysicalDevice = physical_device_;
  vk_context.fDevice = device_;
  vk_context.fQueue = graphics_queue_;
  vk_context.fGraphicsQueueIndex = device_caps_.queue_family_index;
  vk_context.fMaxAPIVersion = vulkan_api_version_;
  vk_context.fGetProc = [](const char *name, VkInstance instance,
                            VkDevice device) {
    PFN_vkVoidFunction p = nullptr;
    if (device != VK_NULL_HANDLE) {
      p = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr(device, name);
    }
    if (p == nullptr) {
      p = VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr(instance, name);
    }
    return p;
  };
  vk_context.fMemoryAllocator = MakeVulkanMemoryAllocator(vk_instance_,
      physical_device_, device_,
      VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
      VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr, vulkan_api_version_);

  skgpu::graphite::ContextOptions options = {};

  sk_context_ =
      skgpu::graphite::ContextFactory::MakeVulkan(vk_context, options);
  if (!sk_context_) {
    throw std::runtime_error("failed to create Skia Graphite Vulkan context");
  }
  sk_recorder_ = sk_context_->makeRecorder();
  if (!sk_recorder_) {
    throw std::runtime_error("failed to create Skia recorder");
  }

  log::Info("renderer", "Skia initialized");
}

void SkiaRenderer::FiniSkia() {
  sk_recorder_.reset();
  if (sk_context_) {
    sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
    if (device_) {
      device_.waitIdle();
    }
    sk_context_.reset();
  }
}

bool SkiaRenderer::FlushWork() {
  if (!sk_recorder_ || !sk_context_)
    return !fatal_error_;
  auto recording = sk_recorder_->snap();
  if (recording) {
    skgpu::graphite::InsertRecordingInfo info{};
    info.fRecording = recording.get();
    if (!sk_context_->insertRecording(info)) {
      SetFatalError("failed to submit offscreen recording");
      return false;
    }
    sk_context_->submit();
  }
  return true;
}

bool SkiaRenderer::SubmitFrame() {
  auto recording = sk_recorder_->snap();
  if (!recording) {
    SetFatalError("failed to snap Skia recording");
    return false;
  }

  vk::Image next_image = swapchain_images_[image_index_];
  SkSurfaceProps props{};
  sk_sp<SkSurface> surface = SkSurfaces::WrapBackendTexture(sk_recorder_.get(),
      skgpu::graphite::BackendTextures::MakeVulkan(
          {static_cast<int32_t>(surface_extent_.width),
              static_cast<int32_t>(surface_extent_.height)},
          texture_info_,
          static_cast<VkImageLayout>(vk::ImageLayout::eUndefined),
          vk::QueueFamilyIgnored, next_image, {}),
      nullptr, &props);

  if (!surface) {
    SetFatalError(fmt::format(
        "failed to wrap Skia backend texture image_index={} extent={}x{}",
        image_index_, surface_extent_.width, surface_extent_.height));
    return false;
  }

  skgpu::graphite::BackendSemaphore wait =
      skgpu::graphite::BackendSemaphores::MakeVulkan(
          BeginTracyFrame(frame_acquired_));
  skgpu::graphite::BackendSemaphore signal =
      skgpu::graphite::BackendSemaphores::MakeVulkan(
          rendered_sems_[image_index_]);

  skgpu::graphite::InsertRecordingInfo recording_info = {
      recording.get(),
      surface.get(),
  };

  skgpu::MutableTextureState present_state =
      skgpu::MutableTextureStates::MakeVulkan(
          static_cast<VkImageLayout>(vk::ImageLayout::ePresentSrcKHR),
          device_caps_.queue_family_index);
  recording_info.fTargetTextureState = &present_state;
  recording_info.fNumWaitSemaphores = 1;
  recording_info.fWaitSemaphores = &wait;
  recording_info.fNumSignalSemaphores = 1;
  recording_info.fSignalSemaphores = &signal;
  recording_info.fFinishedContext =
      new std::function([this, signaled_sems = std::move(signaled_sems_)]() {
        for (auto &sem : signaled_sems) {
          acquired_sems_.push_back(sem);
        }
      });
  recording_info.fFinishedProc = [](skgpu::graphite::GpuFinishedContext ctx,
                                     skgpu::CallbackResult) {
    auto *callback = reinterpret_cast<std::function<void()> *>(ctx);
    (*callback)();
    delete callback;
  };
  // Allow 1 frame in flight.
  {
    ZoneScopedN("WaitQueueIdle");
    sk_context_->submit(skgpu::graphite::SyncToCpu::kYes);
  }
  {
    ZoneScopedN("SubmitRender");
    sk_context_->insertRecording(recording_info);
    sk_context_->submit();
  }
  return true;
}

} // namespace luna::backend::skia
