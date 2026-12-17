#include "render/skia/renderer.h"

#include <algorithm>
#include <cstring>
#include <optional>
#include <stdexcept>

#include <SDL3/SDL_vulkan.h>
#include <fmt/format.h>

#include "log.h"

VULKAN_HPP_DEFAULT_DISPATCH_LOADER_DYNAMIC_STORAGE

namespace luna::backend::skia {

#if !defined(NDEBUG) && !defined(__ANDROID__)
static VKAPI_ATTR vk::Bool32 VKAPI_CALL DebugCallback(
    vk::DebugUtilsMessageSeverityFlagBitsEXT message_severity,
    vk::DebugUtilsMessageTypeFlagsEXT /*message_type*/,
    const vk::DebugUtilsMessengerCallbackDataEXT *callback_data,
    void * /*user_data*/) {
  log::Level level = log::Level::Warn;
  switch (message_severity) {
  case vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose:
    level = log::Level::Debug;
    break;
  case vk::DebugUtilsMessageSeverityFlagBitsEXT::eInfo:
    level = log::Level::Info;
    break;
  case vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning:
    level = log::Level::Warn;
    break;
  case vk::DebugUtilsMessageSeverityFlagBitsEXT::eError:
    level = log::Level::Error;
    break;
  }
  log::Write(level, "vulkan", callback_data->pMessage);
  return VK_FALSE;
}
#endif

void SkiaRenderer::InitVulkan() {
  log::Info("renderer", "initializing Vulkan");
  VULKAN_HPP_DEFAULT_DISPATCHER.init();
  {
    vk::ApplicationInfo app_info;
    app_info.setPApplicationName("Luna");
    app_info.setApplicationVersion(vk::makeVersion(0, 1, 0));
    app_info.setPEngineName("Luna");
    app_info.setEngineVersion(vk::makeVersion(0, 1, 0));
    if (!VULKAN_HPP_DEFAULT_DISPATCHER.vkEnumerateInstanceVersion) {
      throw std::runtime_error(
          "Skia requires Vulkan 1.1 or newer. Select Blend2D on this device.");
    }
    vulkan_api_version_ =
        std::min(vk::enumerateInstanceVersion(), vk::ApiVersion13);
    if (vulkan_api_version_ < vk::ApiVersion11) {
      throw std::runtime_error(
          "Skia requires Vulkan 1.1 or newer. Select Blend2D on this device.");
    }
    app_info.setApiVersion(vulkan_api_version_);

    std::vector<char const *> layers, extensions;
    {
      uint32_t extension_count;
      char const *const *sdl_extensions =
          SDL_Vulkan_GetInstanceExtensions(&extension_count);
      if (!sdl_extensions)
        throw std::runtime_error(SDL_GetError());
      extensions = {sdl_extensions, sdl_extensions + extension_count};
    }
#if !defined(NDEBUG) && !defined(__ANDROID__)
    layers.push_back("VK_LAYER_KHRONOS_validation");
    extensions.push_back(vk::EXTDebugUtilsExtensionName);
#endif
    vk::InstanceCreateInfo inst_info{{}, &app_info, layers, extensions};
    vk_instance_ = vk::createInstance(inst_info);
    VULKAN_HPP_DEFAULT_DISPATCHER.init(vk_instance_);
    log::Debug("renderer", "created Vulkan instance");

#if !defined(NDEBUG) && !defined(__ANDROID__)
    vk::DebugUtilsMessengerCreateInfoEXT create_info{{},
        vk::DebugUtilsMessageSeverityFlagBitsEXT::eVerbose |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eWarning |
            vk::DebugUtilsMessageSeverityFlagBitsEXT::eError,
        vk::DebugUtilsMessageTypeFlagBitsEXT::eGeneral |
            vk::DebugUtilsMessageTypeFlagBitsEXT::eValidation |
            vk::DebugUtilsMessageTypeFlagBitsEXT::ePerformance,
        DebugCallback};

    debug_messenger_ = vk_instance_.createDebugUtilsMessengerEXT(create_info);
#endif
  }

  CreateSurface();
  log::Debug("renderer", "created Vulkan surface");

  {
    auto devices = vk_instance_.enumeratePhysicalDevices();

    auto check_device_caps =
        [surface = surface_](
            vk::PhysicalDevice physical_device) -> std::optional<DeviceCaps> {
      auto surface_formats = physical_device.getSurfaceFormatsKHR(surface);
      auto present_modes = physical_device.getSurfacePresentModesKHR(surface);

      std::optional<vk::SurfaceFormatKHR> surface_format;
      std::optional<vk::PresentModeKHR> present_mode;
      auto properties = physical_device.getProperties();

      for (auto const &format : surface_formats) {
        if (format.format == vk::Format::eB8G8R8A8Unorm &&
            format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
          surface_format = format;
          break;
        }
      }
      if (!surface_format) {
        for (auto const &format : surface_formats) {
          if (format.format == vk::Format::eR8G8B8A8Unorm &&
              format.colorSpace == vk::ColorSpaceKHR::eSrgbNonlinear) {
            surface_format = format;
            break;
          }
        }
      }

      for (auto const &mode : present_modes) {
        if (mode == vk::PresentModeKHR::eFifo) {
          present_mode = mode;
          break;
        }
      }

      std::optional<uint32_t> queue_index;
      auto queue_families = physical_device.getQueueFamilyProperties();
      for (uint32_t i = 0; i < queue_families.size(); i++) {
        if ((queue_families[i].queueFlags & vk::QueueFlagBits::eGraphics) &&
            physical_device.getSurfaceSupportKHR(i, surface)) {
          queue_index = i;
          break;
        }
      }

      auto queue_family_index =
          queue_index ? fmt::format("{}", *queue_index) : "missing";
      auto surface_format_name =
          surface_format ? vk::to_string(surface_format->format) : "missing";
      auto color_space_name = surface_format
          ? vk::to_string(surface_format->colorSpace)
          : "missing";
      auto present_mode_name =
          present_mode ? vk::to_string(*present_mode) : "missing";
      bool compatible = properties.apiVersion >= vk::ApiVersion11 &&
          queue_index.has_value() && surface_format.has_value() &&
          present_mode.has_value();
      log::Debug("renderer",
          "device='{}' queue_family_index={} surface_format={} color_space={} "
          "present_mode={} compatible={}",
          properties.deviceName.data(), queue_family_index, surface_format_name,
          color_space_name, present_mode_name, compatible);

      if (!compatible) {
        return std::nullopt;
      }

      return DeviceCaps{*queue_index, *surface_format, *present_mode};
    };

    for (auto const &device : devices) {
      auto caps = check_device_caps(device);
      if (caps.has_value()) {
        physical_device_ = device;
        device_caps_ = *caps;
      }
    }
  }

  if (!physical_device_) {
    throw std::runtime_error("no compatible Vulkan device found");
  }

  vulkan_api_version_ = std::min(
      vulkan_api_version_, physical_device_.getProperties().apiVersion);
  bool calibrated_timestamps = false;
  {
    std::vector<vk::DeviceQueueCreateInfo> queue_info;
    float priority = 1.0f;
    queue_info.push_back(vk::DeviceQueueCreateInfo{
        {}, device_caps_.queue_family_index, 1, &priority});

    std::vector<char const *> device_extensions = {
        vk::KHRSwapchainExtensionName};
    for (auto const &extension :
        physical_device_.enumerateDeviceExtensionProperties()) {
      if (std::strcmp(extension.extensionName,
              VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME) == 0) {
        calibrated_timestamps = true;
        break;
      }
    }
    if (calibrated_timestamps) {
      device_extensions.push_back(VK_EXT_CALIBRATED_TIMESTAMPS_EXTENSION_NAME);
    }

    vk::DeviceCreateInfo device_info{{}, queue_info, {}, device_extensions};
    device_ = physical_device_.createDevice(device_info);

    graphics_queue_ = device_.getQueue(device_caps_.queue_family_index, 0);
  }
  VULKAN_HPP_DEFAULT_DISPATCHER.init(device_);
  log::Info("renderer", "selected queue_family_index={} present_mode={}",
      device_caps_.queue_family_index,
      vk::to_string(device_caps_.present_mode));

  InitTracyVulkan(calibrated_timestamps);
  CreateSwapchain();
}

void SkiaRenderer::FiniVulkan() {
  if (device_) {
    graphics_queue_ = vk::Queue{};
    device_.destroy();
    device_ = vk::Device{};
  }
  device_caps_ = {};
  physical_device_ = vk::PhysicalDevice{};

  if (vk_instance_ && surface_) {
    SDL_Vulkan_DestroySurface(vk_instance_, surface_, nullptr);
    surface_ = vk::SurfaceKHR{};
  }

#if !defined(NDEBUG) && !defined(__ANDROID__)
  if (vk_instance_ && debug_messenger_) {
    vk_instance_.destroyDebugUtilsMessengerEXT(debug_messenger_);
    debug_messenger_ = vk::DebugUtilsMessengerEXT{};
  }
#endif

  if (vk_instance_) {
    vk_instance_.destroy();
    vk_instance_ = vk::Instance{};
  }
}

} // namespace luna::backend::skia
