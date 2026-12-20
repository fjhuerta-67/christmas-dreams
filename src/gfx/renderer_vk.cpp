#if defined(_WIN32) || defined(__linux__) || defined(__ANDROID__)

#include "core/lz_unpack.h"
#include "gfx/m1_shaders_spv.h"  // Auto-generated LZ4-HC packed SPIR-V from shaders/m1_christmas.slang
#include "gfx/proc_tex.h"
#include "gfx/renderer_vk.h"

#include <cstring>

namespace cd {

namespace {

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
#ifdef _WIN32
        VK_KHR_WIN32_SURFACE_EXTENSION_NAME,
#elif defined(__ANDROID__)
        VK_KHR_ANDROID_SURFACE_EXTENSION_NAME,
#elif defined(__linux__)
        VK_KHR_XLIB_SURFACE_EXTENSION_NAME,
#endif
    };
    has_colorspace_ext = has_ext(avail_inst_exts, VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);
    if (has_colorspace_ext) inst_exts.push_back(VK_EXT_SWAPCHAIN_COLOR_SPACE_EXTENSION_NAME);

    VkApplicationInfo app{};
    app.sType              = VK_STRUCTURE_TYPE_APPLICATION_INFO;
    app.pApplicationName   = "Christmas Dreams";
    app.applicationVersion = VK_MAKE_VERSION(0, 2, 0);
    app.pEngineName        = "ChristmasDreamsCore";
    app.engineVersion      = VK_MAKE_VERSION(0, 2, 0);
#ifdef __ANDROID__
    app.apiVersion         = VK_API_VERSION_1_1;
#else
    app.apiVersion         = VK_API_VERSION_1_2;
#endif

    VkInstanceCreateInfo ici{};
    ici.sType                   = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    ici.pApplicationInfo        = &app;
    ici.enabledExtensionCount   = static_cast<u32>(inst_exts.size());
    ici.ppEnabledExtensionNames = inst_exts.data();
    if (vk.CreateInstance(&ici, nullptr, &instance) != VK_SUCCESS) return fail("vkCreateInstance failed.");
    if (!vk_load_instance(vk, instance)) return fail("Failed to load Vulkan instance functions.");

#ifdef _WIN32
    VkWin32SurfaceCreateInfoKHR sci{};
    sci.sType     = VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR;
    sci.hinstance = static_cast<HINSTANCE>(win.native_instance);
    sci.hwnd      = static_cast<HWND>(win.native_handle);
    if (vk.CreateWin32SurfaceKHR(instance, &sci, nullptr, &surface) != VK_SUCCESS) return fail("vkCreateWin32SurfaceKHR failed.");
#elif defined(__ANDROID__)
    VkAndroidSurfaceCreateInfoKHR sci{};
    sci.sType  = VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR;
    sci.window = static_cast<ANativeWindow*>(win.native_handle);
    if (vk.CreateAndroidSurfaceKHR(instance, &sci, nullptr, &surface) != VK_SUCCESS) return fail("vkCreateAndroidSurfaceKHR failed.");
#elif defined(__linux__)
    VkXlibSurfaceCreateInfoKHR sci{};
    sci.sType  = VK_STRUCTURE_TYPE_XLIB_SURFACE_CREATE_INFO_KHR;
    sci.dpy    = static_cast<Display*>(win.native_instance);
    sci.window = static_cast<Window>(reinterpret_cast<std::uintptr_t>(win.native_handle));
    if (vk.CreateXlibSurfaceKHR(instance, &sci, nullptr, &surface) != VK_SUCCESS) return fail("vkCreateXlibSurfaceKHR failed.");
#endif

    u32 dev_count = 0;
    vk.EnumeratePhysicalDevices(instance, &dev_count, nullptr);
    if (dev_count == 0) {
        return fail("No Vulkan-compatible GPU found.\n\nParallels/VMs do not provide a Vulkan GPU driver. Use the Native macOS Metal build on Mac or a native Windows GPU driver.");
    }
    std::vector<VkPhysicalDevice> devs(dev_count);
    vk.EnumeratePhysicalDevices(instance, &dev_count, devs.data());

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
            max_tex_dim     = dp.limits.maxImageDimension2D;
            max_aniso       = min_val(16.0f, max_val(1.0f, dp.limits.maxSamplerAnisotropy));
            std::strncpy(gpu_name, dp.deviceName, sizeof(gpu_name) - 1);
            gpu_name[sizeof(gpu_name) - 1] = '\0';
        }
    }
    if (!phys_dev) return fail("No Vulkan graphics+present GPU found.");

    VkPhysicalDeviceFeatures avail_feats{};
    vk.GetPhysicalDeviceFeatures(phys_dev, &avail_feats);
    has_aniso = (avail_feats.samplerAnisotropy == VK_TRUE);
    if (!has_aniso) max_aniso = 1.0f;

    u32 dext_count = 0;
    vk.EnumerateDeviceExtensionProperties(phys_dev, nullptr, &dext_count, nullptr);
    std::vector<VkExtensionProperties> avail_dev_exts(dext_count);
    vk.EnumerateDeviceExtensionProperties(phys_dev, nullptr, &dext_count, avail_dev_exts.data());

    std::vector<const char*> dev_exts = {VK_KHR_SWAPCHAIN_EXTENSION_NAME};
    has_hdr_meta_ext = has_ext(avail_dev_exts, VK_EXT_HDR_METADATA_EXTENSION_NAME);
    if (has_hdr_meta_ext) dev_exts.push_back(VK_EXT_HDR_METADATA_EXTENSION_NAME);

    f32 qprio = 1.0f;
    VkDeviceQueueCreateInfo qci{};
    qci.sType            = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
    qci.queueFamilyIndex = graphics_family;
    qci.queueCount       = 1;
    qci.pQueuePriorities = &qprio;

    VkPhysicalDeviceFeatures enabled_feats{};
    if (has_aniso) enabled_feats.samplerAnisotropy = VK_TRUE;

    VkDeviceCreateInfo dci{};
    dci.sType                   = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
    dci.queueCreateInfoCount    = 1;
    dci.pQueueCreateInfos       = &qci;
    dci.enabledExtensionCount   = static_cast<u32>(dev_exts.size());
    dci.ppEnabledExtensionNames = dev_exts.data();
    dci.pEnabledFeatures        = &enabled_feats;
    if (vk.CreateDevice(phys_dev, &dci, nullptr, &device) != VK_SUCCESS) return fail("vkCreateDevice failed.");
    if (!vk_load_device(vk, device)) return fail("Failed to load Vulkan device functions.");

    vk.GetDeviceQueue(device, graphics_family, 0, &graphics_queue);

    VkCommandPoolCreateInfo cpci{};
    cpci.sType            = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
    cpci.flags            = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    cpci.queueFamilyIndex = graphics_family;
    if (vk.CreateCommandPool(device, &cpci, nullptr, &cmd_pool) != VK_SUCCESS) return fail("vkCreateCommandPool failed.");

    VkCommandBufferAllocateInfo cbai{};
    cbai.sType              = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
    cbai.commandPool        = cmd_pool;
    cbai.level              = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    cbai.commandBufferCount = kMaxFramesInFlight;
    if (vk.AllocateCommandBuffers(device, &cbai, cmd_bufs) != VK_SUCCESS) return fail("vkAllocateCommandBuffers failed.");

    // Post-process sampler (CLAMP_TO_EDGE linear for HDR scene + FXAA/RCAS/SSAA)
    VkSamplerCreateInfo smpci{};
    smpci.sType        = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
    smpci.magFilter    = VK_FILTER_LINEAR;
    smpci.minFilter    = VK_FILTER_LINEAR;
    smpci.mipmapMode   = VK_SAMPLER_MIPMAP_MODE_NEAREST;
    smpci.addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    smpci.addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    smpci.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    if (vk.CreateSampler(device, &smpci, nullptr, &linear_samp) != VK_SUCCESS) return fail("vkCreateSampler failed.");

    // 3 Live-Switchable PBR Texture2DArray Samplers (REPEAT): 0=Bilinear, 1=Trilinear, 2=Trilinear+16x Aniso!
    for (u32 s = 0; s < 3u; ++s) {
        VkSamplerCreateInfo pci{};
        pci.sType            = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO;
        pci.magFilter        = VK_FILTER_LINEAR;
        pci.minFilter        = VK_FILTER_LINEAR;
        pci.mipmapMode       = (s == 0u) ? VK_SAMPLER_MIPMAP_MODE_NEAREST : VK_SAMPLER_MIPMAP_MODE_LINEAR;
        pci.addressModeU     = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        pci.addressModeV     = VK_SAMPLER_ADDRESS_MODE_REPEAT;
        pci.addressModeW     = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
        pci.minLod           = 0.0f;
        pci.maxLod           = (s == 0u) ? 0.0f : static_cast<f32>(PbrTextureArrayMips::kMipLevels - 1u);
        pci.anisotropyEnable = (s == 2u && has_aniso) ? VK_TRUE : VK_FALSE;
        pci.maxAnisotropy    = (s == 2u && has_aniso) ? max_aniso : 1.0f;
        if (vk.CreateSampler(device, &pci, nullptr, &pbr_samps[s]) != VK_SUCCESS) return fail("vkCreateSampler(pbr) failed.");
    }
    applied_tex_filter = cfg.tex_filter;

    // Descriptor layout matching shaders/m1_christmas.slang:
    //   b0=UBO, t0=HDR scene, t1=proc_albedo 2DArray, t2=proc_nrm_rgh 2DArray, s0=linear_samp, s1=pbr_samp!
    VkDescriptorSetLayoutBinding bindings[6]{};
    bindings[0].binding         = 0;
    bindings[0].descriptorType  = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    bindings[0].descriptorCount = 1;
    bindings[0].stageFlags      = VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[1].binding         = 1;
    bindings[1].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[1].descriptorCount = 1;
    bindings[1].stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[2].binding         = 2;
    bindings[2].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[2].descriptorCount = 1;
    bindings[2].stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[3].binding         = 3;
    bindings[3].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    bindings[3].descriptorCount = 1;
    bindings[3].stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[4].binding         = 4;
    bindings[4].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLER;
    bindings[4].descriptorCount = 1;
    bindings[4].stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    bindings[5].binding         = 5;
    bindings[5].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLER;
    bindings[5].descriptorCount = 1;
    bindings[5].stageFlags      = VK_SHADER_STAGE_FRAGMENT_BIT;

    VkDescriptorSetLayoutCreateInfo dslci{};
    dslci.sType        = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
    dslci.bindingCount = 6;
    dslci.pBindings    = bindings;
    if (vk.CreateDescriptorSetLayout(device, &dslci, nullptr, &desc_layout) != VK_SUCCESS) return fail("vkCreateDescriptorSetLayout failed.");

    VkDescriptorPoolSize psizes[3]{
        {VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, kMaxFramesInFlight},
        {VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE,  kMaxFramesInFlight * 3u},
        {VK_DESCRIPTOR_TYPE_SAMPLER,        kMaxFramesInFlight * 2u},
    };
    VkDescriptorPoolCreateInfo dpci{};
    dpci.sType         = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
    dpci.maxSets       = kMaxFramesInFlight;
    dpci.poolSizeCount = 3;
    dpci.pPoolSizes    = psizes;
    if (vk.CreateDescriptorPool(device, &dpci, nullptr, &desc_pool) != VK_SUCCESS) return fail("vkCreateDescriptorPool failed.");

    VkDescriptorSetLayout layouts[kMaxFramesInFlight] = {desc_layout, desc_layout};
    VkDescriptorSetAllocateInfo dsai{};
    dsai.sType              = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
    dsai.descriptorPool     = desc_pool;
    dsai.descriptorSetCount = kMaxFramesInFlight;
    dsai.pSetLayouts        = layouts;
    if (vk.AllocateDescriptorSets(device, &dsai, desc_sets) != VK_SUCCESS) return fail("vkAllocateDescriptorSets failed.");

    VkSemaphoreCreateInfo smci{};
    smci.sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO;
    VkFenceCreateInfo fci{};
    fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
    fci.flags = VK_FENCE_CREATE_SIGNALED_BIT;
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        if (vk.CreateSemaphore(device, &smci, nullptr, &img_avail[i]) != VK_SUCCESS) return fail("vkCreateSemaphore failed.");
        if (vk.CreateSemaphore(device, &smci, nullptr, &render_done[i]) != VK_SUCCESS) return fail("vkCreateSemaphore failed.");
        if (vk.CreateFence(device, &fci, nullptr, &in_flight[i]) != VK_SUCCESS) return fail("vkCreateFence failed.");

        if (!create_buffer(kInitialDynamicVertexBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           dyn_vb[i], true)) return fail("Failed creating dynamic VB.");
        if (!create_buffer(kInitialDynamicIndexBytes, VK_BUFFER_USAGE_INDEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           dyn_ib[i], true)) return fail("Failed creating dynamic IB.");
        if (!create_buffer(kInitialUiBytes, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           ui_vb[i], true)) return fail("Failed creating 2D UI VB.");
        if (!create_buffer(sizeof(SceneUniforms), VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           ubo_buf[i], true)) return fail("Failed creating SceneUniforms UBO.");
    }

    // Multi-threaded startup procedural PBR texture array baking (8 seamless 128x128 layers x 8 Toksvig mips!).
    ProceduralAtlas atlas{};
    bake_christmas_texture_atlas(atlas);
    PbrTextureArrayMips arr_mips{};
    build_pbr_texture_array_mips(atlas, arr_mips);
    if (!upload_pbr_array_mips(arr_mips.albedo_mips, PbrTextureArrayMips::kBaseSize, PbrTextureArrayMips::kMipLevels,
                               proc_albedo_img, proc_albedo_mem, proc_albedo_view)) {
        return fail("Failed uploading procedural albedo 2DArray mipmaps to Vulkan.");
    }
    if (!upload_pbr_array_mips(arr_mips.normal_mips, PbrTextureArrayMips::kBaseSize, PbrTextureArrayMips::kMipLevels,
                               proc_nrm_img, proc_nrm_mem, proc_nrm_view)) {
        return fail("Failed uploading procedural normal 2DArray mipmaps to Vulkan.");
    }

    if (!create_swapchain_and_targets(win.width, win.height, cfg)) return fail("Failed to create Vulkan swapchain & HDR16F targets.");
    if (!create_pipelines()) return fail("Failed to create M1 Vulkan graphics pipelines.");
    return true;
}

bool RendererVk::upload_pbr_array_mips(
    const std::vector<u8> mips[8][8], u32 base_size, u32 mip_levels,
    VkImage& img, VkDeviceMemory& mem, VkImageView& view) {
    VkDeviceSize total_bytes = 0;
    for (u32 layer = 0; layer < 8u; ++layer) {
        for (u32 mip = 0; mip < mip_levels; ++mip) {
            total_bytes += static_cast<VkDeviceSize>(mips[layer][mip].size());
        }
    }
    GpuBuffer staging{};
    if (!create_buffer(total_bytes, VK_BUFFER_USAGE_TRANSFER_SRC_BIT,
                       VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                       staging, true)) {
        return false;
    }

    std::vector<VkBufferImageCopy> copies;
    copies.reserve(8u * mip_levels);
    VkDeviceSize offset = 0;
    u8* dst = static_cast<u8*>(staging.map);
    for (u32 layer = 0; layer < 8u; ++layer) {
        for (u32 mip = 0; mip < mip_levels; ++mip) {
            const auto& src = mips[layer][mip];
            u32 dim = max_val(1u, base_size >> mip);
            std::memcpy(dst + offset, src.data(), src.size());
            VkBufferImageCopy reg{};
            reg.bufferOffset                    = offset;
            reg.imageSubresource.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
            reg.imageSubresource.mipLevel       = mip;
            reg.imageSubresource.baseArrayLayer = layer;
            reg.imageSubresource.layerCount     = 1;
            reg.imageExtent                     = {dim, dim, 1};
            copies.push_back(reg);
            offset += static_cast<VkDeviceSize>(src.size());
        }
    }

    VkImageCreateInfo ici{};
    ici.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
    ici.imageType     = VK_IMAGE_TYPE_2D;
    ici.format        = VK_FORMAT_R8G8B8A8_UNORM;
    ici.extent        = {base_size, base_size, 1};
    ici.mipLevels     = mip_levels;
    ici.arrayLayers   = 8;
    ici.samples       = VK_SAMPLE_COUNT_1_BIT;
    ici.tiling        = VK_IMAGE_TILING_OPTIMAL;
    ici.usage         = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
    ici.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    if (vk.CreateImage(device, &ici, nullptr, &img) != VK_SUCCESS) {
        destroy_buffer(staging);
        return false;
    }

    VkMemoryRequirements req{};
    vk.GetImageMemoryRequirements(device, img, &req);
    VkMemoryAllocateInfo mai{};
    mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
    mai.allocationSize  = req.size;
    mai.memoryTypeIndex = find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
    if (vk.AllocateMemory(device, &mai, nullptr, &mem) != VK_SUCCESS) {
        destroy_buffer(staging);
        return false;
    }
    vk.BindImageMemory(device, img, mem, 0);

    VkImageViewCreateInfo ivci{};
    ivci.sType                           = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
    ivci.image                           = img;
    ivci.viewType                        = VK_IMAGE_VIEW_TYPE_2D_ARRAY;
    ivci.format                          = VK_FORMAT_R8G8B8A8_UNORM;
    ivci.subresourceRange.aspectMask     = VK_IMAGE_ASPECT_COLOR_BIT;
    ivci.subresourceRange.levelCount     = mip_levels;
    ivci.subresourceRange.layerCount     = 8;
    if (vk.CreateImageView(device, &ivci, nullptr, &view) != VK_SUCCESS) {
        destroy_buffer(staging);
        return false;
    }

    VkCommandBuffer cmd = cmd_bufs[0];
    vk.ResetCommandBuffer(cmd, 0);
    VkCommandBufferBeginInfo bi{};
    bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    vk.BeginCommandBuffer(cmd, &bi);

    VkImageMemoryBarrier to_dst{};
    to_dst.sType                       = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER;
    to_dst.oldLayout                   = VK_IMAGE_LAYOUT_UNDEFINED;
    to_dst.newLayout                   = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_dst.srcQueueFamilyIndex         = VK_QUEUE_FAMILY_IGNORED;
    to_dst.dstQueueFamilyIndex         = VK_QUEUE_FAMILY_IGNORED;
    to_dst.image                       = img;
    to_dst.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    to_dst.subresourceRange.levelCount = mip_levels;
    to_dst.subresourceRange.layerCount = 8;
    to_dst.dstAccessMask               = VK_ACCESS_TRANSFER_WRITE_BIT;
    vk.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT,
                          0, 0, nullptr, 0, nullptr, 1, &to_dst);

    vk.CmdCopyBufferToImage(cmd, staging.buf, img, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
                            static_cast<u32>(copies.size()), copies.data());

    VkImageMemoryBarrier to_read = to_dst;
    to_read.oldLayout     = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    to_read.newLayout     = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    to_read.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    to_read.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;
    vk.CmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT,
                          0, 0, nullptr, 0, nullptr, 1, &to_read);

    vk.EndCommandBuffer(cmd);
    VkSubmitInfo si{};
    si.sType              = VK_STRUCTURE_TYPE_SUBMIT_INFO;
    si.commandBufferCount = 1;
    si.pCommandBuffers    = &cmd;
    vk.QueueSubmit(graphics_queue, 1, &si, VK_NULL_HANDLE);
    vk.QueueWaitIdle(graphics_queue);
    destroy_buffer(staging);
    return true;
}

void RendererVk::update_descriptors() {
    u32 sf = min_val(static_cast<u32>(applied_tex_filter), 2u);
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        VkDescriptorBufferInfo bi{ubo_buf[i].buf, 0, sizeof(SceneUniforms)};
        VkDescriptorImageInfo  ii_hdr{VK_NULL_HANDLE, hdr_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo  ii_alb{VK_NULL_HANDLE, proc_albedo_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo  ii_nrm{VK_NULL_HANDLE, proc_nrm_view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        VkDescriptorImageInfo  si_lin{linear_samp, VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};
        VkDescriptorImageInfo  si_pbr{pbr_samps[sf], VK_NULL_HANDLE, VK_IMAGE_LAYOUT_UNDEFINED};

        VkWriteDescriptorSet writes[6]{};
        writes[0].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[0].dstSet          = desc_sets[i];
        writes[0].dstBinding      = 0;
        writes[0].descriptorCount = 1;
        writes[0].descriptorType  = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
        writes[0].pBufferInfo     = &bi;

        writes[1].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[1].dstSet          = desc_sets[i];
        writes[1].dstBinding      = 1;
        writes[1].descriptorCount = 1;
        writes[1].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[1].pImageInfo      = &ii_hdr;

        writes[2].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[2].dstSet          = desc_sets[i];
        writes[2].dstBinding      = 2;
        writes[2].descriptorCount = 1;
        writes[2].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[2].pImageInfo      = &ii_alb;

        writes[3].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[3].dstSet          = desc_sets[i];
        writes[3].dstBinding      = 3;
        writes[3].descriptorCount = 1;
        writes[3].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
        writes[3].pImageInfo      = &ii_nrm;

        writes[4].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[4].dstSet          = desc_sets[i];
        writes[4].dstBinding      = 4;
        writes[4].descriptorCount = 1;
        writes[4].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[4].pImageInfo      = &si_lin;

        writes[5].sType           = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        writes[5].dstSet          = desc_sets[i];
        writes[5].dstBinding      = 5;
        writes[5].descriptorCount = 1;
        writes[5].descriptorType  = VK_DESCRIPTOR_TYPE_SAMPLER;
        writes[5].pImageInfo      = &si_pbr;

        vk.UpdateDescriptorSets(device, 6, writes, 0, nullptr);
    }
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
    const u32 scale_pct = clamp_val(cfg.render_scale_pct, 75u, 200u);
    const u32 max_w     = min_val(max_tex_dim, 7680u);
    const u32 max_h     = min_val(max_tex_dim, 4320u);
    hdr_extent.width    = clamp_val((cfg.window_width  * scale_pct + 50u) / 100u, 640u, max_w);
    hdr_extent.height   = clamp_val((cfg.window_height * scale_pct + 50u) / 100u, 360u, max_h);
    applied_hdr_mode    = cfg.hdr_mode;
    applied_tex_filter  = cfg.tex_filter;
    applied_uncapped    = (cfg.fps_cap == 0);

    u32 fmt_count = 0;
    vk.GetPhysicalDeviceSurfaceFormatsKHR(phys_dev, surface, &fmt_count, nullptr);
    std::vector<VkSurfaceFormatKHR> fmts(fmt_count);
    vk.GetPhysicalDeviceSurfaceFormatsKHR(phys_dev, surface, &fmt_count, fmts.data());

    VkSurfaceFormatKHR chosen = fmts[0];
    output_mode = 3;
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
        if (!matched) matched = pick_fmt(VK_FORMAT_R16G16B16A16_SFLOAT, VK_COLOR_SPACE_EXTENDED_SRGB_LINEAR_EXT, 2);
    }
    if (!matched) matched = pick_fmt(VK_FORMAT_B8G8R8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 0);
    if (!matched) matched = pick_fmt(VK_FORMAT_R8G8B8A8_SRGB, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 0);
    if (!matched) matched = pick_fmt(VK_FORMAT_R8G8B8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 3);
    if (!matched) matched = pick_fmt(VK_FORMAT_B8G8R8A8_UNORM, VK_COLOR_SPACE_SRGB_NONLINEAR_KHR, 3);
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
            if (pm == VK_PRESENT_MODE_IMMEDIATE_KHR) present_mode = pm;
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
    swci.compositeAlpha   = (caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR)
                                ? VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR
                                : ((caps.supportedCompositeAlpha & VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR)
                                       ? VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR
                                       : VK_COMPOSITE_ALPHA_PRE_MULTIPLIED_BIT_KHR);
    swci.presentMode      = present_mode;
    swci.clipped          = VK_TRUE;
    if (vk.CreateSwapchainKHR(device, &swci, nullptr, &swapchain) != VK_SUCCESS) return false;

    if (output_mode == 1 && has_hdr_meta_ext && vk.SetHdrMetadataEXT) {
        VkHdrMetadataEXT meta{};
        meta.sType                     = VK_STRUCTURE_TYPE_HDR_METADATA_EXT;
        meta.displayPrimaryRed         = {0.708f, 0.292f};
        meta.displayPrimaryGreen       = {0.170f, 0.797f};
        meta.displayPrimaryBlue        = {0.131f, 0.046f};
        meta.whitePoint                = {0.3127f, 0.3290f};
        meta.maxLuminance              = static_cast<f32>(cfg.hdr_peak_nits);
        meta.minLuminance              = 0.005f;
        meta.maxContentLightLevel      = static_cast<f32>(cfg.hdr_peak_nits);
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
        ivci.sType                       = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image                       = swap_images[i];
        ivci.viewType                    = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format                      = swapchain_format;
        ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.levelCount = 1;
        ivci.subresourceRange.layerCount = 1;
        if (vk.CreateImageView(device, &ivci, nullptr, &swap_views[i]) != VK_SUCCESS) return false;
    }

    // Offscreen Linear 16-bit HDR Image (RGBA16F).
    {
        VkImageCreateInfo hci{};
        hci.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        hci.imageType     = VK_IMAGE_TYPE_2D;
        hci.format        = VK_FORMAT_R16G16B16A16_SFLOAT;
        hci.extent        = {hdr_extent.width, hdr_extent.height, 1};
        hci.mipLevels     = 1;
        hci.arrayLayers   = 1;
        hci.samples       = VK_SAMPLE_COUNT_1_BIT;
        hci.tiling        = VK_IMAGE_TILING_OPTIMAL;
        hci.usage         = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_SAMPLED_BIT;
        hci.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
        if (vk.CreateImage(device, &hci, nullptr, &hdr_image) != VK_SUCCESS) return false;

        VkMemoryRequirements req{};
        vk.GetImageMemoryRequirements(device, hdr_image, &req);
        VkMemoryAllocateInfo mai{};
        mai.sType           = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        mai.allocationSize  = req.size;
        mai.memoryTypeIndex = find_memory_type(req.memoryTypeBits, VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT);
        if (vk.AllocateMemory(device, &mai, nullptr, &hdr_mem) != VK_SUCCESS) return false;
        if (vk.BindImageMemory(device, hdr_image, hdr_mem, 0) != VK_SUCCESS) return false;

        VkImageViewCreateInfo ivci{};
        ivci.sType                       = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO;
        ivci.image                       = hdr_image;
        ivci.viewType                    = VK_IMAGE_VIEW_TYPE_2D;
        ivci.format                      = VK_FORMAT_R16G16B16A16_SFLOAT;
        ivci.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
        ivci.subresourceRange.levelCount = 1;
        ivci.subresourceRange.layerCount = 1;
        if (vk.CreateImageView(device, &ivci, nullptr, &hdr_view) != VK_SUCCESS) return false;
    }

    // Reverse-Z D32_SFLOAT Depth Image.
    {
        VkImageCreateInfo dici{};
        dici.sType         = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO;
        dici.imageType     = VK_IMAGE_TYPE_2D;
        dici.format        = VK_FORMAT_D32_SFLOAT;
        dici.extent        = {hdr_extent.width, hdr_extent.height, 1};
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
    }

    // RenderPass 1: Offscreen RGBA16F HDR Scene + Reverse-Z Depth (transitions to SHADER_READ_ONLY_OPTIMAL!).
    if (!hdr_render_pass) {
        VkAttachmentDescription atts[2]{};
        atts[0].format         = VK_FORMAT_R16G16B16A16_SFLOAT;
        atts[0].samples        = VK_SAMPLE_COUNT_1_BIT;
        atts[0].loadOp         = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[0].storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
        atts[0].stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        atts[0].stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        atts[0].initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
        atts[0].finalLayout    = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;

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

        VkSubpassDependency deps[2]{};
        deps[0].srcSubpass    = VK_SUBPASS_EXTERNAL;
        deps[0].dstSubpass    = 0;
        deps[0].srcStageMask  = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[0].dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_EARLY_FRAGMENT_TESTS_BIT;
        deps[0].srcAccessMask = VK_ACCESS_SHADER_READ_BIT;
        deps[0].dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT;

        deps[1].srcSubpass    = 0;
        deps[1].dstSubpass    = VK_SUBPASS_EXTERNAL;
        deps[1].srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        deps[1].dstStageMask  = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        deps[1].srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
        deps[1].dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        VkRenderPassCreateInfo rpci{};
        rpci.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 2;
        rpci.pAttachments    = atts;
        rpci.subpassCount    = 1;
        rpci.pSubpasses      = &sub;
        rpci.dependencyCount = 2;
        rpci.pDependencies   = deps;
        if (vk.CreateRenderPass(device, &rpci, nullptr, &hdr_render_pass) != VK_SUCCESS) return false;
    }

    // RenderPass 2: HDR Post-Process (recreated live if HDR10 <-> SDR changes swapchain_format!).
    if (post_render_pass && post_rp_format != swapchain_format) {
        if (post_pipeline) { vk.DestroyPipeline(device, post_pipeline, nullptr); post_pipeline = VK_NULL_HANDLE; }
        if (ui_pipeline)   { vk.DestroyPipeline(device, ui_pipeline, nullptr);   ui_pipeline   = VK_NULL_HANDLE; }
        vk.DestroyRenderPass(device, post_render_pass, nullptr);
        post_render_pass = VK_NULL_HANDLE;
    }
    if (!post_render_pass) {
        VkAttachmentDescription att{};
        att.format         = swapchain_format;
        att.samples        = VK_SAMPLE_COUNT_1_BIT;
        att.loadOp         = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.storeOp        = VK_ATTACHMENT_STORE_OP_STORE;
        att.stencilLoadOp  = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
        att.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
        att.initialLayout  = VK_IMAGE_LAYOUT_UNDEFINED;
        att.finalLayout    = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;

        VkAttachmentReference color_ref{0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
        VkSubpassDescription sub{};
        sub.pipelineBindPoint    = VK_PIPELINE_BIND_POINT_GRAPHICS;
        sub.colorAttachmentCount = 1;
        sub.pColorAttachments    = &color_ref;

        VkSubpassDependency dep{};
        dep.srcSubpass    = VK_SUBPASS_EXTERNAL;
        dep.dstSubpass    = 0;
        dep.srcStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstStageMask  = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
        dep.dstAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;

        VkRenderPassCreateInfo rpci{};
        rpci.sType           = VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO;
        rpci.attachmentCount = 1;
        rpci.pAttachments    = &att;
        rpci.subpassCount    = 1;
        rpci.pSubpasses      = &sub;
        rpci.dependencyCount = 1;
        rpci.pDependencies   = &dep;
        if (vk.CreateRenderPass(device, &rpci, nullptr, &post_render_pass) != VK_SUCCESS) return false;
        post_rp_format = swapchain_format;
    }

    // Framebuffer for Pass 1 (HDR16F + Depth at configured Video Resolution!)
    {
        VkImageView views[2] = {hdr_view, depth_view};
        VkFramebufferCreateInfo fbci{};
        fbci.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass      = hdr_render_pass;
        fbci.attachmentCount = 2;
        fbci.pAttachments    = views;
        fbci.width           = hdr_extent.width;
        fbci.height          = hdr_extent.height;
        fbci.layers          = 1;
        if (vk.CreateFramebuffer(device, &fbci, nullptr, &hdr_fb) != VK_SUCCESS) return false;
    }

    // Framebuffers for Pass 2 (Swapchain images)
    post_fbs.resize(sc_count);
    for (u32 i = 0; i < sc_count; ++i) {
        VkFramebufferCreateInfo fbci{};
        fbci.sType           = VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO;
        fbci.renderPass      = post_render_pass;
        fbci.attachmentCount = 1;
        fbci.pAttachments    = &swap_views[i];
        fbci.width           = extent.width;
        fbci.height          = extent.height;
        fbci.layers          = 1;
        if (vk.CreateFramebuffer(device, &fbci, nullptr, &post_fbs[i]) != VK_SUCCESS) return false;
    }

    update_descriptors();
    if (pipeline_layout && (!post_pipeline || !ui_pipeline)) {
        if (!create_pipelines()) return false;
    }
    return true;
}

void RendererVk::destroy_swapchain_and_targets() {
    for (auto fb : post_fbs) vk.DestroyFramebuffer(device, fb, nullptr);
    post_fbs.clear();
    if (hdr_fb)      { vk.DestroyFramebuffer(device, hdr_fb, nullptr);    hdr_fb      = VK_NULL_HANDLE; }
    if (hdr_view)    { vk.DestroyImageView(device, hdr_view, nullptr);    hdr_view    = VK_NULL_HANDLE; }
    if (hdr_image)   { vk.DestroyImage(device, hdr_image, nullptr);       hdr_image   = VK_NULL_HANDLE; }
    if (hdr_mem)     { vk.FreeMemory(device, hdr_mem, nullptr);           hdr_mem     = VK_NULL_HANDLE; }
    if (depth_view)  { vk.DestroyImageView(device, depth_view, nullptr);  depth_view  = VK_NULL_HANDLE; }
    if (depth_image) { vk.DestroyImage(device, depth_image, nullptr);     depth_image = VK_NULL_HANDLE; }
    if (depth_mem)   { vk.FreeMemory(device, depth_mem, nullptr);         depth_mem   = VK_NULL_HANDLE; }
    for (auto v : swap_views) vk.DestroyImageView(device, v, nullptr);
    swap_views.clear();
    swap_images.clear();
    if (swapchain)   { vk.DestroySwapchainKHR(device, swapchain, nullptr); swapchain = VK_NULL_HANDLE; }
}

bool RendererVk::create_pipelines() {
    if (!pipeline_layout) {
        VkPipelineLayoutCreateInfo plci{};
        plci.sType          = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.setLayoutCount = 1;
        plci.pSetLayouts    = &desc_layout;
        if (vk.CreatePipelineLayout(device, &plci, nullptr, &pipeline_layout) != VK_SUCCESS) return false;
    }

    auto make_shader = [&](const unsigned int* words, std::size_t bytes) -> VkShaderModule {
        VkShaderModuleCreateInfo ci{};
        ci.sType    = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        ci.codeSize = bytes;
        ci.pCode    = words;
        VkShaderModule m = VK_NULL_HANDLE;
        vk.CreateShaderModule(device, &ci, nullptr, &m);
        return m;
    };

    // depth_mode: 0=off, 1=opaque Reverse-Z (GreaterEqual+write), 2=skybox-last Reverse-Z (Equal == 0.0, no write)
    auto make_pipe = [&](const unsigned int* vs_w, std::size_t vs_b,
                         const unsigned int* fs_w, std::size_t fs_b,
                         VkRenderPass rp, int vert_mode, int depth_mode, bool cull_back, bool alpha_blend,
                         VkPipeline& out_pipe) -> bool {
        VkShaderModule vs = make_shader(vs_w, vs_b);
        VkShaderModule fs = make_shader(fs_w, fs_b);
        if (!vs || !fs) {
            if (vs) vk.DestroyShaderModule(device, vs, nullptr);
            if (fs) vk.DestroyShaderModule(device, fs, nullptr);
            return false;
        }

        VkPipelineShaderStageCreateInfo stages[2]{};
        stages[0].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[0].stage  = VK_SHADER_STAGE_VERTEX_BIT;
        stages[0].module = vs;
        stages[0].pName  = "main";

        stages[1].sType  = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        stages[1].stage  = VK_SHADER_STAGE_FRAGMENT_BIT;
        stages[1].module = fs;
        stages[1].pName  = "main";

        VkVertexInputBindingDescription pbr_bind{0, sizeof(PbrVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription pbr_attrs[3] = {
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
            {2, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 32},
        };
        VkVertexInputBindingDescription ui_bind{0, sizeof(UiVertex), VK_VERTEX_INPUT_RATE_VERTEX};
        VkVertexInputAttributeDescription ui_attrs[2] = {
            {0, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 0},
            {1, 0, VK_FORMAT_R32G32B32A32_SFLOAT, 16},
        };
        VkPipelineVertexInputStateCreateInfo vi{};
        vi.sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO;
        if (vert_mode == 1) {
            vi.vertexBindingDescriptionCount   = 1;
            vi.pVertexBindingDescriptions      = &pbr_bind;
            vi.vertexAttributeDescriptionCount = 3;
            vi.pVertexAttributeDescriptions    = pbr_attrs;
        } else if (vert_mode == 2) {
            vi.vertexBindingDescriptionCount   = 1;
            vi.pVertexBindingDescriptions      = &ui_bind;
            vi.vertexAttributeDescriptionCount = 2;
            vi.pVertexAttributeDescriptions    = ui_attrs;
        }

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
        rs.cullMode    = cull_back ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE;
        rs.frontFace   = VK_FRONT_FACE_COUNTER_CLOCKWISE;
        rs.lineWidth   = 1.0f;

        VkPipelineMultisampleStateCreateInfo ms{};
        ms.sType                = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO;
        ms.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;

        VkPipelineDepthStencilStateCreateInfo ds{};
        ds.sType            = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO;
        ds.depthTestEnable  = (depth_mode != 0) ? VK_TRUE : VK_FALSE;
        ds.depthWriteEnable = (depth_mode == 1) ? VK_TRUE : VK_FALSE;
        ds.depthCompareOp   = (depth_mode == 2) ? VK_COMPARE_OP_EQUAL : VK_COMPARE_OP_GREATER_OR_EQUAL;

        VkPipelineColorBlendAttachmentState cba{};
        cba.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT |
                             VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
        if (alpha_blend) {
            cba.blendEnable         = VK_TRUE;
            cba.srcColorBlendFactor = VK_BLEND_FACTOR_SRC_ALPHA;
            cba.dstColorBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.colorBlendOp        = VK_BLEND_OP_ADD;
            cba.srcAlphaBlendFactor = VK_BLEND_FACTOR_ONE;
            cba.dstAlphaBlendFactor = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA;
            cba.alphaBlendOp        = VK_BLEND_OP_ADD;
        }
        VkPipelineColorBlendStateCreateInfo cb{};
        cb.sType           = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO;
        cb.attachmentCount = 1;
        cb.pAttachments    = &cba;

        VkDynamicState dyn_states[2] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
        VkPipelineDynamicStateCreateInfo dyn{};
        dyn.sType             = VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO;
        dyn.dynamicStateCount = 2;
        dyn.pDynamicStates    = dyn_states;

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
        gpci.renderPass          = rp;

        VkResult r = vk.CreateGraphicsPipelines(device, VK_NULL_HANDLE, 1, &gpci, nullptr, &out_pipe);
        vk.DestroyShaderModule(device, vs, nullptr);
        vk.DestroyShaderModule(device, fs, nullptr);
        return r == VK_SUCCESS;
    };

    // Demoscene Turbo #6: Unpack 4-byte-plane transposed LZ4-HC SPIR-V blob (<0.3 ms at startup!).
    std::vector<u8> spv_planes(kM1SpvRawSize, 0u);
    if (!lz4_unpack(kM1SpvPacked, sizeof(kM1SpvPacked), spv_planes.data(), kM1SpvRawSize)) {
        return false;
    }
    const u32 nwords = kM1SpvRawSize / 4u;
    std::vector<u32> spv_words(nwords, 0u);
    for (u32 i = 0; i < nwords; ++i) {
        spv_words[i] = static_cast<u32>(spv_planes[i])
                     | (static_cast<u32>(spv_planes[nwords + i]) << 8)
                     | (static_cast<u32>(spv_planes[nwords * 2u + i]) << 16)
                     | (static_cast<u32>(spv_planes[nwords * 3u + i]) << 24);
    }
    auto slice_ptr = [&](const PackedShaderSlice& s) -> const unsigned int* {
        return reinterpret_cast<const unsigned int*>(spv_words.data() + (s.offset / 4u));
    };

    if (!sky_pipeline  && !make_pipe(slice_ptr(kM1SkyVsSpv),  kM1SkyVsSpv.size,  slice_ptr(kM1SkyFsSpv),  kM1SkyFsSpv.size,  hdr_render_pass,  0, 2, false, false, sky_pipeline))  return false;
    if (!pbr_pipeline  && !make_pipe(slice_ptr(kM1PbrVsSpv),  kM1PbrVsSpv.size,  slice_ptr(kM1PbrFsSpv),  kM1PbrFsSpv.size,  hdr_render_pass,  1, 1, true,  false, pbr_pipeline))  return false;
    if (!post_pipeline && !make_pipe(slice_ptr(kM1PostVsSpv), kM1PostVsSpv.size, slice_ptr(kM1PostFsSpv), kM1PostFsSpv.size, post_render_pass, 0, 0, false, false, post_pipeline)) return false;
    if (!ui_pipeline   && !make_pipe(slice_ptr(kM1UiVsSpv),   kM1UiVsSpv.size,   slice_ptr(kM1UiFsSpv),   kM1UiFsSpv.size,   post_render_pass, 2, 0, false, true,  ui_pipeline))   return false;
    return true;
}

bool RendererVk::upload_static_level(const std::vector<PbrVertex>& verts, const std::vector<u32>& indices) {
    vk.DeviceWaitIdle(device);
    static_batches.build(verts, indices);
    VkDeviceSize vb_sz = verts.size() * sizeof(PbrVertex);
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
    const SceneUniforms& uniforms,
    const std::vector<PbrVertex>& dyn_verts,
    const std::vector<u32>& dyn_indices,
    const std::vector<UiVertex>& ui_verts,
    bool* submitted) {
    if (submitted) *submitted = false;
    if (win.width == 0 || win.height == 0) return true;

    const u32 scale_pct = clamp_val(cfg.render_scale_pct, 75u, 200u);
    const u32 target_w  = clamp_val((cfg.window_width  * scale_pct + 50u) / 100u, 640u, min_val(max_tex_dim, 7680u));
    const u32 target_h  = clamp_val((cfg.window_height * scale_pct + 50u) / 100u, 360u, min_val(max_tex_dim, 4320u));
    if (win.resized || cfg.hdr_mode != applied_hdr_mode ||
        (cfg.fps_cap == 0) != applied_uncapped ||
        hdr_extent.width != target_w || hdr_extent.height != target_h) {
        vk.DeviceWaitIdle(device);
        destroy_swapchain_and_targets();
        if (!create_swapchain_and_targets(win.width, win.height, cfg)) return false;
    } else if (cfg.tex_filter != applied_tex_filter) {
        vk.DeviceWaitIdle(device);
        applied_tex_filter = cfg.tex_filter;
        update_descriptors();
    }

    if (vk.WaitForFences(device, 1, &in_flight[frame_idx], VK_TRUE, UINT64_MAX) != VK_SUCCESS) return false;

    // This frame slot is idle. Grow before acquiring an image so allocation
    // failure cannot leave an acquired image or an unsignalled frame fence.
    auto ensure = [&](GpuBuffer& buffer, VkDeviceSize bytes, VkBufferUsageFlags usage) {
        if (bytes <= buffer.size) return true;
        GpuBuffer larger{};
        if (!create_buffer(max_val(bytes, buffer.size * 2), usage,
                           VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT,
                           larger, true)) {
            destroy_buffer(larger);
            return false;
        }
        destroy_buffer(buffer);
        buffer = larger;
        return true;
    };
    const auto vsz = dyn_verts.size() * sizeof(PbrVertex);
    const auto isz = dyn_indices.size() * sizeof(u32);
    const auto usz = ui_verts.size() * sizeof(UiVertex);
    if (!ensure(dyn_vb[frame_idx], vsz, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT) ||
        !ensure(dyn_ib[frame_idx], isz, VK_BUFFER_USAGE_INDEX_BUFFER_BIT) ||
        !ensure(ui_vb[frame_idx], usz, VK_BUFFER_USAGE_VERTEX_BUFFER_BIT)) return false;

    u32 img_idx = 0;
    VkResult acq = vk.AcquireNextImageKHR(device, swapchain, UINT64_MAX, img_avail[frame_idx], VK_NULL_HANDLE, &img_idx);
    if (acq == VK_ERROR_OUT_OF_DATE_KHR) {
        vk.DeviceWaitIdle(device);
        destroy_swapchain_and_targets();
        return create_swapchain_and_targets(win.width, win.height, cfg);
    }
    if (acq != VK_SUCCESS && acq != VK_SUBOPTIMAL_KHR) return false;

    vk.ResetFences(device, 1, &in_flight[frame_idx]);

    SceneUniforms u_frame = uniforms;
    u_frame.flags_pad[0] = (u_frame.flags_pad[0] & ~(3u << 1u)) | ((output_mode & 3u) << 1u);
    std::memcpy(ubo_buf[frame_idx].map, &u_frame, sizeof(SceneUniforms));

    const u32 dyn_icount = static_cast<u32>(dyn_indices.size());
    const u32 ui_vcount = static_cast<u32>(ui_verts.size());
    if (vsz) std::memcpy(dyn_vb[frame_idx].map, dyn_verts.data(), vsz);
    if (isz) std::memcpy(dyn_ib[frame_idx].map, dyn_indices.data(), isz);
    if (usz) std::memcpy(ui_vb[frame_idx].map, ui_verts.data(), usz);

    VkCommandBuffer cmd = cmd_bufs[frame_idx];
    vk.ResetCommandBuffer(cmd, 0);

    VkCommandBufferBeginInfo cbi{};
    cbi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
    vk.BeginCommandBuffer(cmd, &cbi);

    VkViewport vp_hdr{0.0f, 0.0f, static_cast<f32>(hdr_extent.width), static_cast<f32>(hdr_extent.height), 0.0f, 1.0f};
    VkRect2D   sc_hdr{{0, 0}, hdr_extent};
    VkViewport vp{0.0f, 0.0f, static_cast<f32>(extent.width), static_cast<f32>(extent.height), 0.0f, 1.0f};
    VkRect2D   sc{{0, 0}, extent};

    // ===== PASS 1: Offscreen Linear 16-bit HDR Scene at configured Video Resolution! =====
    {
        VkClearValue clears[2]{};
        clears[1].depthStencil = {0.0f, 0};  // Reverse-Z!
        VkRenderPassBeginInfo rpbi{};
        rpbi.sType             = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpbi.renderPass        = hdr_render_pass;
        rpbi.framebuffer       = hdr_fb;
        rpbi.renderArea.extent = hdr_extent;
        rpbi.clearValueCount   = 2;
        rpbi.pClearValues      = clears;
        vk.CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

        vk.CmdSetViewport(cmd, 0, 1, &vp_hdr);
        vk.CmdSetScissor(cmd, 0, 1, &sc_hdr);
        vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &desc_sets[frame_idx], 0, nullptr);

        // 1A: Draw Opaque 3D PBR World FIRST (writes Reverse-Z depth > 0.0 -> populates Hi-Z!)
        vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pbr_pipeline);
        VkDeviceSize zero = 0;
        if (static_vb.buf && static_ib.buf) {
            vk.CmdBindVertexBuffers(cmd, 0, 1, &static_vb.buf, &zero);
            vk.CmdBindIndexBuffer(cmd, static_ib.buf, 0, VK_INDEX_TYPE_UINT32);
            static_batches.draw_visible(u_frame, [&](u32 first, u32 count) {
                vk.CmdDrawIndexed(cmd, count, 1, first, 0, 0);
            });
        }
        if (dyn_icount > 0) {
            vk.CmdBindVertexBuffers(cmd, 0, 1, &dyn_vb[frame_idx].buf, &zero);
            vk.CmdBindIndexBuffer(cmd, dyn_ib[frame_idx].buf, 0, VK_INDEX_TYPE_UINT32);
            vk.CmdDrawIndexed(cmd, dyn_icount, 1, 0, 0, 0);
        }

        // 1B: Draw 10-Level C64 Procedural Skybox LAST (Reverse-Z Equal == 0.0 -> Early-Z skips 60-75% occluded sky!)
        vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, sky_pipeline);
        vk.CmdDraw(cmd, 3, 1, 0, 0);

        vk.CmdEndRenderPass(cmd);
    }

    // ===== PASS 2: HDR Bloom + Anamorphic Flares + AgX -> HDR10 / SDR Swapchain =====
    {
        VkRenderPassBeginInfo rpbi{};
        rpbi.sType             = VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO;
        rpbi.renderPass        = post_render_pass;
        rpbi.framebuffer       = post_fbs[img_idx];
        rpbi.renderArea.extent = extent;
        vk.CmdBeginRenderPass(cmd, &rpbi, VK_SUBPASS_CONTENTS_INLINE);

        vk.CmdSetViewport(cmd, 0, 1, &vp);
        vk.CmdSetScissor(cmd, 0, 1, &sc);
        vk.CmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, pipeline_layout, 0, 1, &desc_sets[frame_idx], 0, nullptr);
        vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, post_pipeline);
        vk.CmdDraw(cmd, 3, 1, 0, 0);

        if (ui_vcount > 0) {
            VkDeviceSize zero = 0;
            vk.CmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_GRAPHICS, ui_pipeline);
            vk.CmdBindVertexBuffers(cmd, 0, 1, &ui_vb[frame_idx].buf, &zero);
            vk.CmdDraw(cmd, ui_vcount, 1, 0, 0);
        }

        vk.CmdEndRenderPass(cmd);
    }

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
    if (submitted) *submitted = (pres == VK_SUCCESS || pres == VK_SUBOPTIMAL_KHR);
    if (pres == VK_ERROR_OUT_OF_DATE_KHR || pres == VK_SUBOPTIMAL_KHR) {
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
            destroy_buffer(ui_vb[i]);
            destroy_buffer(ubo_buf[i]);
            if (img_avail[i])   vk.DestroySemaphore(device, img_avail[i], nullptr);
            if (render_done[i]) vk.DestroySemaphore(device, render_done[i], nullptr);
            if (in_flight[i])   vk.DestroyFence(device, in_flight[i], nullptr);
        }
        if (sky_pipeline)     vk.DestroyPipeline(device, sky_pipeline, nullptr);
        if (pbr_pipeline)     vk.DestroyPipeline(device, pbr_pipeline, nullptr);
        if (post_pipeline)    vk.DestroyPipeline(device, post_pipeline, nullptr);
        if (ui_pipeline)      vk.DestroyPipeline(device, ui_pipeline, nullptr);
        if (pipeline_layout)  vk.DestroyPipelineLayout(device, pipeline_layout, nullptr);
        if (desc_pool)        vk.DestroyDescriptorPool(device, desc_pool, nullptr);
        if (desc_layout)      vk.DestroyDescriptorSetLayout(device, desc_layout, nullptr);
        if (proc_albedo_view) vk.DestroyImageView(device, proc_albedo_view, nullptr);
        if (proc_albedo_img)  vk.DestroyImage(device, proc_albedo_img, nullptr);
        if (proc_albedo_mem)  vk.FreeMemory(device, proc_albedo_mem, nullptr);
        if (proc_nrm_view)    vk.DestroyImageView(device, proc_nrm_view, nullptr);
        if (proc_nrm_img)     vk.DestroyImage(device, proc_nrm_img, nullptr);
        if (proc_nrm_mem)     vk.FreeMemory(device, proc_nrm_mem, nullptr);
        if (linear_samp)      vk.DestroySampler(device, linear_samp, nullptr);
        for (u32 s = 0; s < 3u; ++s) {
            if (pbr_samps[s]) vk.DestroySampler(device, pbr_samps[s], nullptr);
        }
        destroy_swapchain_and_targets();
        if (hdr_render_pass)  vk.DestroyRenderPass(device, hdr_render_pass, nullptr);
        if (post_render_pass) vk.DestroyRenderPass(device, post_render_pass, nullptr);
        if (cmd_pool)         vk.DestroyCommandPool(device, cmd_pool, nullptr);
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

#endif  // _WIN32 || __linux__ || __ANDROID__
