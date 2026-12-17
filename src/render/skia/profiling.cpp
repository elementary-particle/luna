#include "render/skia/renderer.h"

#include <cstring>
#include <exception>

#include <tracy/Tracy.hpp>
#include <tracy/TracyVulkan.hpp>

#include "log.h"

namespace luna::backend::skia {

namespace {
#if defined(TRACY_ENABLE)
static constexpr tracy::SourceLocationData kSkiaGpuFrameSource = {
    "Skia GPU Frame", "SkiaRenderer::EndFrame", __FILE__, __LINE__, 0};

void EmitTracyGpuZoneBegin(TracyVkCtx ctx,
    const tracy::SourceLocationData *source_location, uint16_t query_id) {
  auto *item = tracy::Profiler::QueueSerial();
  tracy::MemWrite(&item->hdr.type, tracy::QueueType::GpuZoneBeginSerial);
  tracy::MemWrite(&item->gpuZoneBegin.cpuTime, tracy::Profiler::GetTime());
  tracy::MemWrite(
      &item->gpuZoneBegin.srcloc, reinterpret_cast<uint64_t>(source_location));
  tracy::MemWrite(&item->gpuZoneBegin.thread, tracy::GetThreadHandle());
  tracy::MemWrite(&item->gpuZoneBegin.queryId, query_id);
  tracy::MemWrite(&item->gpuZoneBegin.context, ctx->GetId());
  tracy::Profiler::QueueSerialFinish();
}

void EmitTracyGpuZoneEnd(TracyVkCtx ctx, uint16_t query_id) {
  auto *item = tracy::Profiler::QueueSerial();
  tracy::MemWrite(&item->hdr.type, tracy::QueueType::GpuZoneEndSerial);
  tracy::MemWrite(&item->gpuZoneEnd.cpuTime, tracy::Profiler::GetTime());
  tracy::MemWrite(&item->gpuZoneEnd.thread, tracy::GetThreadHandle());
  tracy::MemWrite(&item->gpuZoneEnd.queryId, query_id);
  tracy::MemWrite(&item->gpuZoneEnd.context, ctx->GetId());
  tracy::Profiler::QueueSerialFinish();
}
#endif
} // namespace

void SkiaRenderer::InitTracyVulkan(bool calibrated_timestamps) {
  tracy_vk_ready_ = false;
  tracy_vk_calibrated_ = false;
  tracy_vk_ctx_ = nullptr;

#if defined(TRACY_ENABLE)
  ZoneScopedN("InitTracyVulkan");
  try {
    vk::CommandPoolCreateInfo pool_info{
        vk::CommandPoolCreateFlagBits::eResetCommandBuffer,
        device_caps_.queue_family_index};
    tracy_command_pool_ = device_.createCommandPool(pool_info);

    vk::CommandBufferAllocateInfo alloc_info{
        tracy_command_pool_, vk::CommandBufferLevel::ePrimary, 1};
    tracy_context_command_buffer_ =
        device_.allocateCommandBuffers(alloc_info).front();

    if (calibrated_timestamps) {
      tracy_vk_ctx_ = TracyVkContextCalibrated(vk_instance_, physical_device_,
          device_, graphics_queue_, tracy_context_command_buffer_,
          VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
          VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
      tracy_vk_calibrated_ = true;
    } else {
      tracy_vk_ctx_ = TracyVkContext(vk_instance_, physical_device_, device_,
          graphics_queue_, tracy_context_command_buffer_,
          VULKAN_HPP_DEFAULT_DISPATCHER.vkGetInstanceProcAddr,
          VULKAN_HPP_DEFAULT_DISPATCHER.vkGetDeviceProcAddr);
    }

    TracyVkContextName(static_cast<TracyVkCtx>(tracy_vk_ctx_), "Skia Vulkan",
        static_cast<uint16_t>(std::strlen("Skia Vulkan")));
    tracy_vk_ready_ = true;
    log::Info("renderer", "Tracy Vulkan GPU profiling initialized{}",
        tracy_vk_calibrated_ ? " with calibrated timestamps" : "");
  } catch (const std::exception &e) {
    log::Warn("renderer", "Tracy Vulkan GPU profiling disabled: {}", e.what());
    FiniTracyVulkan();
  }
#else
  (void)calibrated_timestamps;
#endif
}

void SkiaRenderer::FiniTracyVulkan() {
  DestroyTracySwapchainResources();

  if (device_ && tracy_context_command_buffer_) {
    device_.freeCommandBuffers(
        tracy_command_pool_, {tracy_context_command_buffer_});
    tracy_context_command_buffer_ = vk::CommandBuffer{};
  }

  if (tracy_vk_ctx_) {
    TracyVkDestroy(static_cast<TracyVkCtx>(tracy_vk_ctx_));
    tracy_vk_ctx_ = nullptr;
  }

  if (device_ && tracy_command_pool_) {
    device_.destroyCommandPool(tracy_command_pool_);
    tracy_command_pool_ = vk::CommandPool{};
  }

  tracy_vk_ready_ = false;
  tracy_vk_calibrated_ = false;
}

void SkiaRenderer::CreateTracySwapchainResources() {
  if (!tracy_vk_ready_ || !tracy_command_pool_ || image_count_ == 0) {
    return;
  }

  tracy_begin_sems_.resize(image_count_);
  tracy_end_sems_.resize(image_count_);
  for (uint32_t i = 0; i < image_count_; ++i) {
    tracy_begin_sems_[i] = device_.createSemaphore({});
    tracy_end_sems_[i] = device_.createSemaphore({});
  }

  vk::CommandBufferAllocateInfo alloc_info{
      tracy_command_pool_, vk::CommandBufferLevel::ePrimary, image_count_ * 3};
  auto command_buffers = device_.allocateCommandBuffers(alloc_info);
  tracy_collect_command_buffers_.assign(
      command_buffers.begin(), command_buffers.begin() + image_count_);
  tracy_begin_command_buffers_.assign(command_buffers.begin() + image_count_,
      command_buffers.begin() + image_count_ * 2);
  tracy_end_command_buffers_.assign(
      command_buffers.begin() + image_count_ * 2, command_buffers.end());
}

void SkiaRenderer::DestroyTracySwapchainResources() {
  if (!device_) {
    tracy_collect_command_buffers_.clear();
    tracy_begin_command_buffers_.clear();
    tracy_end_command_buffers_.clear();
    tracy_begin_sems_.clear();
    tracy_end_sems_.clear();
    return;
  }

  std::vector<vk::CommandBuffer> command_buffers;
  command_buffers.reserve(tracy_collect_command_buffers_.size() +
      tracy_begin_command_buffers_.size() + tracy_end_command_buffers_.size());
  command_buffers.insert(command_buffers.end(),
      tracy_collect_command_buffers_.begin(),
      tracy_collect_command_buffers_.end());
  command_buffers.insert(command_buffers.end(),
      tracy_begin_command_buffers_.begin(), tracy_begin_command_buffers_.end());
  command_buffers.insert(command_buffers.end(),
      tracy_end_command_buffers_.begin(), tracy_end_command_buffers_.end());
  if (!command_buffers.empty() && tracy_command_pool_) {
    device_.freeCommandBuffers(tracy_command_pool_, command_buffers);
  }
  tracy_collect_command_buffers_.clear();
  tracy_begin_command_buffers_.clear();
  tracy_end_command_buffers_.clear();

  for (auto semaphore : tracy_begin_sems_) {
    device_.destroySemaphore(semaphore);
  }
  tracy_begin_sems_.clear();

  for (auto semaphore : tracy_end_sems_) {
    device_.destroySemaphore(semaphore);
  }
  tracy_end_sems_.clear();
}

bool SkiaRenderer::SubmitTracyCollect(vk::CommandBuffer command_buffer) {
#if !defined(TRACY_ENABLE)
  (void)command_buffer;
  return true;
#else
  if (!tracy_vk_ready_ || !tracy_vk_ctx_) {
    return true;
  }

  graphics_queue_.waitIdle();

  auto ctx = static_cast<TracyVkCtx>(tracy_vk_ctx_);
  command_buffer.reset();
  vk::CommandBufferBeginInfo begin_info{
      vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
  command_buffer.begin(begin_info);
  TracyVkCollect(ctx, command_buffer);
  command_buffer.end();

  vk::SubmitInfo submit_info;
  submit_info.setCommandBuffers(command_buffer);
  graphics_queue_.submit(submit_info);
  return true;
#endif
}

bool SkiaRenderer::SubmitTracyTimestamp(vk::CommandBuffer command_buffer,
    vk::Semaphore wait_semaphore, vk::Semaphore signal_semaphore,
    uint16_t query_id) {
#if !defined(TRACY_ENABLE)
  (void)command_buffer;
  (void)wait_semaphore;
  (void)signal_semaphore;
  (void)query_id;
  return true;
#else
  if (!tracy_vk_ready_ || !tracy_vk_ctx_) {
    return true;
  }

  auto ctx = static_cast<TracyVkCtx>(tracy_vk_ctx_);
  command_buffer.reset();
  vk::CommandBufferBeginInfo begin_info{
      vk::CommandBufferUsageFlagBits::eOneTimeSubmit};
  command_buffer.begin(begin_info);
  command_buffer.writeTimestamp(vk::PipelineStageFlagBits::eBottomOfPipe,
      static_cast<vk::QueryPool>(ctx->GetQueryPool()), query_id);
  command_buffer.end();

  vk::PipelineStageFlags wait_stage = vk::PipelineStageFlagBits::eTopOfPipe;
  vk::SubmitInfo submit_info;
  submit_info.setWaitSemaphores(wait_semaphore);
  submit_info.setWaitDstStageMask(wait_stage);
  submit_info.setCommandBuffers(command_buffer);
  submit_info.setSignalSemaphores(signal_semaphore);
  graphics_queue_.submit(submit_info);
  return true;
#endif
}

bool SkiaRenderer::CanProfileFrame() const {
  return tracy_vk_ready_ &&
      image_index_ < tracy_begin_command_buffers_.size() &&
      image_index_ < tracy_end_command_buffers_.size() &&
      image_index_ < tracy_collect_command_buffers_.size() &&
      image_index_ < tracy_begin_sems_.size() &&
      image_index_ < tracy_end_sems_.size();
}

vk::Semaphore SkiaRenderer::BeginTracyFrame(vk::Semaphore acquired) {
#if defined(TRACY_ENABLE)
  if (CanProfileFrame()) {
    auto ctx = static_cast<TracyVkCtx>(tracy_vk_ctx_);
    SubmitTracyCollect(tracy_collect_command_buffers_[image_index_]);

    const auto tracy_begin_query = static_cast<uint16_t>(ctx->NextQueryId());
    EmitTracyGpuZoneBegin(ctx, &kSkiaGpuFrameSource, tracy_begin_query);

    SubmitTracyTimestamp(tracy_begin_command_buffers_[image_index_], acquired,
        tracy_begin_sems_[image_index_], tracy_begin_query);
    return tracy_begin_sems_[image_index_];
  }
#endif
  return acquired;
}

vk::Semaphore SkiaRenderer::EndTracyFrame(vk::Semaphore rendered) {
#if defined(TRACY_ENABLE)
  if (CanProfileFrame()) {
    auto ctx = static_cast<TracyVkCtx>(tracy_vk_ctx_);
    const auto tracy_end_query = static_cast<uint16_t>(ctx->NextQueryId());
    EmitTracyGpuZoneEnd(ctx, tracy_end_query);
    SubmitTracyTimestamp(tracy_end_command_buffers_[image_index_], rendered,
        tracy_end_sems_[image_index_], tracy_end_query);
    return tracy_end_sems_[image_index_];
  }
#endif
  return rendered;
}

} // namespace luna::backend::skia
