#ifdef __APPLE__

#import <Cocoa/Cocoa.h>
#import <Metal/Metal.h>
#import <QuartzCore/CAMetalLayer.h>
#include <cstring>
#include <string>

#include "core/lz_unpack.h"
#include "gfx/m1_shaders_metal.h"  // Auto-generated LZ4-HC packed Metal MSL from shaders/m1_christmas.slang
#include "gfx/proc_tex.h"
#include "gfx/renderer_metal.h"
#include "gfx/mesh_batches.h"

namespace cd {

namespace {

constexpr u32 kMaxFramesInFlight = 2;

struct MetalImpl {
    id<MTLDevice>              device          = nil;
    id<MTLCommandQueue>        queue           = nil;
    CAMetalLayer*              layer           = nil;
    id<MTLRenderPipelineState> sky_pipeline    = nil;
    id<MTLRenderPipelineState> pbr_pipeline    = nil;
    id<MTLRenderPipelineState> post_pipeline   = nil;
    id<MTLRenderPipelineState> ui_pipeline     = nil;
    id<MTLFunction>            post_vs         = nil;
    id<MTLFunction>            post_fs         = nil;
    id<MTLFunction>            ui_vs           = nil;
    id<MTLFunction>            ui_fs           = nil;
    id<MTLDepthStencilState>   depth_sky_eq    = nil;
    id<MTLDepthStencilState>   depth_revz      = nil;
    id<MTLSamplerState>        linear_sampler  = nil;  // Post-process ClampToEdge linear sampler
    id<MTLSamplerState>        pbr_samplers[3] = {};   // 0=Bilinear, 1=Trilinear, 2=Trilinear+16x Aniso (Repeat!)

    bool    supports_edr     = false;
    HdrMode applied_hdr_mode = HdrMode::Auto;

    id<MTLTexture> hdr_tex         = nil;  // Offscreen Linear 16-bit RGBA16Float HDR target!
    id<MTLTexture> depth_tex       = nil;  // Reverse-Z Depth32Float
    id<MTLTexture> proc_albedo_tex = nil;  // Multi-threaded startup-baked 512x512 Albedo+Sparkle Atlas
    id<MTLTexture> proc_nrm_tex    = nil;  // Multi-threaded startup-baked 512x512 Normal+Roughness Atlas
    u32            rt_w            = 0;
    u32            rt_h            = 0;

    id<MTLBuffer> static_vb = nil;
    id<MTLBuffer> static_ib = nil;
    StaticMeshBatches static_batches;

    id<MTLBuffer> dyn_vb[kMaxFramesInFlight] = {};
    id<MTLBuffer> dyn_ib[kMaxFramesInFlight] = {};
    id<MTLBuffer> ui_vb[kMaxFramesInFlight]  = {};
    dispatch_semaphore_t inflight_sem = nil;
    u32 frame_idx = 0;
};

void ensure_render_targets(MetalImpl* m, u32 w, u32 h) {
    if (w == 0 || h == 0) return;
    if (m->hdr_tex && m->depth_tex && m->rt_w == w && m->rt_h == h) return;

    MTLTextureDescriptor* htd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatRGBA16Float
                                                                                   width:w
                                                                                  height:h
                                                                               mipmapped:NO];
    htd.storageMode = MTLStorageModePrivate;
    htd.usage       = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    m->hdr_tex = [m->device newTextureWithDescriptor:htd];

    MTLTextureDescriptor* dtd = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatDepth32Float
                                                                                   width:w
                                                                                  height:h
                                                                               mipmapped:NO];
    dtd.storageMode = MTLStorageModePrivate;
    dtd.usage       = MTLTextureUsageRenderTarget;
    m->depth_tex = [m->device newTextureWithDescriptor:dtd];

    m->rt_w = w;
    m->rt_h = h;
}

bool apply_metal_output_mode(MetalImpl* m, HdrMode mode, u32& out_mode, NSError** out_err) {
    if (mode != HdrMode::Sdr && m->supports_edr) {
        m->layer.pixelFormat = MTLPixelFormatRGBA16Float;
        m->layer.wantsExtendedDynamicRangeContent = YES;
        CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceExtendedLinearSRGB);
        if (cs) {
            m->layer.colorspace = cs;
            CGColorSpaceRelease(cs);
        }
        out_mode = 2;  // Native Apple Silicon EDR Extended Linear HDR!
    } else {
        m->layer.pixelFormat = MTLPixelFormatBGRA8Unorm_sRGB;
        m->layer.wantsExtendedDynamicRangeContent = NO;
        CGColorSpaceRef cs = CGColorSpaceCreateWithName(kCGColorSpaceSRGB);
        if (cs) {
            m->layer.colorspace = cs;
            CGColorSpaceRelease(cs);
        }
        out_mode = 0;
    }
    m->applied_hdr_mode = mode;

    // Rebuild Pass 2 swapchain-format pipelines cleanly so HDR-EDR <-> SDR switches live with zero glitches!
    {
        MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
        rpd.vertexFunction                  = m->post_vs;
        rpd.fragmentFunction                = m->post_fs;
        rpd.colorAttachments[0].pixelFormat = m->layer.pixelFormat;
        m->post_pipeline = [m->device newRenderPipelineStateWithDescriptor:rpd error:out_err];
        if (!m->post_pipeline) return false;
    }
    {
        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
        vd.attributes[0].format      = MTLVertexFormatFloat4;
        vd.attributes[0].offset      = 0;
        vd.attributes[0].bufferIndex = kM1MetalVertBufIndex;
        vd.attributes[1].format      = MTLVertexFormatFloat4;
        vd.attributes[1].offset      = 16;
        vd.attributes[1].bufferIndex = kM1MetalVertBufIndex;
        vd.layouts[kM1MetalVertBufIndex].stride       = sizeof(UiVertex);
        vd.layouts[kM1MetalVertBufIndex].stepFunction = MTLVertexStepFunctionPerVertex;

        MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
        rpd.vertexFunction                  = m->ui_vs;
        rpd.fragmentFunction                = m->ui_fs;
        rpd.vertexDescriptor                = vd;
        MTLRenderPipelineColorAttachmentDescriptor* ca = rpd.colorAttachments[0];
        ca.pixelFormat                 = m->layer.pixelFormat;
        ca.blendingEnabled             = YES;
        ca.sourceRGBBlendFactor        = MTLBlendFactorSourceAlpha;
        ca.destinationRGBBlendFactor   = MTLBlendFactorOneMinusSourceAlpha;
        ca.rgbBlendOperation           = MTLBlendOperationAdd;
        ca.sourceAlphaBlendFactor      = MTLBlendFactorOne;
        ca.destinationAlphaBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
        ca.alphaBlendOperation         = MTLBlendOperationAdd;
        m->ui_pipeline = [m->device newRenderPipelineStateWithDescriptor:rpd error:out_err];
        if (!m->ui_pipeline) return false;
    }
    return true;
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

    m->supports_edr = false;
    NSScreen* scr = [NSScreen mainScreen];
    if (scr && scr.maximumPotentialExtendedDynamicRangeColorComponentValue > 1.0) {
        m->supports_edr = true;
    }

    // Demoscene Turbo #6: Unpack LZ4-HC Metal Shading Language source (<0.2 ms at boot, saves ~50 KB!).
    std::string msl_buf(kM1MetalRawSize, '\0');
    if (!lz4_unpack(kM1MetalPacked, sizeof(kM1MetalPacked), reinterpret_cast<u8*>(msl_buf.data()), kM1MetalRawSize)) {
        return fail("Failed to unpack LZ4-HC M1 Metal shader source.");
    }
    NSError* err = nil;
    NSString* msl = [[NSString alloc] initWithBytes:msl_buf.data() length:msl_buf.size() encoding:NSUTF8StringEncoding];
    id<MTLLibrary> lib = [m->device newLibraryWithSource:msl options:nil error:&err];
    if (!lib) {
        return fail(err ? err.localizedDescription.UTF8String : "Failed to compile M1 Metal shader library.");
    }

    id<MTLFunction> sky_vs  = [lib newFunctionWithName:@"sky_vs"];
    id<MTLFunction> sky_fs  = [lib newFunctionWithName:@"sky_fs"];
    id<MTLFunction> pbr_vs  = [lib newFunctionWithName:@"pbr_vs"];
    id<MTLFunction> pbr_fs  = [lib newFunctionWithName:@"pbr_fs"];
    m->post_vs = [lib newFunctionWithName:@"post_vs"];
    m->post_fs = [lib newFunctionWithName:@"post_fs"];
    m->ui_vs   = [lib newFunctionWithName:@"ui_vs"];
    m->ui_fs   = [lib newFunctionWithName:@"ui_fs"];
    if (!sky_vs || !sky_fs || !pbr_vs || !pbr_fs || !m->post_vs || !m->post_fs || !m->ui_vs || !m->ui_fs) {
        return fail("Missing M1 entry point(s) in compiled Metal library.");
    }

    // Pipeline 1: Procedural Polar Aurora / Moonlit 22-deg Halo Skybox -> RGBA16Float
    {
        MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
        rpd.vertexFunction                  = sky_vs;
        rpd.fragmentFunction                = sky_fs;
        rpd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
        rpd.depthAttachmentPixelFormat      = MTLPixelFormatDepth32Float;
        m->sky_pipeline = [m->device newRenderPipelineStateWithDescriptor:rpd error:&err];
        if (!m->sky_pipeline) return fail(err ? err.localizedDescription.UTF8String : "Sky pipeline failed.");
    }

    // Pipeline 2: 8-Material Procedural PBR + Real-Time SDF Raytracing -> RGBA16Float
    {
        MTLVertexDescriptor* vd = [MTLVertexDescriptor vertexDescriptor];
        vd.attributes[0].format      = MTLVertexFormatFloat4;
        vd.attributes[0].offset      = 0;
        vd.attributes[0].bufferIndex = kM1MetalVertBufIndex;

        vd.attributes[1].format      = MTLVertexFormatFloat4;
        vd.attributes[1].offset      = 16;
        vd.attributes[1].bufferIndex = kM1MetalVertBufIndex;

        vd.attributes[2].format      = MTLVertexFormatFloat4;
        vd.attributes[2].offset      = 32;
        vd.attributes[2].bufferIndex = kM1MetalVertBufIndex;

        vd.layouts[kM1MetalVertBufIndex].stride       = sizeof(PbrVertex);
        vd.layouts[kM1MetalVertBufIndex].stepFunction = MTLVertexStepFunctionPerVertex;

        MTLRenderPipelineDescriptor* rpd = [[MTLRenderPipelineDescriptor alloc] init];
        rpd.vertexFunction                  = pbr_vs;
        rpd.fragmentFunction                = pbr_fs;
        rpd.vertexDescriptor                = vd;
        rpd.colorAttachments[0].pixelFormat = MTLPixelFormatRGBA16Float;
        rpd.depthAttachmentPixelFormat      = MTLPixelFormatDepth32Float;
        m->pbr_pipeline = [m->device newRenderPipelineStateWithDescriptor:rpd error:&err];
        if (!m->pbr_pipeline) return fail(err ? err.localizedDescription.UTF8String : "PBR pipeline failed.");
    }

    // Pipelines 3 & 4: HDR Post-Process + Alpha-Blended 2D HUD/Menu configured for live HDR-EDR <-> SDR!
    if (!apply_metal_output_mode(m, cfg.hdr_mode, output_mode, &err)) {
        return fail(err ? err.localizedDescription.UTF8String : "Post/UI pipeline failed.");
    }

    // Demoscene Turbo #1: Skybox drawn LAST with Reverse-Z depth == 0.0 -> Early-Z skips 60-75% occluded sky pixels!
    MTLDepthStencilDescriptor* ds_sky = [[MTLDepthStencilDescriptor alloc] init];
    ds_sky.depthCompareFunction = MTLCompareFunctionEqual;
    ds_sky.depthWriteEnabled    = NO;
    m->depth_sky_eq = [m->device newDepthStencilStateWithDescriptor:ds_sky];

    MTLDepthStencilDescriptor* ds_revz = [[MTLDepthStencilDescriptor alloc] init];
    ds_revz.depthCompareFunction = MTLCompareFunctionGreaterEqual;
    ds_revz.depthWriteEnabled    = YES;
    m->depth_revz = [m->device newDepthStencilStateWithDescriptor:ds_revz];

    MTLSamplerDescriptor* sd = [[MTLSamplerDescriptor alloc] init];
    sd.minFilter    = MTLSamplerMinMagFilterLinear;
    sd.magFilter    = MTLSamplerMinMagFilterLinear;
    sd.mipFilter    = MTLSamplerMipFilterNotMipmapped;
    sd.sAddressMode = MTLSamplerAddressModeClampToEdge;
    sd.tAddressMode = MTLSamplerAddressModeClampToEdge;
    m->linear_sampler = [m->device newSamplerStateWithDescriptor:sd];

    // 3 Live-Switchable PBR Texture2DArray Samplers (Repeat): 0=Bilinear, 1=Trilinear, 2=Trilinear+16x Aniso!
    for (u32 s = 0; s < 3u; ++s) {
        MTLSamplerDescriptor* psd = [[MTLSamplerDescriptor alloc] init];
        psd.minFilter     = MTLSamplerMinMagFilterLinear;
        psd.magFilter     = MTLSamplerMinMagFilterLinear;
        psd.mipFilter     = (s == 0u) ? MTLSamplerMipFilterNotMipmapped : MTLSamplerMipFilterLinear;
        psd.sAddressMode  = MTLSamplerAddressModeRepeat;
        psd.tAddressMode  = MTLSamplerAddressModeRepeat;
        psd.maxAnisotropy = (s == 2u) ? 16 : 1;
        m->pbr_samplers[s] = [m->device newSamplerStateWithDescriptor:psd];
    }

    m->inflight_sem = dispatch_semaphore_create(kMaxFramesInFlight);
    for (u32 i = 0; i < kMaxFramesInFlight; ++i) {
        m->dyn_vb[i] = [m->device newBufferWithLength:kInitialDynamicVertexBytes options:MTLResourceStorageModeShared];
        m->dyn_ib[i] = [m->device newBufferWithLength:kInitialDynamicIndexBytes options:MTLResourceStorageModeShared];
        m->ui_vb[i]  = [m->device newBufferWithLength:kInitialUiBytes options:MTLResourceStorageModeShared];
    }

    // Multi-threaded startup procedural PBR Texture2DArray baking (8 seamless 128x128 layers x 8 Toksvig mips!).
    ProceduralAtlas atlas{};
    bake_christmas_texture_atlas(atlas);
    PbrTextureArrayMips arr_mips{};
    build_pbr_texture_array_mips(atlas, arr_mips);
    {
        MTLTextureDescriptor* td = [[MTLTextureDescriptor alloc] init];
        td.textureType      = MTLTextureType2DArray;
        td.pixelFormat      = MTLPixelFormatRGBA8Unorm;
        td.width            = PbrTextureArrayMips::kBaseSize;
        td.height           = PbrTextureArrayMips::kBaseSize;
        td.arrayLength      = PbrTextureArrayMips::kLayers;
        td.mipmapLevelCount = PbrTextureArrayMips::kMipLevels;
        td.storageMode      = MTLStorageModeShared;
        td.usage            = MTLTextureUsageShaderRead;

        m->proc_albedo_tex = [m->device newTextureWithDescriptor:td];
        m->proc_nrm_tex    = [m->device newTextureWithDescriptor:td];
        for (u32 layer = 0; layer < PbrTextureArrayMips::kLayers; ++layer) {
            for (u32 mip = 0; mip < PbrTextureArrayMips::kMipLevels; ++mip) {
                u32 dim = max_val(1u, PbrTextureArrayMips::kBaseSize >> mip);
                MTLRegion reg = MTLRegionMake2D(0, 0, dim, dim);
                NSUInteger bpr = dim * 4u;
                [m->proc_albedo_tex replaceRegion:reg mipmapLevel:mip slice:layer
                                        withBytes:arr_mips.albedo_mips[layer][mip].data()
                                      bytesPerRow:bpr bytesPerImage:bpr * dim];
                [m->proc_nrm_tex    replaceRegion:reg mipmapLevel:mip slice:layer
                                        withBytes:arr_mips.normal_mips[layer][mip].data()
                                      bytesPerRow:bpr bytesPerImage:bpr * dim];
            }
        }
    }

    ensure_render_targets(m, win.width, win.height);
    return true;
}

bool RendererMetal::upload_static_level(const std::vector<PbrVertex>& verts, const std::vector<u32>& indices) {
    auto* m = static_cast<MetalImpl*>(impl);
    if (!m) return false;
    m->static_batches.build(verts, indices);
    if (!verts.empty()) {
        m->static_vb = [m->device newBufferWithBytes:verts.data()
                                              length:verts.size() * sizeof(PbrVertex)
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
    const SceneUniforms& uniforms,
    const std::vector<PbrVertex>& dyn_verts,
    const std::vector<u32>& dyn_indices,
    const std::vector<UiVertex>& ui_verts,
    bool* submitted) {
    if (submitted) *submitted = false;
    auto* m = static_cast<MetalImpl*>(impl);
    if (!m || win.width == 0 || win.height == 0) return true;

    @autoreleasepool {
        dispatch_semaphore_wait(m->inflight_sem, DISPATCH_TIME_FOREVER);

        // Live-apply HDR-EDR <-> SDR & FPS-cap VSync changes immediately on Apply!
        if (cfg.hdr_mode != m->applied_hdr_mode) {
            for (u32 w = 1; w < kMaxFramesInFlight; ++w) dispatch_semaphore_wait(m->inflight_sem, DISPATCH_TIME_FOREVER);
            NSError* err = nil;
            apply_metal_output_mode(m, cfg.hdr_mode, output_mode, &err);
            for (u32 w = 1; w < kMaxFramesInFlight; ++w) dispatch_semaphore_signal(m->inflight_sem);
        }
        m->layer.displaySyncEnabled = (cfg.fps_cap != 0) ? YES : NO;

        SceneUniforms u_frame = uniforms;
        u_frame.flags_pad[0] = (u_frame.flags_pad[0] & ~(3u << 1u)) | ((output_mode & 3u) << 1u);

        id<CAMetalDrawable> drawable = [m->layer nextDrawable];
        if (!drawable) {
            dispatch_semaphore_signal(m->inflight_sem);
            return true;
        }

        // Render 3D HDR scene at configured Video Resolution * Supersampling Render Scale (75%..200% SSAA!),
        // while Pass 2 composites + runs FXAA/RCAS + draws 2D HUD at 100% razor-sharp native Retina!
        u32 scale_pct = clamp_val(cfg.render_scale_pct, 75u, 200u);
        u32 rt_w = clamp_val((cfg.window_width  * scale_pct + 50u) / 100u, 640u, 7680u);
        u32 rt_h = clamp_val((cfg.window_height * scale_pct + 50u) / 100u, 360u, 4320u);
        ensure_render_targets(m, rt_w, rt_h);

        u32 fi = m->frame_idx;
        // Never truncate a busy frame: the party loot can exceed the normal index budget.
        auto upload = [&](id<MTLBuffer> __strong& buf, const void* data, NSUInteger bytes) {
            if (bytes > buf.length) {
                NSUInteger capacity = max_val(bytes, buf.length * 2);
                id<MTLBuffer> larger = [m->device newBufferWithLength:capacity options:MTLResourceStorageModeShared];
                if (!larger) return false;
                buf = larger;
            }
            if (bytes) std::memcpy(buf.contents, data, bytes);
            return true;
        };
        if (!upload(m->dyn_vb[fi], dyn_verts.data(), dyn_verts.size() * sizeof(PbrVertex)) ||
            !upload(m->dyn_ib[fi], dyn_indices.data(), dyn_indices.size() * sizeof(u32)) ||
            !upload(m->ui_vb[fi], ui_verts.data(), ui_verts.size() * sizeof(UiVertex))) {
            dispatch_semaphore_signal(m->inflight_sem);
            return false;
        }
        const u32 dyn_icount = static_cast<u32>(dyn_indices.size());
        const u32 ui_vcount = static_cast<u32>(ui_verts.size());

        id<MTLCommandBuffer> cmd = [m->queue commandBuffer];
        dispatch_semaphore_t sem = m->inflight_sem;
        [cmd addCompletedHandler:^(id<MTLCommandBuffer> cb) {
            (void)cb;
            dispatch_semaphore_signal(sem);
        }];

        // ===== PASS 1: Offscreen Linear 16-bit HDR Scene (Sky + Procedural PBR + SDF Raytracing) =====
        {
            MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture     = m->hdr_tex;
            rp.colorAttachments[0].loadAction  = MTLLoadActionDontCare;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;
            rp.depthAttachment.texture         = m->depth_tex;
            rp.depthAttachment.loadAction      = MTLLoadActionClear;
            rp.depthAttachment.storeAction     = MTLStoreActionDontCare;
            rp.depthAttachment.clearDepth      = 0.0;  // Reverse-Z!

            id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
            [enc setVertexBytes:&u_frame length:sizeof(u_frame) atIndex:kM1MetalConstBufIndex];
            [enc setFragmentBytes:&u_frame length:sizeof(u_frame) atIndex:kM1MetalConstBufIndex];

            // 1A: Draw Opaque 3D PBR World FIRST (writes Reverse-Z depth > 0.0)
            [enc setRenderPipelineState:m->pbr_pipeline];
            [enc setDepthStencilState:m->depth_revz];
            [enc setFrontFacingWinding:MTLWindingCounterClockwise];
            [enc setCullMode:MTLCullModeBack];
            u32 sf = min_val(static_cast<u32>(cfg.tex_filter), 2u);
            [enc setFragmentTexture:m->proc_albedo_tex atIndex:kM1MetalPbrAlbedoTexIndex];
            [enc setFragmentTexture:m->proc_nrm_tex    atIndex:kM1MetalPbrNormalTexIndex];
            [enc setFragmentSamplerState:m->pbr_samplers[sf] atIndex:kM1MetalPbrSamplerIndex];

            if (m->static_vb && m->static_ib) {
                [enc setVertexBuffer:m->static_vb offset:0 atIndex:kM1MetalVertBufIndex];
                m->static_batches.draw_visible(u_frame, [&](u32 first, u32 count) {
                    [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                    indexCount:count
                                     indexType:MTLIndexTypeUInt32
                                   indexBuffer:m->static_ib
                             indexBufferOffset:first * sizeof(u32)];
                });
            }
            if (dyn_icount > 0) {
                [enc setVertexBuffer:m->dyn_vb[fi] offset:0 atIndex:kM1MetalVertBufIndex];
                [enc drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                                indexCount:dyn_icount
                                 indexType:MTLIndexTypeUInt32
                               indexBuffer:m->dyn_ib[fi]
                         indexBufferOffset:0];
            }

            // 1B: Draw 10-Level C64 Procedural Skybox LAST (Reverse-Z Equal == 0.0 -> zero occluded sky shading!)
            [enc setRenderPipelineState:m->sky_pipeline];
            [enc setDepthStencilState:m->depth_sky_eq];
            [enc setCullMode:MTLCullModeNone];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];
            [enc endEncoding];
        }

        // ===== PASS 2: HDR Bloom + Anamorphic Lens Flares + AgX -> Native EDR/HDR Swapchain =====
        {
            MTLRenderPassDescriptor* rp = [MTLRenderPassDescriptor renderPassDescriptor];
            rp.colorAttachments[0].texture     = drawable.texture;
            rp.colorAttachments[0].loadAction  = MTLLoadActionDontCare;
            rp.colorAttachments[0].storeAction = MTLStoreActionStore;

            id<MTLRenderCommandEncoder> enc = [cmd renderCommandEncoderWithDescriptor:rp];
            [enc setRenderPipelineState:m->post_pipeline];
            [enc setCullMode:MTLCullModeNone];
            [enc setVertexBytes:&u_frame length:sizeof(u_frame) atIndex:kM1MetalConstBufIndex];
            [enc setFragmentBytes:&u_frame length:sizeof(u_frame) atIndex:kM1MetalConstBufIndex];
            [enc setFragmentTexture:m->hdr_tex atIndex:kM1MetalPostHdrTexIndex];
            [enc setFragmentSamplerState:m->linear_sampler atIndex:kM1MetalPostSamplerIndex];
            [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:3];

            // 2B: Procedural 2D Dashboard HUD & Config Menu at full native Retina sharpness!
            if (ui_vcount > 0) {
                [enc setRenderPipelineState:m->ui_pipeline];
                [enc setVertexBuffer:m->ui_vb[fi] offset:0 atIndex:kM1MetalVertBufIndex];
                [enc drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:0 vertexCount:ui_vcount];
            }
            [enc endEncoding];
        }

        [cmd presentDrawable:drawable];
        [cmd commit];
        if (submitted) *submitted = true;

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
