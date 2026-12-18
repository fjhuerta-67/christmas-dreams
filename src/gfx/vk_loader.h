#pragma once

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define VK_USE_PLATFORM_WIN32_KHR
#elif defined(__ANDROID__)
#define VK_USE_PLATFORM_ANDROID_KHR
#elif defined(__linux__)
#define VK_USE_PLATFORM_XLIB_KHR
#endif

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>
#if defined(__linux__) && !defined(__ANDROID__)
#ifdef None
#undef None
#endif
#ifdef Bool
#undef Bool
#endif
#ifdef Status
#undef Status
#endif
#endif

namespace cd {

// Dynamically loaded Vulkan 1.2 function table (0 bytes of linked Vulkan runtime libs!).
struct VkApi {
    void* dll_handle = nullptr;

    // Global
    PFN_vkGetInstanceProcAddr                  GetInstanceProcAddr                  = nullptr;
    PFN_vkEnumerateInstanceExtensionProperties EnumerateInstanceExtensionProperties = nullptr;
    PFN_vkCreateInstance                       CreateInstance                       = nullptr;

    // Instance
    PFN_vkDestroyInstance                       DestroyInstance                       = nullptr;
    PFN_vkEnumeratePhysicalDevices              EnumeratePhysicalDevices              = nullptr;
    PFN_vkGetPhysicalDeviceProperties           GetPhysicalDeviceProperties           = nullptr;
    PFN_vkGetPhysicalDeviceFeatures             GetPhysicalDeviceFeatures             = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties     GetPhysicalDeviceMemoryProperties     = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties GetPhysicalDeviceQueueFamilyProperties = nullptr;
    PFN_vkEnumerateDeviceExtensionProperties    EnumerateDeviceExtensionProperties    = nullptr;
    PFN_vkCreateDevice                          CreateDevice                          = nullptr;
    PFN_vkGetDeviceProcAddr                     GetDeviceProcAddr                     = nullptr;
    PFN_vkDestroySurfaceKHR                     DestroySurfaceKHR                     = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceSupportKHR    GetPhysicalDeviceSurfaceSupportKHR    = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceCapabilitiesKHR GetPhysicalDeviceSurfaceCapabilitiesKHR = nullptr;
    PFN_vkGetPhysicalDeviceSurfaceFormatsKHR    GetPhysicalDeviceSurfaceFormatsKHR    = nullptr;
    PFN_vkGetPhysicalDeviceSurfacePresentModesKHR GetPhysicalDeviceSurfacePresentModesKHR = nullptr;
#ifdef _WIN32
    PFN_vkCreateWin32SurfaceKHR                 CreateWin32SurfaceKHR                 = nullptr;
#elif defined(__ANDROID__)
    PFN_vkCreateAndroidSurfaceKHR               CreateAndroidSurfaceKHR               = nullptr;
#elif defined(__linux__)
    PFN_vkCreateXlibSurfaceKHR                  CreateXlibSurfaceKHR                  = nullptr;
#endif

    // Device
    PFN_vkDestroyDevice             DestroyDevice             = nullptr;
    PFN_vkGetDeviceQueue            GetDeviceQueue            = nullptr;
    PFN_vkDeviceWaitIdle            DeviceWaitIdle            = nullptr;
    PFN_vkCreateSwapchainKHR        CreateSwapchainKHR        = nullptr;
    PFN_vkDestroySwapchainKHR       DestroySwapchainKHR       = nullptr;
    PFN_vkGetSwapchainImagesKHR     GetSwapchainImagesKHR     = nullptr;
    PFN_vkAcquireNextImageKHR       AcquireNextImageKHR       = nullptr;
    PFN_vkQueuePresentKHR           QueuePresentKHR           = nullptr;
    PFN_vkSetHdrMetadataEXT         SetHdrMetadataEXT         = nullptr;  // Optional HDR10 metadata
    PFN_vkCreateImage               CreateImage               = nullptr;
    PFN_vkDestroyImage              DestroyImage              = nullptr;
    PFN_vkGetImageMemoryRequirements GetImageMemoryRequirements = nullptr;
    PFN_vkBindImageMemory           BindImageMemory           = nullptr;
    PFN_vkCreateImageView           CreateImageView           = nullptr;
    PFN_vkDestroyImageView          DestroyImageView          = nullptr;
    PFN_vkCreateBuffer              CreateBuffer              = nullptr;
    PFN_vkDestroyBuffer             DestroyBuffer             = nullptr;
    PFN_vkGetBufferMemoryRequirements GetBufferMemoryRequirements = nullptr;
    PFN_vkBindBufferMemory          BindBufferMemory          = nullptr;
    PFN_vkAllocateMemory            AllocateMemory            = nullptr;
    PFN_vkFreeMemory                FreeMemory                = nullptr;
    PFN_vkMapMemory                 MapMemory                 = nullptr;
    PFN_vkUnmapMemory               UnmapMemory               = nullptr;
    PFN_vkCreateRenderPass          CreateRenderPass          = nullptr;
    PFN_vkDestroyRenderPass         DestroyRenderPass         = nullptr;
    PFN_vkCreateFramebuffer         CreateFramebuffer         = nullptr;
    PFN_vkDestroyFramebuffer        DestroyFramebuffer        = nullptr;
    PFN_vkCreateShaderModule        CreateShaderModule        = nullptr;
    PFN_vkDestroyShaderModule       DestroyShaderModule       = nullptr;
    PFN_vkCreatePipelineLayout      CreatePipelineLayout      = nullptr;
    PFN_vkDestroyPipelineLayout     DestroyPipelineLayout     = nullptr;
    PFN_vkCreateDescriptorSetLayout CreateDescriptorSetLayout = nullptr;
    PFN_vkDestroyDescriptorSetLayout DestroyDescriptorSetLayout = nullptr;
    PFN_vkCreateDescriptorPool      CreateDescriptorPool      = nullptr;
    PFN_vkDestroyDescriptorPool     DestroyDescriptorPool     = nullptr;
    PFN_vkAllocateDescriptorSets    AllocateDescriptorSets    = nullptr;
    PFN_vkUpdateDescriptorSets      UpdateDescriptorSets      = nullptr;
    PFN_vkCmdBindDescriptorSets     CmdBindDescriptorSets     = nullptr;
    PFN_vkCreateSampler             CreateSampler             = nullptr;
    PFN_vkDestroySampler            DestroySampler            = nullptr;
    PFN_vkCreateGraphicsPipelines   CreateGraphicsPipelines   = nullptr;
    PFN_vkDestroyPipeline           DestroyPipeline           = nullptr;
    PFN_vkCreateCommandPool         CreateCommandPool         = nullptr;
    PFN_vkDestroyCommandPool        DestroyCommandPool        = nullptr;
    PFN_vkAllocateCommandBuffers    AllocateCommandBuffers    = nullptr;
    PFN_vkResetCommandBuffer        ResetCommandBuffer        = nullptr;
    PFN_vkBeginCommandBuffer        BeginCommandBuffer        = nullptr;
    PFN_vkEndCommandBuffer          EndCommandBuffer          = nullptr;
    PFN_vkCmdBeginRenderPass        CmdBeginRenderPass        = nullptr;
    PFN_vkCmdEndRenderPass          CmdEndRenderPass          = nullptr;
    PFN_vkCmdBindPipeline           CmdBindPipeline           = nullptr;
    PFN_vkCmdSetViewport            CmdSetViewport            = nullptr;
    PFN_vkCmdSetScissor             CmdSetScissor             = nullptr;
    PFN_vkCmdPushConstants          CmdPushConstants          = nullptr;
    PFN_vkCmdBindVertexBuffers      CmdBindVertexBuffers      = nullptr;
    PFN_vkCmdBindIndexBuffer        CmdBindIndexBuffer        = nullptr;
    PFN_vkCmdDraw                   CmdDraw                   = nullptr;
    PFN_vkCmdDrawIndexed            CmdDrawIndexed            = nullptr;
    PFN_vkCmdPipelineBarrier        CmdPipelineBarrier        = nullptr;
    PFN_vkCmdCopyBufferToImage      CmdCopyBufferToImage      = nullptr;
    PFN_vkQueueSubmit               QueueSubmit               = nullptr;
    PFN_vkQueueWaitIdle             QueueWaitIdle             = nullptr;
    PFN_vkCreateSemaphore           CreateSemaphore           = nullptr;
    PFN_vkDestroySemaphore          DestroySemaphore          = nullptr;
    PFN_vkCreateFence               CreateFence               = nullptr;
    PFN_vkDestroyFence              DestroyFence              = nullptr;
    PFN_vkWaitForFences             WaitForFences             = nullptr;
    PFN_vkResetFences               ResetFences               = nullptr;
};

bool vk_load_global(VkApi& api);
bool vk_load_instance(VkApi& api, VkInstance instance);
bool vk_load_device(VkApi& api, VkDevice device);
void vk_unload(VkApi& api);

}  // namespace cd
