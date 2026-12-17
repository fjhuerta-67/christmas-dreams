#ifdef _WIN32

#include "gfx/renderer_vk.h"
#include "gfx/m0_shaders_spv.h"  // Generated from shaders/m0_greybox.slang

#include <cstring>

namespace cd {

namespace {

struct PushConstants {
    Mat4 view_proj;
    Vec4 cam_pos_time;
    u32  flags_pad[4];
};
static_assert(sizeof(PushConstants) == 96, "PushConstants must stay <= 128 bytes");

bool has_ext(const std::vector<VkExtensionProperties>& exts, const char* name) {
    for (const auto& e : exts) {
        if (std::strcmp(e.extensionName, name) == 0) return true;
    }
    return false;
}

}  // namespace

const char* RendererVk::output_mode_label() const {
    if (output_mode == 1) return "HDR10-PQ";
    if (output_mode == 2) return "HDR-scRGB";
    return "SDR";
}

u32 RendererVk::find_memory_type(u32 type_bits, VkMemoryPropertyFlags props) const {
    VkPhysicalDeviceMemoryProperties mp{};
    vk.GetPhysicalDeviceMemoryProperties(phys_dev, &mp);
    for (u32 i = 0; i < mp.memoryTypeCount; ++i) {
        if ((type_bits & (1u << i)) && ((mp.memoryTypes[i].propertyFlags & props) == props)) {
            return i;
        }
    }
    return 0;
}

bool RendererVk::create_buffer(
    VkDeviceSize size,
    VkBufferUsageFlags usage,
    VkMemoryPropertyFlags props,
    GpuBuffer& out,
    bool map) {
    destroy_buffer(out);
    if (size == 0) return true;

    VkBufferCreateInfo bci{};
    bci.sType       = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
    bci.size        = size;
    bci.usage       = usage;
    bci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
    if (vk.CreateBuffer(device, &bci, nullptr, &out.buf) != VK_SUCCESS) return false;

    VkMemoryRequirements req{};
    vk.GetBufferMemoryRequirements(device, out.buf, &req);

    VkMemoryAllocateInfo mai{};
    mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize  = req.size;
    mai.memoryTypeIndex = find_memory_type(req.memoryTypeBits, props);
    if (vk.AllocateMemory(device, &mai, nullptr, &out.mem) != VK_SUCCESS) return false;
    if (vk.BindBufferMemory(device, out.buf, out.mem, 0) != VK_SUCCESS) return false;

    out.size = size;
    if (map) {
        if (vk.MapMemory(device, out.mem, 0, size, 0, &out.map) != VK_SUCCESS) return false;
    }
    return true;
}

void RendererVk::destroy_buffer(GpuBuffer& b) {
    if (b.map && b.mem) {
        vk.UnmapMemory(device, b.mem);
        b.map = nullptr;
    }
    if (b.buf) {
        vk.DestroyBuffer(device, b.buf, nullptr);
        b.buf = VK_NULL_HANDLE;
    }
    if (b.mem) {
        vk.FreeMemory(device, b.mem, nullptr);
        b.mem = VK_NULL_HANDLE;
    }
    b.size = 0;
}

bool RendererVk::init(const PlatformWindow& win, const Config& cfg) {
    auto fail = [&](const char* msg) -> bool {
        std::strncpy(last_error, msg, sizeof(last_error) - 1);
        last_error[sizeof(last_error) - 1] = '\0';
        return false;
    };

    if (!vk_load_global(vk)) {
        return fail(
            "Could not load vulkan-1.dll.\n\n"
            "If you are on a Mac using Parallels Desktop, Parallels does not expose Vulkan inside Windows VMs.\n"
            "Download the Native macOS Apple Silicon (Metal) build from GitHub Releases instead, or run ChristmasDreams.exe on a native Windows GPU PC (e.g. RTX 4070).");
    }

    u32 ext_count = 0;
    vk.EnumerateInstanceExtensionProperties(nullptr, &ext_count, nullptr);
    std::vector<VkExtensionProperties> avail_inst_exts(ext_count);
    vk.EnumerateInstanceExtensionProperties(nullptr, &ext_count, avail_inst_exts.data());

    std::vector<const char*> inst_exts = {
        VK_KHR_SURFACE_EXTENSION_NAME,
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
    };
    has_colorspace_ext = has_ext(avail_inst_exts, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    if (has_colorspace_ext) {
        inst_exts.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    }

    VkApplicationInfo app{};
    app.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName   = "Christmas Dreams";
    app.applicationVersion = VK_MAKE_VERSION(0, 1, 0);
    app.pEngineName        = "ChristmasDreamsCore";
    app.engineVersion      = VK_MAKE_VERSION(0, 1, 0);
    app.apiVersion         = VK_API_VERSION_1_2;

    VkInstanceCreateInfo ici{};
    ici.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo        = &app;
    ici.enabledExtensionCount   = static_cast<u32>(inst_exts.size());
    ici.ppEnabledExtensionNames = inst_exts.data();
    if (vk.CreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) return fail("vkCreateInstance failed.");
    if (!vk_load_instance(vk, instance)) return fail("Failed to load Vulkan instance functions.");

    VkWin32SurfaceCreateInfoKHR sci{};
    sci.sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    sci.hinstance = static_cast<HINSTANCE>(win.native_instance);
    sci.hwnd      = static_cast<HWND>(win.native_handle);
    if (vk.CreateWin32SurfaceKHR(instance, &sci, nullptr, &surface) != VK_SUCCESS) return fail("vkCreateWin32SurfaceKHR failed.");

    u32 dev_count = 0;
    vk.EnumeratePhysicalDevices(instance, &dev_count, nullptr);
    if (dev_count == 0) {
        return fail("No Vulkan-compatible GPU found.\n\nParallels/VMs do not provide a Vulkan GPU driver. Use the Native macOS Metal build on Mac or a native Windows GPU driver.");
    }
    std::vector<VkPhysicalDevice> devs(dev_count);
    vk.EnumeratePhysicalDevices(instance, &dev_count, devs.data());

    // Prefer discrete GPU (e.g., NVIDIA RTX 4070) with graphics + present support.
    i32 best_score = -1;
    for (auto d : devs) {
        u32 qcount = 0;
        vk.GetPhysicalDeviceQueueFamilyProperties(d, &qcount, nullptr);
        std::vector<VkQueueFamilyProperties> qprops(qcount);
        vk.GetPhysicalDeviceQueueFamilyProperties(d, &qcount, qprops.data());

        u32 found_fam = UINT32_MAX;
        for (u32 q = 0; q < qcount; ++q) {
            VkBool32 present = VK_FALSE;
            vk.GetPhysicalDeviceSurfaceSupportKHR(d, q, surface, &present);
            if ((qprops[q].queueFlags & VK_QUEUE_GRAPHICS_BIT) && present) {
                found_fam = q;
                break;
            }
        }
        if (found_fam == UINT32_MAX) continue;

        VkPhysicalDeviceProperties dp{};
        vk.GetPhysicalDeviceProperties(d, &dp);
        i32 score = (dp.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) ? 1000 : 100;
        if (score > best_score) {
            best_score      = score;
            phys_dev        = d;
            graphics_family = found_fam;
            std::strncpy(gpu_name, dp.deviceName, sizeof(gpu_name) - 1);
            gpu_name[sizeof(gpu_name) - 1] = '\0';
        }
    }
    if (!phys_dev) return false;

    u32 dext_count = 0;
    vk.EnumerateDeviceExtensionProperties(phys_dev, nullptr, &dext_count, nullptr);
    std::vector<VkExtensionProperties> avail_dev_exts(dext_count);
    vk.EnumerateDeviceExtensionProperties(phys_dev, nullptr, &dext_count, avail_dev_exts.data());

    std::vector<const char*> dev_exts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    has_hdr_meta_ext = has_ext(avail_dev_exts, VK_EXT_HDR_METADATA_EXTENSION_NAME);
    if (has_hdr_meta_ext) {
        dev_exts.push_back(VK_EXT_HDR_METADATA_EXTENSION_NAME);
    }

    f32 qprio = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = graphics_family;
    qci.queueCount       = 1;
    qci.pQueuePriorities = &qprio;

    VkDeviceCreateInfo dci{};
    dci.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount    = 1;
    dci.pQueueCreateInfos       = &qci;
    dci.enabledExtensionCount   = static_cast<u32>(dev_exts.size());
    dci.ppEnabledExtensionNames = dev_exts.data();
    if (vk.CreateDevice(phys_dev, &dci, nullptr, &device) != VK_SUCCESS) return false;
    if (!vk_load_device(vk, device)) return false;

    vk.GetDeviceQueue(device, graphics_family, 0, &graphics_queue);

    VkCommandPoolCreateInfo cpci{};
    cpci.sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags            = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = graphics_family;
    if (vk.CreateCommandPool(device, &cpci, nullptr, &cmd_pool) != VK_SUCCESS) return false;

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool        = cmd_pool;
    cbai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = kMaxFramesInFlight;
    if (vk.AllocateCommandBuffers(device, &cbai, cmd_bufs) != VK_SUCCESS) return false;

    VkSemaphoreCreateInfo smci{};
    smci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkFenceCreateInfo fci{};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        if (vk.CreateSemaphore(device, &smci, nullptr, &img_avail[i]) != VK_SUCCESS) return false;
        if (vk.CreateSemaphore(device, &smci, nullptr, &render_done[i]) != VK_SUCCESS) return false;
        if (vk.CreateFence(device, &fci, nullptr, &in_flight[i]) != VK_SUCCESS) return false;

        // Pre-allocate persistent dynamic buffers for smooth zero-stall 240+ FPS entity updates.
        if (!create_buffer(1024 * 1024, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           dyn_vb[i], true)) return false;
        if (!create_buffer(256 * 1024, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           dyn_ib[i], true)) return false;
    }

    if (!create_swapchain_and_targets(win.width, win.height, cfg)) return fail("Failed to create Vulkan swapchain.");
    if (!create_pipeline()) return fail("Failed to create Vulkan graphics pipeline.");
    return true;
}

bool RendererVk::create_swapchain_and_targets(u32 width, u32 height, const Config& cfg) {
    VkSurfaceCapabilitiesKHR caps{};
    vk.GetPhysicalDeviceSurfaceCapabilitiesKHR(phys_dev, surface, &caps);

    if (caps.currentExtent.width != UINT32_MAX) {
        extent = caps.currentExtent;
    } else {
        extent.width  = clamp_val(width, caps.minImageExtent.width, caps.maxImageExtent.width);
        extent.height = clamp_val(height, caps.minImageExtent.height, caps.maxImageExtent.height);
    }
    if (extent.width == 0 || extent.height == 0) return false;

    u32 fmt_count = 0;
    vk.GetPhysicalDeviceSurfaceFormatsKHR(phys_dev, surface, &fmt_count, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmt_count);
    vk.GetPhysicalDeviceSurfaceFormatsKHR(phys_dev, surface, &fmt_count, fmts.data());

    VkSurfaceFormatKHR chosen = fmts[0];
    output_mode = 3;  // Manual sRGB fallback unless matched below.

    auto pick_fmt = [&](VkFormat f, VkColorSpaceKHR cs, u32 mode_id) -> bool {
        for (const auto& sf : fmts) {
            if (sf.format == f && sf.colorSpace == cs) {
                chosen      = sf;
                output_mode = mode_id;
                return true;
            }
        }
        return false;
    };

    bool matched = false;
    if (cfg.hdr_mode != HdrMode::Sdr && has_colorspace_ext) {
        matched = pick_fmt(VK_FORMAT_A2B10G10R10_UNORM_PACK32, VK_COLOR_SPACE_HDR10_ST2084_EXT, 1);
        if (!matched) {
            matched = pick_fmt(VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT, 2);
        }
    }
    if (!matched) {
        matched = pick_fmt(VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 0);
    }
    if (!matched) {
        matched = pick_fmt(VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 0);
    }
    swapchain_format = chosen.format;
    swapchain_cs     = chosen.colorSpace;

    u32 pm_count = 0;
    vk.GetPhysicalDeviceSurfacePresentModesKHR(phys_dev, surface, &pm_count, nullptr);
    std::vector<VkPresentModeKHR> pmodes(pm_count);
    vk.GetPhysicalDeviceSurfacePresentModesKHR(phys_dev, surface, &pm_count, pmodes.data());

    VkPresentModeKHR present_mode = VK_PRESENT_MODE_FIFO_KHR;
    if (cfg.fps_cap == 0) {
        for (auto pm : pmodes) {
            if (pm == VK_PRESENT_MODE_MAILBOX_KHR) { present_mode = pm; break; }
            if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) { present_mode = pm; }
        }
    }

    u32 img_count = caps.minImageCount + 1;
    if (caps.maxImageCount > 0 && img_count > caps.maxImageCount) img_count = caps.maxImageCount;

    VkSwapchainCreateInfoKHR swci{};
    swci.sType            = VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR;
    swci.surface          = surface;
    swci.minImageCount    = img_count;
    swci.imageFormat      = swapchain_format;
    swci.imageColorSpace  = swapchain_cs;
    swci.imageExtent      = extent;
    swci.imageArrayLayers = 1;
    swci.imageUsage       = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    swci.imageSharingMode = VK_SHARING_MODE_EXCLUSIVE;
    swci.preTransform     = caps.currentTransform;
    swci.compositeAlpha   = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    swci.presentMode      = present_mode;
    swci.clipped          = VK_TRUE;
    if (vk.CreateSwapchainKHR(device, &swci, nullptr, &swapchain) != VK_SUCCESS) return false;

    // Publish HDR10 mastering metadata when active on an HDR10 display.
    if (output_mode == 1 && has_hdr_meta_ext && vk.SetHdrMetadataEXT) {
        VkHdrMetadataEXT meta{};
        meta.sType                    = VK_STRUCTURE_TYPE_HDR_METADATA_EXT;
        meta.displayPrimaryRed        = {0.708f, 0.292f};  // Rec.2020 primaries
        meta.displayPrimaryGreen      = {0.170f, 0.797f};
        meta.displayPrimaryBlue       = {0.131f, 0.046f};
        meta.whitePoint               = {0.3127f, 0.3290f};
        meta.maxLuminance             = static_cast<f32>(cfg.hdr_peak_nits);
        meta.minLuminance             = 0.005f;
        meta.maxContentLightLevel     = static_cast<f32>(cfg.hdr_peak_nits);
        meta.maxFrameAverageLightLevel = static_cast<f32>(cfg.hdr_peak_nits) * 0.25f;
        vk.SetHdrMetadataEXT(device, 1, &swapchain, &meta);
    }

    u32 sc_count = 0;
    vk.GetSwapchainImagesKHR(device, swapchain, &sc_count, nullptr);
    swap_images.resize(sc_count);
    vk.GetSwapchainImagesKHR(device, swapchain, &sc_count, swap_images.data());

    swap_views.resize(sc_count);
    for (u32 i = 0; i < sc_count; ++i) {
        VkImageViewCreateInfo ivci{};
        ivci.sType                           = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image                           = swap_images[i];
        ivci.viewType                        = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format                          = swapchain_format;
        ivci.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.levelCount     = 1;
        ivci.subresourceRange.layerCount     = 1;
        if (vk.CreateImageView(device, &ivci, nullptr, &swap_views[i]) != VK_SUCCESS) return false;
    }

    // D32_SFLOAT Reverse-Z depth image.
    VkImageCreateInfo dici{};
    dici.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    dici.imageType     = VK_IMAGE_TYPE_2D;
    dici.format        = VK_FORMAT_D32_SFLOAT;
    dici.extent        = {extent.width, extent.height, 1};
    dici.mipLevels     = 1;
    dici.arrayLayers   = 1;
    dici.samples       = VK_SAMPLE_COUNT_1_BIT;
    dici.tiling        = VK_IMAGE_TILING_OPTIMAL;
    dici.usage         = VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    dici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vk.CreateImage(device, &dici, nullptr, &depth_image) != VK_SUCCESS) return false;

    VkMemoryRequirements dreq{};
    vk.GetImageMemoryRequirements(device, depth_image, &dreq);
    VkMemoryAllocateInfo dmai{};
    dmai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    dmai.allocationSize  = dreq.size;
    dmai.memoryTypeIndex = find_memory_type(dreq.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vk.AllocateMemory(device, &dmai, nullptr, &depth_mem) != VK_SUCCESS) return false;
    if (vk.BindImageMemory(device, depth_image, depth_mem, 0) != VK_SUCCESS) return false;

    VkImageViewCreateInfo divci{};
    divci.sType                       = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    divci.image                       = depth_image;
    divci.viewType                    = VK_IMAGE_VIEW_TYPE_2D;
    divci.format                      = VK_FORMAT_D32_SFLOAT;
    divci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_DEPTH_BIT;
    divci.subresourceRange.levelCount = 1;
    divci.subresourceRange.layerCount = 1;
    if (vk.CreateImageView(device, &divci, nullptr, &depth_view) != VK_SUCCESS) return false;

    if (!render_pass) {
        VkAttachmentDescription atts[2]{};
        atts[0].format         = swapchain_format;
        atts[0].samples        = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[0].storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[0].initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout    = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        atts[1].format         = VK_FORMAT_D32_SFLOAT;
        atts[1].samples        = VK_SAMPLE_COUNT_1_BIT;
        atts[1].loadOp         = VK_ATTACHMENT_LOAD_OP_CLEAR;
        atts[1].storeOp        = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[1].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[1].initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[1].finalLayout    = VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;

        VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkAttachmentReference depth_ref{1, VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL};

        VkSubpassDescription sub{};
        sub.pipelineBindPoint       = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount    = 1;
        sub.pColorAttachments       = &color_ref;
        sub.pDepthStencilAttachment = &depth_ref;

        VkSubpassDependency dep{};
        dep.srcSubpass    = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass    = 0;
        dep.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{};
        rpci.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 2;
        rpci.pAttachments    = atts;
        rpci.subpassCount    = 1;
        rpci.pSubpasses      = &sub;
        rpci.dependencyCount = 1;
        rpci.pDependencies   = &dep;
        if (vk.CreateRenderPass(device, &rpci, nullptr, &render_pass) != VK_SUCCESS) return false;
    }

    framebuffers.resize(sc_count);
    for (u32 i = 0; i < sc_count; ++i) {
        VkImageView views[2] = {swap_views[i], depth_view};
        VkFramebufferCreateInfo fbci{};
        fbci.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass      = render_pass;
        fbci.attachmentCount = 2;
        fbci.pAttachments    = views;
        fbci.width           = extent.width;
        fbci.height          = extent.height;
        fbci.layers          = 1;
        if (vk.CreateFramebuffer(device, &fbci, nullptr, &framebuffers[i]) != VK_SUCCESS) return false;
    }
    return true;
}

void RendererVk::destroy_swapchain_and_targets() {
    for (auto fb : framebuffers) vk.DestroyFramebuffer(device, fb, nullptr);
    framebuffers.clear();
    if (depth_view)  { vk.DestroyImageView(device, depth_view, nullptr);  depth_view  = VK_NULL_HANDLE; }
    if (depth_image) { vk.DestroyImage(device, depth_image, nullptr);     depth_image = VK_NULL_HANDLE; }
    if (depth_mem)   { vk.FreeMemory(device, depth_mem, nullptr);         depth_mem   = VK_NULL_HANDLE; }
    for (auto v : swap_views) vk.DestroyImageView(device, v, nullptr);
    swap_views.clear();
    swap_images.clear();
    if (swapchain)   { vk.DestroySwapchainKHR(device, swapchain, nullptr); swapchain = VK_NULL_HANDLE; }
}

bool RendererVk::create_pipeline() {
    VkShaderModuleCreateInfo vsci{};
    vsci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    vsci.codeSize = sizeof(kM0GreyboxVsSpv);
    vsci.pCode    = kM0GreyboxVsSpv;
    VkShaderModule vs_mod = VK_NULL_HANDLE;
    if (vk.CreateShaderModule(device, &vsci, nullptr, &vs_mod) != VK_SUCCESS) return false;

    VkShaderModuleCreateInfo fsci{};
    fsci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
    fsci.codeSize = sizeof(kM0GreyboxFsSpv);
    fsci.pCode    = kM0GreyboxFsSpv;
    VkShaderModule fs_mod = VK_NULL_HANDLE;
    if (vk.CreateShaderModule(device, &fsci, nullptr, &fs_mod) != VK_SUCCESS) {
        vk.DestroyShaderModule(device, vs_mod, nullptr);
        return false;
    }

    VkPipelineShaderStageCreateInfo stages[2]{};
    stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
    stages[0].module = vs_mod;
    stages[0].pName  = "main";

    stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
    stages[1].module = fs_mod;
    stages[1].pName  = "main";

    VkVertexInputBindingDescription bind{};
    bind.binding   = 0;
    bind.stride    = sizeof(GreyboxVertex);
    bind.inputRate = VK_VERTEX_INPUT_RATE_VERTEX;

    VkVertexInputAttributeDescription attrs[4]{};
    attrs[0] = {0, 0, VK_FORMAT_R32G32B32_SFLOAT, 0};
    attrs[1] = {1, 0, VK_FORMAT_R32G32B32_SFLOAT, 12};
    attrs[2] = {2, 0, VK_FORMAT_R32G32B32_SFLOAT, 24};
    attrs[3] = {3, 0, VK_FORMAT_R32_SFLOAT,       36};

    VkPipelineVertexInputStateCreateInfo vi{};
    vi.sType                           = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
    vi.vertexBindingDescriptionCount   = 1;
    vi.pVertexBindingDescriptions      = &bind;
    vi.vertexAttributeDescriptionCount = 4;
    vi.pVertexAttributeDescriptions    = attrs;

    VkPipelineInputAssemblyStateCreateInfo ia{};
    ia.sType    = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO;
    ia.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;

    VkPipelineViewportStateCreateInfo vp{};
    vp.sType         = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO;
    vp.viewportCount = 1;
    vp.scissorCount  = 1;

    VkPipelineRasterizationStateCreateInfo rs{};
    rs.sType       = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO;
    rs.polygonMode = VK_POLYGON_MODE_FILL;
    rs.cullMode    = VK_CULL_MODE_BACK_BIT;
    rs.frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE;
    rs.lineWidth   = 1.0f;

    VkPipelineMultisampleStateCreateInfo ms{};
    ms.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
    ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

    // Reverse-Z infinite far plane depth test!
    VkPipelineDepthStencilStateCreateInfo ds{};
    ds.sType            = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
    ds.depthTestEnable  = VK_TRUE;
    ds.depthWriteEnable = VK_TRUE;
    ds.depthCompareOp   = VK_COMPARE_OP_GREATER_OR_EQUAL;

    VkPipelineColorBlendAttachmentState cba{};
    cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                         VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;

    VkPipelineColorBlendStateCreateInfo cb{};
    cb.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
    cb.attachmentCount = 1;
    cb.pAttachments    = &cba;

    VkDynamicState dyn_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    VkPipelineDynamicStateCreateInfo dyn{};
    dyn.sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
    dyn.dynamicStateCount = 2;
    dyn.pDynamicStates    = dyn_states;

    VkPushConstantRange pcr{};
    pcr.stageFlags = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;
    pcr.offset     = 0;
    pcr.size       = sizeof(PushConstants);

    VkPipelineLayoutCreateInfo plci{};
    plci.sType                  = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
    plci.pushConstantRangeCount = 1;
    plci.pPushConstantRanges    = &pcr;
    if (vk.CreatePipelineLayout(device, &plci, nullptr, &pipeline_layout) != VK_SUCCESS) {
        vk.DestroyShaderModule(device, vs_mod, nullptr);
        vk.DestroyShaderModule(device, fs_mod, nullptr);
        return false;
    }

    VkGraphicsPipelineCreateInfo gpci{};
    gpci.sType               = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO;
    gpci.stageCount          = 2;
    gpci.pStages             = stages;
    gpci.pVertexInputState   = &vi;
    gpci.pInputAssemblyState = &ia;
    gpci.pViewportState      = &vp;
    gpci.pRasterizationState = &rs;
    gpci.pMultisampleState   = &ms;
    gpci.pDepthStencilState  = &ds;
    gpci.pColorBlendState    = &cb;
    gpci.pDynamicState       = &dyn;
    gpci.layout              = pipeline_layout;
    gpci.renderPass          = render_pass;

    VkResult res = vk.CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &pipeline);
    vk.DestroyShaderModule(device, vs_mod, nullptr);
    vk.DestroyShaderModule(device, fs_mod, nullptr);
    return res == VK_SUCCESS;
}

bool RendererVk::upload_static_level(const std::vector<GreyboxVertex>& verts, const std::vector<u32>& indices) {
    vk.DeviceWaitIdle(device);
    static_index_count = static_cast<u32>(indices.size());
    VkDeviceSize vb_sz = verts.size() * sizeof(GreyboxVertex);
    VkDeviceSize ib_sz = indices.size() * sizeof(u32);
    if (!create_buffer(vb_sz, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       static_vb, true)) return false;
    if (!create_buffer(ib_sz, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       static_ib, true)) return false;
    if (vb_sz > 0) std::memcpy(static_vb.map, verts.data(), static_cast<std::size_t>(vb_sz));
    if (ib_sz > 0) std::memcpy(static_ib.map, indices.data(), static_cast<std::size_t>(ib_sz));
    return true;
}

bool RendererVk::draw_frame(
    const PlatformWindow& win,
    const Config& cfg,
    LevelMode mode,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    const std::vector<GreyboxVertex>& dyn_verts,
    const std::vector<u32>& dyn_indices) {
    if (win.width == 0 || win.height == 0) return true;

    vk.WaitForFences(device, 1, &in_flight[frame_idx], VK_TRUE, UINT64_MAX);

    u32 img_idx = 0;
    VkResult acq = vk.AcquireNextImageKHR(device, swapchain, UINT64_MAX, img_avail[frame_idx], VK_NULL_HANDLE, &img_idx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        vk.DeviceWaitIdle(device);
        destroy_swapchain_and_targets();
        return create_swapchain_and_targets(win.width, win.height, cfg);
    }
    if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return false;

    vk.ResetFences(device, 1, &in_flight[frame_idx]);

    // Upload dynamic targets + pulse tracer + floating center aiming reticle.
    u32 dyn_icount = 0;
    {
        std::vector<GreyboxVertex> dverts = dyn_verts;
        std::vector<u32> didxs = dyn_indices;
        Vec3 ret = cam_pos + cam_rot.forward() * 1.4f;
        f32 rsz = 0.011f;
        append_box_mesh(dverts, didxs, ret - Vec3{rsz, rsz, rsz}, ret + Vec3{rsz, rsz, rsz}, {0.95f, 1.0f, 1.0f}, 12.0f);

        VkDeviceSize vsz = min_val(static_cast<VkDeviceSize>(dverts.size() * sizeof(GreyboxVertex)), dyn_vb[frame_idx].size);
        VkDeviceSize isz = min_val(static_cast<VkDeviceSize>(didxs.size() * sizeof(u32)), dyn_ib[frame_idx].size);
        if (vsz > 0) std::memcpy(dyn_vb[frame_idx].map, dverts.data(), static_cast<std::size_t>(vsz));
        if (isz > 0) std::memcpy(dyn_ib[frame_idx].map, didxs.data(), static_cast<std::size_t>(isz));
        dyn_icount = static_cast<u32>(isz / sizeof(u32));
    }

    VkCommandBuffer cmd = cmd_bufs[frame_idx];
    vk.ResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo cbi{};
    cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    vk.BeginCommandBuffer(cmd, &cbi);

    // Distinct clear skies matching the two locked lighting moods!
    VkClearValue clears[2]{};
    if (mode == LevelMode::OnFootFPS) {
        // Crisp polar blue/cyan aurora sky
        clears[0].color = {{0.025f, 0.085f, 0.19f, 1.0f}};
    } else {
        // Bright snowy moonlit cobalt-silver sky
        clears[0].color = {{0.055f, 0.135f, 0.28f, 1.0f}};
    }
    clears[1].depthStencil = {0.0f, 0};  // Reverse-Z clears to 0.0!

    VkRenderPassBeginInfo rpbi{};
    rpbi.sType             = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
    rpbi.renderPass        = render_pass;
    rpbi.framebuffer       = framebuffers[img_idx];
    rpbi.renderArea.extent = extent;
    rpbi.clearValueCount   = 2;
    rpbi.pClearValues      = clears;
    vk.CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

    vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline);

    VkViewport vp{};
    vp.width    = static_cast<f32>(extent.width);
    vp.height   = static_cast<f32>(extent.height);
    vp.minDepth = 0.0f;
    vp.maxDepth = 1.0f;
    vk.CmdSetViewport(cmd, 0, 1, &vp);

    VkRect2D sc{{0, 0}, extent};
    vk.CmdSetScissor(cmd, 0, 1, &sc);

    f32 aspect = static_cast<f32>(extent.width) / static_cast<f32>(extent.height);
    f32 fov    = (mode == LevelMode::OnFootFPS) ? cfg.fov_fps : cfg.fov_6dof;
    Mat4 proj  = Mat4::perspective_vk_reverse_z(fov, aspect, 0.08f);
    Mat4 view  = Mat4::view_from_pos_quat(cam_pos, cam_rot);

    PushConstants pc{};
    pc.view_proj    = proj * view;
    pc.cam_pos_time = Vec4(cam_pos, sim_time);
    u32 peak10      = clamp_val(cfg.hdr_peak_nits / 10u, 20u, 400u);
    pc.flags_pad[0] =
        (mode == LevelMode::Flight6DoF ? 1u : 0u) |
        ((output_mode & 3u) << 1u) |
        ((peak10 & 0x1FFFu) << 3u);

    vk.CmdPushConstants(cmd, pipeline_layout,
                        VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT,
                        0, sizeof(PushConstants), &pc);

    VkDeviceSize zero = 0;
    if (static_index_count > 0 && static_vb.buf && static_ib.buf) {
        vk.CmdBindVertexBuffers(cmd, 0, 1, &static_vb.buf, &zero);
        vk.CmdBindIndexBuffer(cmd, static_ib.buf, 0, VK_INDEX_TYPE_UINT32);
        vk.CmdDrawIndexed(cmd, static_index_count, 1, 0, 0, 0);
    }
    if (dyn_icount > 0) {
        vk.CmdBindVertexBuffers(cmd, 0, 1, &dyn_vb[frame_idx].buf, &zero);
        vk.CmdBindIndexBuffer(cmd, dyn_ib[frame_idx].buf, 0, VK_INDEX_TYPE_UINT32);
        vk.CmdDrawIndexed(cmd, dyn_icount, 1, 0, 0, 0);
    }

    vk.CmdEndRenderPass(cmd);
    vk.EndCommandBuffer(cmd);

    VkPipelineStageFlags wait_stage = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    VkSubmitInfo si{};
    si.sType                = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.waitSemaphoreCount   = 1;
    si.pWaitSemaphores      = &img_avail[frame_idx];
    si.pWaitDstStageMask    = &wait_stage;
    si.commandBufferCount   = 1;
    si.pCommandBuffers      = &cmd;
    si.signalSemaphoreCount = 1;
    si.pSignalSemaphores    = &render_done[frame_idx];
    if (vk.QueueSubmit(graphics_queue, 1, &si, in_flight[frame_idx]) != VK_SUCCESS) return false;

    VkPresentInfoKHR pi{};
    pi.sType              = VK_STRUCTURE_TYPE_PRESENT_INFO_KHR;
    pi.waitSemaphoreCount = 1;
    pi.pWaitSemaphores    = &render_done[frame_idx];
    pi.swapchainCount     = 1;
    pi.pSwapchains        = &swapchain;
    pi.pImageIndices      = &img_idx;
    VkResult pres = vk.QueuePresentKHR(graphics_queue, &pi);
    if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR || win.resized) {
        vk.DeviceWaitIdle(device);
        destroy_swapchain_and_targets();
        create_swapchain_and_targets(win.width, win.height, cfg);
    }

    frame_idx = (frame_idx + 1) % kMaxFramesInFlight;
    return true;
}

void RendererVk::shutdown() {
    if (device) {
        vk.DeviceWaitIdle(device);
        destroy_buffer(static_vb);
        destroy_buffer(static_ib);
        for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
            destroy_buffer(dyn_vb[i]);
            destroy_buffer(dyn_ib[i]);
            if (img_avail[i])   vk.DestroySemaphore(device, img_avail[i], nullptr);
            if (render_done[i]) vk.DestroySemaphore(device, render_done[i], nullptr);
            if (in_flight[i])   vk.DestroyFence(device, in_flight[i], nullptr);
        }
        if (pipeline)        vk.DestroyPipeline(device, pipeline, nullptr);
        if (pipeline_layout) vk.DestroyPipelineLayout(device, pipeline_layout, nullptr);
        destroy_swapchain_and_targets();
        if (render_pass)     vk.DestroyRenderPass(device, render_pass, nullptr);
        if (cmd_pool)        vk.DestroyCommandPool(device, cmd_pool, nullptr);
        vk.DestroyDevice(device, nullptr);
        device = VK_NULL_HANDLE;
    }
    if (surface && instance) {
        vk.DestroySurfaceKHR(instance, surface, nullptr);
        surface = VK_NULL_HANDLE;
    }
    if (instance) {
        vk.DestroyInstance(instance, nullptr);
        instance = VK_NULL_HANDLE;
    }
    vk_unload(vk);
}

}  // namespace cd

#endif  // _WIN32
