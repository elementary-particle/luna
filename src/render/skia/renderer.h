#ifndef LUNA_SKIA_RENDERER_H
#define LUNA_SKIA_RENDERER_H

#include <SDL3/SDL.h>

#include <deque>
#include <memory>
#include <string>
#include <vector>

#define VULKAN_HPP_DISPATCH_LOADER_DYNAMIC 1
#include <vulkan/vulkan.hpp>

#include <skia/core/SkFontMgr.h>
#include <skia/gpu/graphite/Context.h>
#include <skia/gpu/graphite/vk/VulkanGraphiteTypes.h>

#include "render/renderer.h"
#include "render/skia/swapchain_resize.h"

struct SkImageInfo;

namespace luna::backend::skia {

class SkiaRenderer final : public Renderer {
private:
  struct DeviceCaps {
    uint32_t queue_family_index;
    vk::SurfaceFormatKHR surface_format;
    vk::PresentModeKHR present_mode;
  };

  class LoadImageJob;
  class LoadFontfaceJob;

  bool EnsureGraphicsReady();
  void SetFatalError(std::string message);

  void InitVulkan();
  void FiniVulkan();
  void CreateSurface();
  void ReleasePresentation();
  static bool SDLCALL WatchLifecycle(void *userdata, SDL_Event *event);
  void CreateSwapchain();
  void DestroySwapchain();
  void RecreateSwapchain();
  AcquireResult PreparePresentation();
  AcquireResult AcquireSwapchainImage();
  bool Present(vk::Semaphore present_wait);

  void InitSkia();
  void FiniSkia();
  SkImageInfo MakeSurfaceImageInfo(int width, int height) const;
  bool SubmitFrame();

  bool CanProfileFrame() const;
  vk::Semaphore BeginTracyFrame(vk::Semaphore acquired);
  vk::Semaphore EndTracyFrame(vk::Semaphore rendered);
  void InitTracyVulkan(bool calibrated_timestamps);
  void FiniTracyVulkan();
  void CreateTracySwapchainResources();
  void DestroyTracySwapchainResources();
  bool SubmitTracyCollect(vk::CommandBuffer command_buffer);
  bool SubmitTracyTimestamp(vk::CommandBuffer command_buffer,
      vk::Semaphore wait_semaphore, vk::Semaphore signal_semaphore,
      uint16_t query_id);

  static int L_MakeCanvas(lua_State *L);
  static int L_EncodeImage(lua_State *L);

  vk::Instance vk_instance_;
  uint32_t vulkan_api_version_ = VK_API_VERSION_1_1;
  SwapchainResize swapchain_resize_;
  uint64_t swapchain_revision_ = 0;
  vk::Semaphore frame_acquired_;
#if !defined(NDEBUG) && !defined(__ANDROID__)
  vk::DebugUtilsMessengerEXT debug_messenger_;
#endif
  vk::SurfaceKHR surface_;
  vk::PhysicalDevice physical_device_;
  DeviceCaps device_caps_ = {0,
      {vk::Format::eB8G8R8A8Unorm, vk::ColorSpaceKHR::eSrgbNonlinear},
      vk::PresentModeKHR::eFifo};
  vk::Device device_;
  vk::Queue graphics_queue_;

  void *tracy_vk_ctx_ = nullptr;
  vk::CommandPool tracy_command_pool_;
  vk::CommandBuffer tracy_context_command_buffer_;
  std::vector<vk::CommandBuffer> tracy_collect_command_buffers_;
  std::vector<vk::CommandBuffer> tracy_begin_command_buffers_;
  std::vector<vk::CommandBuffer> tracy_end_command_buffers_;
  std::vector<vk::Semaphore> tracy_begin_sems_;
  std::vector<vk::Semaphore> tracy_end_sems_;
  bool tracy_vk_ready_ = false;
  bool tracy_vk_calibrated_ = false;

  vk::SwapchainKHR swapchain_;
  std::vector<vk::Image> swapchain_images_;
  vk::Extent2D surface_extent_;
  std::vector<vk::ImageView> swapchain_image_views_;

  // Synchronization objects
  uint32_t image_count_ = 0, image_index_ = 0;
  std::deque<vk::Semaphore> acquired_sems_;
  std::vector<vk::Semaphore> signaled_sems_;
  std::vector<vk::Semaphore> rendered_sems_;

  skgpu::graphite::VulkanTextureInfo texture_info_;
  std::unique_ptr<skgpu::graphite::Context> sk_context_;
  std::unique_ptr<skgpu::graphite::Recorder> sk_recorder_;
  sk_sp<SkFontMgr> font_mgr_;

  bool app_backgrounded_ = false;
  bool surface_invalid_ = false;
  bool graphics_ready_ = false;
  bool frame_active_ = false;
  bool fatal_error_ = false;
  std::string fatal_error_message_;

public:
  SkiaRenderer();
  ~SkiaRenderer() override;

  SDL_WindowFlags WindowFlags() const override { return SDL_WINDOW_VULKAN; }
  bool Init(const WindowState &window) override;
  void ReleaseLua(lua_State *L) override;
  void Fini() override;
  bool Poll() override;
  bool PresentationSuspended() const override {
    return app_backgrounded_ || Renderer::PresentationSuspended();
  }
  bool FlushWork() override;
  [[nodiscard]] AcquireResult AcquireFrame(lua_State *L) override;
  bool EndFrame() override;
  void BindLua(lua_State *L) override;
  bool HasFatalError() const override { return fatal_error_; }
  const std::string &GetFatalError() const override {
    return fatal_error_message_;
  }

  std::unique_ptr<AsyncJob> MakeLoadImageJob() override;
  std::unique_ptr<AsyncJob> MakeLoadFontfaceJob() override;
};

} // namespace luna::backend::skia

#endif
