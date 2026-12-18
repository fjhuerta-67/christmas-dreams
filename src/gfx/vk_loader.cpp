#if defined(_WIN32) || defined(__linux__) || defined(__ANDROID__)

#include "gfx/vk_loader.h"
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif

namespace cd {

#define CD_LOAD_GLOBAL(fn)                                                                         \
    api.fn = reinterpret_cast<PFN_vk##fn>(api.GetInstanceProcAddr(nullptr, "vk" #fn));             \
    if (!api.fn) return false

#define CD_LOAD_INST(fn)                                                                           \
    api.fn = reinterpret_cast<PFN_vk##fn>(api.GetInstanceProcAddr(instance, "vk" #fn));            \
    if (!api.fn) return false

#define CD_LOAD_DEV(fn)                                                                            \
    api.fn = reinterpret_cast<PFN_vk##fn>(api.GetDeviceProcAddr(device, "vk" #fn));                \
    if (!api.fn) return false

bool vk_load_global(VkApi& api) {
#ifdef _WIN32
    HMODULE mod = LoadLibraryA("vulkan-1.dll");
    if (!mod) return false;
    api.dll_handle = mod;
    api.GetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        GetProcAddress(mod, "vkGetInstanceProcAddr"));
#else
    void* mod = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
    if (!mod) mod = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!mod) return false;
    api.dll_handle = mod;
    api.GetInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(
        dlsym(mod, "vkGetInstanceProcAddr"));
#endif
    if (!api.GetInstanceProcAddr) return false;

    CD_LOAD_GLOBAL(EnumerateInstanceExtensionProperties);
    CD_LOAD_GLOBAL(CreateInstance);
    return true;
}

bool vk_load_instance(VkApi& api, VkInstance instance) {
    CD_LOAD_INST(DestroyInstance);
    CD_LOAD_INST(EnumeratePhysicalDevices);
    CD_LOAD_INST(GetPhysicalDeviceProperties);
    CD_LOAD_INST(GetPhysicalDeviceFeatures);
    CD_LOAD_INST(GetPhysicalDeviceMemoryProperties);
    CD_LOAD_INST(GetPhysicalDeviceQueueFamilyProperties);
    CD_LOAD_INST(EnumerateDeviceExtensionProperties);
    CD_LOAD_INST(CreateDevice);
    CD_LOAD_INST(GetDeviceProcAddr);
    CD_LOAD_INST(DestroySurfaceKHR);
    CD_LOAD_INST(GetPhysicalDeviceSurfaceSupportKHR);
    CD_LOAD_INST(GetPhysicalDeviceSurfaceCapabilitiesKHR);
    CD_LOAD_INST(GetPhysicalDeviceSurfaceFormatsKHR);
    CD_LOAD_INST(GetPhysicalDeviceSurfacePresentModesKHR);
#ifdef _WIN32
    CD_LOAD_INST(CreateWin32SurfaceKHR);
#elif defined(__ANDROID__)
    CD_LOAD_INST(CreateAndroidSurfaceKHR);
#elif defined(__linux__)
    CD_LOAD_INST(CreateXlibSurfaceKHR);
#endif
    return true;
}

bool vk_load_device(VkApi& api, VkDevice device) {
    CD_LOAD_DEV(DestroyDevice);
    CD_LOAD_DEV(GetDeviceQueue);
    CD_LOAD_DEV(DeviceWaitIdle);
    CD_LOAD_DEV(CreateSwapchainKHR);
    CD_LOAD_DEV(DestroySwapchainKHR);
    CD_LOAD_DEV(GetSwapchainImagesKHR);
    CD_LOAD_DEV(AcquireNextImageKHR);
    CD_LOAD_DEV(QueuePresentKHR);
    api.SetHdrMetadataEXT = reinterpret_cast<PFN_vkSetHdrMetadataEXT>(
        api.GetDeviceProcAddr(device, "vkSetHdrMetadataEXT"));  // Optional!

    CD_LOAD_DEV(CreateImage);
    CD_LOAD_DEV(DestroyImage);
    CD_LOAD_DEV(GetImageMemoryRequirements);
    CD_LOAD_DEV(BindImageMemory);
    CD_LOAD_DEV(CreateImageView);
    CD_LOAD_DEV(DestroyImageView);
    CD_LOAD_DEV(CreateBuffer);
    CD_LOAD_DEV(DestroyBuffer);
    CD_LOAD_DEV(GetBufferMemoryRequirements);
    CD_LOAD_DEV(BindBufferMemory);
    CD_LOAD_DEV(AllocateMemory);
    CD_LOAD_DEV(FreeMemory);
    CD_LOAD_DEV(MapMemory);
    CD_LOAD_DEV(UnmapMemory);
    CD_LOAD_DEV(CreateRenderPass);
    CD_LOAD_DEV(DestroyRenderPass);
    CD_LOAD_DEV(CreateFramebuffer);
    CD_LOAD_DEV(DestroyFramebuffer);
    CD_LOAD_DEV(CreateShaderModule);
    CD_LOAD_DEV(DestroyShaderModule);
    CD_LOAD_DEV(CreatePipelineLayout);
    CD_LOAD_DEV(DestroyPipelineLayout);
    CD_LOAD_DEV(CreateDescriptorSetLayout);
    CD_LOAD_DEV(DestroyDescriptorSetLayout);
    CD_LOAD_DEV(CreateDescriptorPool);
    CD_LOAD_DEV(DestroyDescriptorPool);
    CD_LOAD_DEV(AllocateDescriptorSets);
    CD_LOAD_DEV(UpdateDescriptorSets);
    CD_LOAD_DEV(CmdBindDescriptorSets);
    CD_LOAD_DEV(CreateSampler);
    CD_LOAD_DEV(DestroySampler);
    CD_LOAD_DEV(CreateGraphicsPipelines);
    CD_LOAD_DEV(DestroyPipeline);
    CD_LOAD_DEV(CreateCommandPool);
    CD_LOAD_DEV(DestroyCommandPool);
    CD_LOAD_DEV(AllocateCommandBuffers);
    CD_LOAD_DEV(ResetCommandBuffer);
    CD_LOAD_DEV(BeginCommandBuffer);
    CD_LOAD_DEV(EndCommandBuffer);
    CD_LOAD_DEV(CmdBeginRenderPass);
    CD_LOAD_DEV(CmdEndRenderPass);
    CD_LOAD_DEV(CmdBindPipeline);
    CD_LOAD_DEV(CmdSetViewport);
    CD_LOAD_DEV(CmdSetScissor);
    CD_LOAD_DEV(CmdPushConstants);
    CD_LOAD_DEV(CmdBindVertexBuffers);
    CD_LOAD_DEV(CmdBindIndexBuffer);
    CD_LOAD_DEV(CmdDraw);
    CD_LOAD_DEV(CmdDrawIndexed);
    CD_LOAD_DEV(CmdPipelineBarrier);
    CD_LOAD_DEV(CmdCopyBufferToImage);
    CD_LOAD_DEV(QueueSubmit);
    CD_LOAD_DEV(QueueWaitIdle);
    CD_LOAD_DEV(CreateSemaphore);
    CD_LOAD_DEV(DestroySemaphore);
    CD_LOAD_DEV(CreateFence);
    CD_LOAD_DEV(DestroyFence);
    CD_LOAD_DEV(WaitForFences);
    CD_LOAD_DEV(ResetFences);
    return true;
}

void vk_unload(VkApi& api) {
    if (api.dll_handle) {
#ifdef _WIN32
        FreeLibrary(static_cast<HMODULE>(api.dll_handle));
#else
        dlclose(api.dll_handle);
#endif
        api.dll_handle = nullptr;
    }
}

}  // namespace cd

#endif  // _WIN32 || __linux__ || __ANDROID__
