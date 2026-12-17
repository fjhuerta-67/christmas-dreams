// Christmas Dreams - M0 Single-Source Slang Shader
// Compiles to SPIR-V (Vulkan: Windows/Linux/Android), DXIL (Xbox/DX12), and MSL (macOS/iOS).

// 16-byte aligned across C++, Vulkan SPIR-V, Apple Metal MSL, and DX12 DXIL!
struct PushConstants {
    column_major float4x4 view_proj;
    float4 cam_pos_time;  // xyz = cam_pos, w = sim_time
    uint4  flags_pad;     // x: bit0=is_6dof | bits1..2=output_mode | bits3..15=peak_nits/10
};

[[vk::push_constant]]
ConstantBuffer<PushConstants> pc : register(b0);

struct VsIn {
    [[vk::location(0)]] float3 pos      : POSITION;
    [[vk::location(1)]] float3 normal   : NORMAL;
    [[vk::location(2)]] float3 color    : COLOR0;
    [[vk::location(3)]] float  emissive : TEXCOORD0;
};

struct VsOut {
    float4 clip_pos  : SV_Position;
    float3 world_pos : TEXCOORD0;
    float3 normal    : TEXCOORD1;
    float3 color     : TEXCOORD2;
    float  emissive  : TEXCOORD3;
};

[shader("vertex")]
VsOut vs_main(VsIn v) {
    VsOut o;
    o.clip_pos  = mul(pc.view_proj, float4(v.pos, 1.0));
    o.world_pos = v.pos;
    o.normal    = v.normal;
    o.color     = v.color;
    o.emissive  = v.emissive;
    return o;
}

// Filmic highlight rolloff preserving warm festive reds & bright golden fairy lights.
float3 tonemap_filmic(float3 c) {
    float3 x = max(c, 0.0);
    return (x * (2.51 * x + 0.03)) / (x * (2.43 * x + 0.59) + 0.14);
}

// SMPTE ST.2084 PQ OETF for true HDR10 output (input in normalized [0, 1] where 1.0 = 10,000 nits).
float3 linear_to_pq(float3 L) {
    const float m1 = 0.1593017578125;
    const float m2 = 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.6875;
    float3 Lp = pow(saturate(L), m1);
    return pow((c1 + c2 * Lp) / (1.0 + c3 * Lp), m2);
}

// Approximate sRGB/Rec.709 linear -> Rec.2020 linear matrix for HDR10 wide-gamut output.
float3 rec709_to_rec2020(float3 c) {
    return float3(
        0.627404 * c.r + 0.329283 * c.g + 0.043313 * c.b,
        0.069097 * c.r + 0.919540 * c.g + 0.011362 * c.b,
        0.016391 * c.r + 0.088013 * c.g + 0.895595 * c.b
    );
}

float3 linear_to_srgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

[shader("fragment")]
float4 fs_main(VsOut i) : SV_Target0 {
    uint packed_flags = pc.flags_pad.x;
    bool is_6dof      = (packed_flags & 1u) != 0u;
    uint output_mode  = (packed_flags >> 1u) & 3u;
    float peak_nits   = float((packed_flags >> 3u) & 0x1FFFu) * 10.0;
    float3 cam_pos    = pc.cam_pos_time.xyz;
    float sim_time    = pc.cam_pos_time.w;

    float3 N = normalize(i.normal);
    float3 V = normalize(cam_pos - i.world_pos);
    float dist = length(cam_pos - i.world_pos);

    // Subtle procedural grid lines on M0 greybox surfaces for spatial speed readability.
    float3 grid = abs(frac(i.world_pos * 0.5) - 0.5);
    float line_mask = smoothstep(0.46, 0.50, max(max(grid.x, grid.y), grid.z));
    float3 base_col = lerp(i.color, i.color * 0.82, line_mask * 0.35);

    float3 lit = float3(0.0, 0.0, 0.0);
    float3 fog_col = float3(0.0, 0.0, 0.0);
    float fog_density = 0.008;

    if (!is_6dof) {
        // On-Foot FPS Mood: Crisp Polar Blue/Cyan Aurora + Happy Warm Golden Fairy Lights.
        float3 aurora_dir = normalize(float3(0.35, 0.88, 0.25));
        float3 fairy_dir  = normalize(float3(-0.65, 0.55, -0.52));
        float aurora_wave = 0.85 + 0.15 * sin(sim_time * 1.4 + i.world_pos.x * 0.09);

        float3 sky_amb = lerp(float3(0.10, 0.16, 0.26), float3(0.16, 0.42, 0.62) * aurora_wave, N.y * 0.5 + 0.5);
        float ndl_warm = max(dot(N, fairy_dir), 0.0);
        float ndl_cool = max(dot(N, aurora_dir), 0.0);
        float rim      = pow(1.0 - max(dot(N, V), 0.0), 3.0);

        lit = base_col * (sky_amb * 0.85 + float3(1.15, 0.86, 0.52) * ndl_warm + float3(0.30, 0.72, 1.00) * ndl_cool * 0.55);
        lit += float3(0.18, 0.52, 0.78) * rim * 0.22;
        fog_col = float3(0.04, 0.14, 0.28);
        fog_density = 0.009;
    } else {
        // Pure 6DoF Flight Mood: Bright Snowy Moonlight + Blazing High-HDR Halos.
        float3 moon_dir = normalize(float3(0.25, 0.90, -0.35));
        float3 fill_dir = normalize(float3(-0.55, -0.45, 0.70));
        float ndl_moon  = max(dot(N, moon_dir), 0.0);
        float ndl_fill  = max(dot(N, fill_dir), 0.0);
        float3 H        = normalize(moon_dir + V);
        float spec      = pow(max(dot(N, H), 0.0), 48.0);

        float3 sky_amb = lerp(float3(0.18, 0.28, 0.46), float3(0.42, 0.64, 0.92), N.y * 0.5 + 0.5);
        lit = base_col * (sky_amb * 0.75 + float3(0.95, 1.05, 1.25) * ndl_moon + float3(0.25, 0.45, 0.70) * ndl_fill * 0.35);
        lit += float3(0.75, 0.92, 1.20) * spec * 0.45;
        fog_col = float3(0.09, 0.20, 0.38);
        fog_density = 0.0055;
    }

    // Add high-luminance HDR emissive beacons, fairy lights, golden allies & pulse tracers.
    lit += i.color * i.emissive;

    // Gentle crisp polar atmospheric perspective.
    float fog_t = 1.0 - exp(-dist * fog_density);
    lit = lerp(lit, fog_col, saturate(fog_t * 0.65));

    if (output_mode == 1u) {
        // HDR10 ST.2084 PQ (Rec.2020): map diffuse ~200 nits, blazing halos up to peak_nits!
        float3 rec2020 = rec709_to_rec2020(max(lit, 0.0));
        float3 nits = rec2020 * 200.0;
        // Soft shoulder compression toward display peak_nits.
        nits = (nits * peak_nits) / (nits + peak_nits);
        return float4(linear_to_pq(nits / 10000.0), 1.0);
    } else if (output_mode == 2u) {
        // Windows scRGB Extended Linear (1.0 = 80 nits).
        float max_sc = peak_nits / 80.0;
        float3 sc = max(lit, 0.0) * 2.5;
        sc = (sc * max_sc) / (sc + max_sc);
        return float4(sc, 1.0);
    } else if (output_mode == 3u) {
        // Manual sRGB OETF (for UNORM SDR swapchains).
        return float4(linear_to_srgb(saturate(tonemap_filmic(lit))), 1.0);
    }

    // output_mode == 0: Linear output into hardware sRGB swapchain.
    return float4(saturate(tonemap_filmic(lit)), 1.0);
}
