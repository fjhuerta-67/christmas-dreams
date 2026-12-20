#pragma once

#include <vector>
#include "core/config.h"
#include "core/math.h"
#include "gfx/gpu_types.h"
#include "gfx/mesh_batches.h"
#include "platform/platform.h"
#include "gfx/vk_loader.h"

namespace cd {

struct GpuBuffer {
    VkBuffer       buf  = VK_NULL_HANDLE;
    VkDeviceMemory mem  = VK_NULL_HANDLE;
    void*          map  = nullptr;
    VkDeviceSize   size = 0;
};

struct RendererVk {
    static constexpr bool flip_y = true;
    static constexpr u32 kMaxFramesInFlight = 2;

    VkApi            vk{};
    VkInstance       instance        = VK_NULL_HANDLE;
    VkSurfaceKHR     surface         = VK_NULL_HANDLE;
    VkPhysicalDevice phys_dev        = VK_NULL_HANDLE;
    VkDevice         device          = VK_NULL_HANDLE;
    VkQueue          graphics_queue  = VK_NULL_HANDLE;
    u32              graphics_family = 0;

    bool has_colorspace_ext = false;
    bool has_hdr_meta_ext   = false;
    bool has_aniso          = false;
    f32  max_aniso          = 1.0f;
    u32  max_tex_dim        = 4096;
    u32  output_mode        = 0;  // 0=linear->sRGB RT, 1=HDR10 PQ, 2=scRGB linear, 3=manual sRGB
    char gpu_name[128]      = {};
    char last_error[512]    = {};

    VkSwapchainKHR             swapchain        = VK_NULL_HANDLE;
    VkFormat                   swapchain_format = VK_FORMAT_B8G8R8A8_SRGB;
    VkFormat                   post_rp_format   = VK_FORMAT_UNDEFINED;
    VkColorSpaceKHR            swapchain_cs     = VK_COLOR_SPACE_SRGB_NONLINEAR_KHR;
    VkExtent2D                 extent           = {1280, 720};
    VkExtent2D                 hdr_extent       = {1280, 720};
    HdrMode                    applied_hdr_mode   = HdrMode::Auto;
    TexFilterMode              applied_tex_filter = TexFilterMode::Aniso16x;
    bool                       applied_uncapped   = false;
    std::vector<VkImage>       swap_images;
    std::vector<VkImageView>   swap_views;
    std::vector<VkFramebuffer> post_fbs;

    // Offscreen Linear 16-bit HDR scene target + Reverse-Z depth!
    VkImage        hdr_image   = VK_NULL_HANDLE;
    VkDeviceMemory hdr_mem     = VK_NULL_HANDLE;
    VkImageView    hdr_view    = VK_NULL_HANDLE;
    VkImage        depth_image = VK_NULL_HANDLE;
    VkDeviceMemory depth_mem   = VK_NULL_HANDLE;
    VkImageView    depth_view  = VK_NULL_HANDLE;
    VkFramebuffer  hdr_fb      = VK_NULL_HANDLE;
    VkSampler      linear_samp = VK_NULL_HANDLE;      // Post-process CLAMP_TO_EDGE linear sampler
    VkSampler      pbr_samps[3]{};                    // 0=Bilinear, 1=Trilinear, 2=Trilinear+16x Aniso (REPEAT!)

    // Startup-baked multi-threaded 512x512 Procedural PBR Texture Atlases (0 bytes on disk!)
    VkImage        proc_albedo_img  = VK_NULL_HANDLE;
    VkDeviceMemory proc_albedo_mem  = VK_NULL_HANDLE;
    VkImageView    proc_albedo_view = VK_NULL_HANDLE;
    VkImage        proc_nrm_img     = VK_NULL_HANDLE;
    VkDeviceMemory proc_nrm_mem     = VK_NULL_HANDLE;
    VkImageView    proc_nrm_view    = VK_NULL_HANDLE;

    VkRenderPass          hdr_render_pass  = VK_NULL_HANDLE;
    VkRenderPass          post_render_pass = VK_NULL_HANDLE;
    VkDescriptorSetLayout desc_layout      = VK_NULL_HANDLE;
    VkDescriptorPool      desc_pool        = VK_NULL_HANDLE;
    VkDescriptorSet       desc_sets[kMaxFramesInFlight]{};
    VkPipelineLayout      pipeline_layout  = VK_NULL_HANDLE;
    VkPipeline            sky_pipeline     = VK_NULL_HANDLE;
    VkPipeline            pbr_pipeline     = VK_NULL_HANDLE;
    VkPipeline            post_pipeline    = VK_NULL_HANDLE;
    VkPipeline            ui_pipeline      = VK_NULL_HANDLE;

    VkCommandPool   cmd_pool = VK_NULL_HANDLE;
    VkCommandBuffer cmd_bufs[kMaxFramesInFlight]{};
    VkSemaphore     img_avail[kMaxFramesInFlight]{};
    VkSemaphore     render_done[kMaxFramesInFlight]{};
    VkFence         in_flight[kMaxFramesInFlight]{};
    u32             frame_idx = 0;

    GpuBuffer static_vb{};
    GpuBuffer static_ib{};
    StaticMeshBatches static_batches;

    GpuBuffer dyn_vb[kMaxFramesInFlight]{};
    GpuBuffer dyn_ib[kMaxFramesInFlight]{};
    GpuBuffer ui_vb[kMaxFramesInFlight]{};
    GpuBuffer ubo_buf[kMaxFramesInFlight]{};

    bool init(const PlatformWindow& win, const Config& cfg);
    void shutdown();

    bool upload_static_level(const std::vector<PbrVertex>& verts, const std::vector<u32>& indices);
    bool draw_frame(
        const PlatformWindow& win,
        const Config& cfg,
        const SceneUniforms& uniforms,
        const std::vector<PbrVertex>& dyn_verts,
        const std::vector<u32>& dyn_indices,
        const std::vector<UiVertex>& ui_verts,
        bool* submitted = nullptr);  // False for skipped frames or swapchain rebuilds.

    const char* output_mode_label() const;

  private:
    bool create_swapchain_and_targets(u32 width, u32 height, const Config& cfg);
    void destroy_swapchain_and_targets();
    void update_descriptors();
    bool create_pipelines();
    u32  find_memory_type(u32 type_bits, VkMemoryPropertyFlags props) const;
    bool create_buffer(VkDeviceSize size, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, GpuBuffer& out, bool map);
    void destroy_buffer(GpuBuffer& buf);
    bool upload_pbr_array_mips(const std::vector<u8> mips[8][8], u32 base_size, u32 mip_levels, VkImage& img, VkDeviceMemory& mem, VkImageView& view);
};

}  // namespace cd
