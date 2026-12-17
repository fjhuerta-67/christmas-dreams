#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <cstring>

#include "gfx/m0_shaders_metal.h"  // Auto-generated from shaders/m0_greybox.slang
#include "gfx/renderer_metal.h"

namespace cd {

namespace {

struct PushConstants {
    Mat4 view_proj;
    Vec4 cam_pos_time;
    u32  flags_pad[4];
};
static_assert(sizeof(PushConstants) == 96, "PushConstants must match Slang layout");

constexpr u32 kMaxFramesInFlight = 2;

struct MetalImpl {
    id<MTLDevice>              device         = nil;
    id<MTLCommandQueue>        queue          = nil;
    CAMetalLayer*              layer          = nil;
    id<MTLRenderPipelineState> pipeline       = nil;
    id<MTLDepthStencilState>   depth_state    = nil;
    id<MTLTexture>             depth_tex      = nil;
    u32                        depth_w        = 0;
    u32                        depth_h        = 0;

    id<MTLBuffer> static_vb = nil;
    id<MTLBuffer> static_ib = nil;
    u32           static_ic = 0;

    id<MTLBuffer> dyn_vb[kMaxFramesInFlight] = {};
    id<MTLBuffer> dyn_ib[kMaxFramesInFlight] = {};
    dispatch_semaphore_t inflight_sem = nil;
    u32 frame_idx = 0;
};

void ensure_depth_texture(MetalImpl* m, u32 w, u32 h) {
    if (w == 0 || h == 0) return;
    if (m->depth_tex && m->depth_w == w && m->depth_h == h) return;

    MTLTextureDescriptor* td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                  width:w
                                                                                 height:h
                                                                              mipmapped:NO];
    td.storageMode = MTLStorageModePrivate;
    td.usage       = MTLTextureUsageRenderTarget;
    m->depth_tex = [m->device newTextureWithDescriptor:td];
    m->depth_w   = w;
    m->depth_h   = h;
}

}  // namespace

const char* RendererMetal::output_mode_label() const {
    return output_mode == 2 ? "HDR-EDR" : "SDR";
}

bool RendererMetal::init(const PlatformWindow& win, const Config& cfg) {
    auto fail = [&](const char* msg) -> bool {
        std::strncpy(last_error, msg, sizeof(last_error) - 1);
        last_error[sizeof(last_error) - 1] = '\0';
        return false;
    };

    auto* m = new MetalImpl();
    impl = m;

    m->device = MTLCreateSystemDefaultDevice();
    if (!m->device) return fail("MTLCreateSystemDefaultDevice failed (no Metal GPU).");

    const char* dev_name = m->device.name.UTF8String;
    if (dev_name) {
        std::strncpy(gpu_name, dev_name, sizeof(gpu_name) - 1);
        gpu_name[sizeof(gpu_name) - 1] = '\0';
    }

    m->queue = [m->device newCommandQueue];
    if (!m->queue) return fail("Failed to create Metal command queue.");

    m->layer = (__bridge CAMetalLayer*)win.native_handle;
    if (!m->layer) return fail("Missing CAMetalLayer from Cocoa window.");

    m->layer.device = m->device;
    m->layer.framebufferOnly = YES;
    m->layer.displaySyncEnabled = (cfg.fps_cap != 0) ? YES : NO;

    // Enable native Apple Silicon EDR/HDR10-equivalent 16-bit float output when supported!
    bool supports_edr = false;
    NSScreen* scr = [NSScreen mainScreen];
    if (scr && scr.maximumPotentialExtendedDynamicRangeColorComponentValue > 1.0) {
        supports_edr = true;
    }

    if (cfg.hdr_mode != HdrMode::Sdr && supports_edr) {
        m->layer.pixelFormat = MTLPixelFormatRGBA16Float;
        m->layer.wantsExtendedDynamicRangeContent = YES;
        CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
        if (cs) {
            m->layer.colorspace = cs;
            CGColorSpaceRelease(cs);
        }
        output_mode = 2;  // Extended Linear EDR (matches scRGB path in m0_greybox.slang)
    } else {
        m->layer.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB;
        m->layer.wantsExtendedDynamicRangeContent = NO;
        output_mode = 0;  // Linear -> sRGB hardware conversion
    }

    // Compile embedded Slang-generated Metal Shading Language source directly on the M3 GPU.
    NSError* err = nil;
    NSString* msl = [NSString stringWithUTF8String:kM0GreyboxMetalSrc];
    id<MTLLibrary> lib = [m->device newLibraryWithSource:msl options:nil error:&err];
    if (!lib) {
        return fail(err ? err.localizedDescription.UTF8String : "Failed to compile Metal shader library.");
    }

    id<MTLFunction> vs_fn = [lib newFunctionWithName:@"vs_main"];
    id<MTLFunction> fs_fn = [lib newFunctionWithName:@"fs_main"];
    if (!vs_fn || !fs_fn) {
        return fail("Missing vs_main or fs_main in Metal shader library.");
    }

    MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
    vd.attributes[0].format      = MTLVertexFormatFloat3;
    vd.attributes[0].offset      = 0;
    vd.attributes[0].bufferIndex = kM0MetalVertBufIndex;

    vd.attributes[1].format      = MTLVertexFormatFloat3;
    vd.attributes[1].offset      = 12;
    vd.attributes[1].bufferIndex = kM0MetalVertBufIndex;

    vd.attributes[2].format      = MTLVertexFormatFloat3;
    vd.attributes[2].offset      = 24;
    vd.attributes[2].bufferIndex = kM0MetalVertBufIndex;

    vd.attributes[3].format      = MTLVertexFormatFloat;
    vd.attributes[3].offset      = 36;
    vd.attributes[3].bufferIndex = kM0MetalVertBufIndex;

    vd.layouts[kM0MetalVertBufIndex].stride       = sizeof(GreyboxVertex);
    vd.layouts[kM0MetalVertBufIndex].stepFunction = MTLVertexStepFunctionPerVertex;

    MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
    rpd.vertexFunction                  = vs_fn;
    rpd.fragmentFunction                = fs_fn;
    rpd.vertexDescriptor                = vd;
    rpd.colorAttachments[0].pixelFormat = m->layer.pixelFormat;
    rpd.depthAttachmentPixelFormat      = MTLPixelFormatDepth32Float;

    m->pipeline = [m->device newRenderPipelineStateWithDescriptor:rpd error:&err];
    if (!m->pipeline) {
        return fail(err ? err.localizedDescription.UTF8String : "Failed to create Metal render pipeline.");
    }

    // Reverse-Z infinite far plane depth test!
    MTLDepthStencilDescriptor* dsd = [[MTLDepthStencilDescriptor alloc] init];
    dsd.depthCompareFunction = MTLCompareFunctionGreaterEqual;
    dsd.depthWriteEnabled    = YES;
    m->depth_state = [m->device newDepthStencilStateWithDescriptor:dsd];

    m->inflight_sem = dispatch_semaphore_create(kMaxFramesInFlight);
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        m->dyn_vb[i] = [m->device newBufferWithLength:1024 * 1024 options:MTLResourceStorageModeShared];
        m->dyn_ib[i] = [m->device newBufferWithLength:256 * 1024 options:MTLResourceStorageModeShared];
    }

    ensure_depth_texture(m, win.width, win.height);
    return true;
}

bool RendererMetal::upload_static_level(const std::vector<GreyboxVertex>& verts, const std::vector<u32>& indices) {
    auto* m = static_cast<MetalImpl*>(impl);
    if (!m) return false;
    m->static_ic = static_cast<u32>(indices.size());
    if (!verts.empty()) {
        m->static_vb = [m->device newBufferWithBytes:verts.data()
                                              length:verts.size() * sizeof(GreyboxVertex)
                                             options:MTLResourceStorageModeShared];
    }
    if (!indices.empty()) {
        m->static_ib = [m->device newBufferWithBytes:indices.data()
                                              length:indices.size() * sizeof(u32)
                                             options:MTLResourceStorageModeShared];
    }
    return true;
}

bool RendererMetal::draw_frame(
    const PlatformWindow& win,
    const Config& cfg,
    LevelMode mode,
    const Vec3& cam_pos,
    const Quat& cam_rot,
    f32 sim_time,
    const std::vector<GreyboxVertex>& dyn_verts,
    const std::vector<u32>& dyn_indices) {
    auto* m = static_cast<MetalImpl*>(impl);
    if (!m || win.width == 0 || win.height == 0) return true;

    @autoreleasepool {
        dispatch_semaphore_wait(m->inflight_sem, DISPATCH_TIME_FOREVER);

        id<CAMetalDrawable> drawable = [m->layer nextDrawable];
        if (!drawable) {
            dispatch_semaphore_signal(m->inflight_sem);
            return true;
        }

        u32 dw = static_cast<u32>(drawable.texture.width);
        u32 dh = static_cast<u32>(drawable.texture.height);
        ensure_depth_texture(m, dw, dh);

        u32 fi = m->frame_idx;
        u32 dyn_icount = 0;
        {
            std::vector<GreyboxVertex> dverts = dyn_verts;
            std::vector<u32> didxs = dyn_indices;
            Vec3 ret = cam_pos + cam_rot.forward() * 1.4f;
            f32 rsz = 0.011f;
            append_box_mesh(dverts, didxs, ret - Vec3{rsz, rsz, rsz}, ret + Vec3{rsz, rsz, rsz}, {0.95f, 1.0f, 1.0f}, 12.0f);

            std::size_t vsz = min_val(dverts.size() * sizeof(GreyboxVertex), static_cast<std::size_t>(m->dyn_vb[fi].length));
            std::size_t isz = min_val(didxs.size() * sizeof(u32), static_cast<std::size_t>(m->dyn_ib[fi].length));
            if (vsz > 0) std::memcpy(m->dyn_vb[fi].contents, dverts.data(), vsz);
            if (isz > 0) std::memcpy(m->dyn_ib[fi].contents, didxs.data(), isz);
            dyn_icount = static_cast<u32>(isz / sizeof(u32));
        }

        MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
        rp.colorAttachments[0].texture     = drawable.texture;
        rp.colorAttachments[0].loadAction  = MTLLoadActionClear;
        rp.colorAttachments[0].storeAction = MTLStoreActionStore;
        if (mode == LevelMode::OnFootFPS) {
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0.025, 0.085, 0.19, 1.0);
        } else {
            rp.colorAttachments[0].clearColor = MTLClearColorMake(0.055, 0.135, 0.28, 1.0);
        }
        rp.depthAttachment.texture     = m->depth_tex;
        rp.depthAttachment.loadAction  = MTLLoadActionClear;
        rp.depthAttachment.storeAction = MTLStoreActionDontCare;
        rp.depthAttachment.clearDepth  = 0.0;  // Reverse-Z!

        id<MTLCommandBuffer> cmd = [m->queue commandBuffer];
        dispatch_semaphore_t sem = m->inflight_sem;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> cb) {
            (void)cb;
            dispatch_semaphore_signal(sem);
        }];

        id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
        [enc setRenderPipelineState:m->pipeline];
        [enc setDepthStencilState:m->depth_state];
        [enc setFrontFacingWinding:MTLWindingCounterClockwise];
        [enc setCullMode:MTLCullModeBack];

        f32 aspect = static_cast<f32>(dw) / static_cast<f32>(dh);
        f32 fov    = (mode == LevelMode::OnFootFPS) ? cfg.fov_fps : cfg.fov_6dof;
        Mat4 proj  = Mat4::perspective_metal_reverse_z(fov, aspect, 0.08f);
        Mat4 view  = Mat4::view_from_pos_quat(cam_pos, cam_rot);

        PushConstants pc{};
        pc.view_proj    = proj * view;
        pc.cam_pos_time = Vec4(cam_pos, sim_time);
        u32 peak10      = clamp_val(cfg.hdr_peak_nits / 10u, 20u, 400u);
        pc.flags_pad[0] =
            (mode == LevelMode::Flight6DoF ? 1u : 0u) |
            ((output_mode & 3u) << 1u) |
            ((peak10 & 0x1FFFu) << 3u);

        [enc setVertexBytes:&pc length:sizeof(pc) atIndex:kM0MetalConstBufIndex];
        [enc setFragmentBytes:&pc length:sizeof(pc) atIndex:kM0MetalConstBufIndex];

        if (m->static_ic > 0 && m->static_vb && m->static_ib) {
            [enc setVertexBuffer:m->static_vb offset:0 atIndex:kM0MetalVertBufIndex];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:m->static_ic
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:m->static_ib
                     indexBufferOffset:0];
        }
        if (dyn_icount > 0) {
            [enc setVertexBuffer:m->dyn_vb[fi] offset:0 atIndex:kM0MetalVertBufIndex];
            [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                            indexCount:dyn_icount
                             indexType:MTLIndexTypeUInt32
                           indexBuffer:m->dyn_ib[fi]
                     indexBufferOffset:0];
        }

        [enc endEncoding];
        [cmd presentDrawable:drawable];
        [cmd commit];

        m->frame_idx = (m->frame_idx + 1) % kMaxFramesInFlight;
    }
    return true;
}

void RendererMetal::shutdown() {
    auto* m = static_cast<MetalImpl*>(impl);
    if (m) {
        delete m;
        impl = nullptr;
    }
}

}  // namespace cd

#endif  // __APPLE__
