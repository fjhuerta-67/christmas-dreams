// Christmas Dreams — Milestone 1 Single-Source Slang Shader Pipeline
// 100% Procedural PBR + Polar Aurora & Moonlit 22-deg Halo Skybox +
// Real-Time SDF Raytraced Soft Shadows & Mirror Reflections +
// Linear 16-bit HDR Bloom, Anamorphic Lens Flares & AgX -> HDR10 PQ / Apple EDR / sRGB!

static const float PI = 3.14159265359;

struct SceneUniforms {
    column_major float4x4 view_proj;
    column_major float4x4 inv_view_proj;
    float4 cam_pos_time;          // xyz = cam_pos, w = sim_time
    uint4  flags_pad;             // x: b0=6dof, b1..2=out_mode, b3..15=peak10, b16=flares, b17=rt, b18=vk_uv
    uint4  counts;                // x = light_count, y = sdf_box_count
    float4 light_pos_rad[48];     // xyz = pos, w = radius
    float4 light_col_int[48];     // rgb = color, w = HDR intensity
    float4 sdf_center_mat[64];    // xyz = center, w = mat_id
    float4 sdf_halfext_pad[64];   // xyz = half extents
};

[[vk::binding(0, 0)]] ConstantBuffer<SceneUniforms> u : register(b0);
[[vk::binding(1, 0)]] Texture2D<float4> hdr_scene     : register(t0);
[[vk::binding(2, 0)]] SamplerState linear_samp        : register(s0);

// ==================== PROCEDURAL NOISE PRIMITIVES ====================

float hash31(float3 p) {
    p = frac(p * 0.1031);
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float3 hash33(float3 p) {
    p = frac(p * float3(0.1031, 0.1030, 0.0973));
    p += dot(p, p.yxz + 33.33);
    return frac((p.xxy + p.yxx) * p.zyx);
}

float noise3(float3 p) {
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);

    float n000 = hash31(i + float3(0, 0, 0));
    float n100 = hash31(i + float3(1, 0, 0));
    float n010 = hash31(i + float3(0, 1, 0));
    float n110 = hash31(i + float3(1, 1, 0));
    float n001 = hash31(i + float3(0, 0, 1));
    float n101 = hash31(i + float3(1, 0, 1));
    float n011 = hash31(i + float3(0, 1, 1));
    float n111 = hash31(i + float3(1, 1, 1));

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    float nxy0 = lerp(nx00, nx10, f.y);
    float nxy1 = lerp(nx01, nx11, f.y);
    return lerp(nxy0, nxy1, f.z);
}

float fbm3(float3 p) {
    float sum = 0.0;
    float amp = 0.5;
    for (int i = 0; i < 3; ++i) {
        sum += amp * noise3(p);
        p = p * 2.07 + float3(13.7, 7.1, 19.3);
        amp *= 0.5;
    }
    return sum;
}

// Fast 3D Voronoi distance (cookie air-bubble pores, snow facets, glacial ice cracks).
float voronoi3(float3 p) {
    float3 n = floor(p);
    float3 f = frac(p);
    float md = 8.0;
    for (int k = -1; k <= 1; ++k) {
        for (int j = -1; j <= 1; ++j) {
            for (int i = -1; i <= 1; ++i) {
                float3 g = float3(float(i), float(j), float(k));
                float3 o = hash33(n + g);
                float3 r = g + o - f;
                md = min(md, dot(r, r));
            }
        }
    }
    return sqrt(md);
}

// ==================== PROCEDURAL POLAR AURORA & MOONLIT 22-DEG HALO SKY ====================

float3 eval_sky(float3 rd, bool is_6dof, float sim_time) {
    float3 d = normalize(rd);
    float y = d.y;

    // Crisp procedural pin-sharp HDR stars!
    float3 star_cell = floor(d * 190.0);
    float star_h = hash31(star_cell);
    float star = smoothstep(0.994, 0.9995, star_h) * smoothstep(-0.05, 0.25, y);
    float twinkle = 0.65 + 0.35 * sin(sim_time * 3.5 + star_h * 80.0);
    float3 star_col = float3(0.85, 0.94, 1.0) * star * twinkle * 3.5;

    if (!is_6dof) {
        // On-Foot FPS Mood: Crisp Polar Blue & Cyan Aurora Borealis + Cozy Polar Twilight!
        float3 zenith  = float3(0.012, 0.038, 0.135);
        float3 horizon = float3(0.055, 0.220, 0.420);
        float3 ground  = float3(0.030, 0.080, 0.160);
        float3 sky = (y >= 0.0) ? lerp(horizon, zenith, pow(saturate(y), 0.52))
                                : lerp(horizon, ground, saturate(-y * 3.0));

        // 3 Animated Volumetric Polar Aurora Borealis Curtains overhead!
        if (y > 0.01) {
            float3 aur = float3(0.0, 0.0, 0.0);
            for (int layer = 0; layer < 3; ++layer) {
                float fl = float(layer);
                float h = 1.6 + fl * 0.7;
                float2 uv = d.xz / (y + 0.16) * (0.42 + fl * 0.12);
                float wave = sin(uv.x * 2.2 + sim_time * (0.35 + fl * 0.1) + fl * 1.9) * 0.65;
                float n = fbm3(float3(uv.x * 1.5, uv.y * 1.5 + wave, sim_time * 0.12 + fl * 3.1));
                float curtain = smoothstep(0.36, 0.78, n);
                float ribbon  = exp(-abs(uv.y + wave - (fl - 1.0) * 1.1) * 1.45);
                float alt_fade = smoothstep(0.02, 0.24, y) * smoothstep(0.96, 0.28, y);

                float3 c_low  = float3(0.05, 0.98, 0.88);  // Vivid Polar Cyan
                float3 c_mid  = float3(0.10, 0.56, 1.00);  // Crisp Polar Blue
                float3 c_high = float3(0.45, 0.32, 1.00);  // Delicate Violet Crown
                float3 col = lerp(c_low, lerp(c_mid, c_high, saturate(y * 1.4)), fl * 0.35 + saturate(y));
                aur += col * curtain * ribbon * alt_fade * (1.55 / (1.0 + fl * 0.35)) * h * 0.55;
            }
            sky += aur;
        }
        return sky + star_col;
    } else {
        // Pure 6DoF Flight Mood: Bright Snowy Moonlight + Blazing Full Moon + 22-deg Ice-Crystal Halo!
        float3 zenith  = float3(0.035, 0.095, 0.235);
        float3 horizon = float3(0.180, 0.340, 0.560);
        float3 lower   = float3(0.090, 0.180, 0.340);
        float3 sky = (y >= 0.0) ? lerp(horizon, zenith, pow(saturate(y), 0.55))
                                : lerp(horizon, lower, saturate(-y * 2.2));

        float3 moon_dir = normalize(float3(0.28, 0.62, -0.73));
        float cos_a = dot(d, moon_dir);
        float ang = acos(clamp(cos_a, -1.0, 1.0));

        // Blazing Full Moon Disk with subtle procedural lunar maria!
        float moon_disk = smoothstep(0.052, 0.044, ang);
        float maria = 0.82 + 0.18 * fbm3(d * 26.0);
        float3 moon_col = float3(1.15, 1.25, 1.40) * moon_disk * maria * 12.0;

        // Luminous inner lunar corona + wide moonlight atmospheric scatter!
        float corona = exp(-ang * 7.5) * 2.6 + exp(-ang * 2.1) * 0.42;
        float3 corona_col = float3(0.55, 0.80, 1.08) * corona;

        // Physically inspired 22-degree Ice-Crystal Lunar Halo (0.384 rad) with subtle chromatic fringe!
        float halo_angle = 0.384;
        float halo_r = exp(-pow((ang - (halo_angle - 0.008)) * 26.0, 2.0));
        float halo_g = exp(-pow((ang - halo_angle) * 24.0, 2.0));
        float halo_b = exp(-pow((ang - (halo_angle + 0.010)) * 22.0, 2.0));
        // Subtle parhelion ("moon dog") bright nodes on left/right of the 22-deg halo!
        float moon_dog = pow(saturate(1.0 - abs(d.y - moon_dir.y) * 5.5), 3.0) * halo_g * 1.4;
        float3 halo_col = float3(halo_r * 1.05, halo_g * 1.15, halo_b * 1.35) * 0.85 + float3(0.75, 0.94, 1.2) * moon_dog;

        // Subtle high-altitude ice-crystal aurora shimmer along the moonlit horizon.
        float ice_shimmer = smoothstep(0.0, 0.35, abs(y)) * 0.08 * sin(d.x * 8.0 + sim_time * 0.5);
        sky += float3(0.06, 0.22, 0.38) * max(ice_shimmer, 0.0);

        return sky + moon_col + corona_col + halo_col + star_col * 0.85;
    }
}

// ==================== PASS 1A: PROCEDURAL SKYBOX ====================

struct SkyVsOut {
    float4 clip_pos : SV_Position;
    float2 ndc      : TEXCOORD0;
};

[shader("vertex")]
SkyVsOut sky_vs(uint vid : SV_VertexID) {
    float2 p = float2((vid == 1u) ? 3.0 : -1.0, (vid == 2u) ? 3.0 : -1.0);
    SkyVsOut o;
    o.clip_pos = float4(p, 0.0, 1.0);  // Reverse-Z far plane = 0.0!
    o.ndc      = p;
    return o;
}

[shader("fragment")]
float4 sky_fs(SkyVsOut i) : SV_Target0 {
    bool is_6dof   = (u.flags_pad.x & 1u) != 0u;
    float sim_time = u.cam_pos_time.w;
    float3 rd      = normalize(mul(u.inv_view_proj, float4(i.ndc.x, i.ndc.y, 1.0, 0.0)).xyz);
    return float4(eval_sky(rd, is_6dof, sim_time), 1.0);
}

// ==================== REAL-TIME SDF RAYTRACING (SHADOWS + GLOSSY REFLECTIONS) ====================

float sd_box(float3 p, float3 c, float3 b) {
    float3 q = abs(p - c) - b;
    return length(max(q, 0.0)) + min(max(q.x, max(q.y, q.z)), 0.0);
}

float eval_scene_sdf(float3 p, out uint hit_mat) {
    float d = 1e6;
    hit_mat = 3u;  // Default powder snow
    uint count = min(u.counts.y, 64u);
    for (uint i = 0u; i < count; ++i) {
        float bd = sd_box(p, u.sdf_center_mat[i].xyz, u.sdf_halfext_pad[i].xyz);
        if (bd < d) {
            d = bd;
            hit_mat = uint(u.sdf_center_mat[i].w + 0.5);
        }
    }
    return d;
}

// Sphere-traced raytraced soft penumbra shadow!
float trace_soft_shadow(float3 ro, float3 rd, float t_min, float t_max, float k) {
    if (u.counts.y == 0u) return 1.0;
    float res = 1.0;
    float t = t_min;
    for (int step = 0; step < 14; ++step) {
        uint m_dummy;
        float h = eval_scene_sdf(ro + rd * t, m_dummy);
        if (h < 0.015) return 0.14;
        res = min(res, k * h / t);
        t += clamp(h, 0.12, 3.5);
        if (t > t_max) break;
    }
    return clamp(res, 0.14, 1.0);
}

// Real-time raytraced glossy reflection against procedural SDF scene + live Aurora/Moonlit sky!
float3 trace_reflection(float3 ro, float3 rd, bool is_6dof, float sim_time) {
    float t = 0.25;
    uint hit_mat = 3u;
    bool hit = false;
    uint box_count = min(u.counts.y, 64u);
    if (box_count > 0u) {
        for (int step = 0; step < 16; ++step) {
            float h = eval_scene_sdf(ro + rd * t, hit_mat);
            if (h < 0.06) {
                hit = true;
                break;
            }
            t += clamp(h, 0.20, 6.0);
            if (t > 48.0) break;
        }
    }
    if (!hit) {
        return eval_sky(rd, is_6dof, sim_time);
    }

    float3 hp = ro + rd * t;
    float3 mat_col = float3(0.55, 0.30, 0.16);
    if (hit_mat == 1u) mat_col = float3(0.95, 0.96, 0.98);
    else if (hit_mat == 2u) {
        float stripe = smoothstep(-0.1, 0.1, sin(hp.y * 4.5 + (hp.x + hp.z) * 2.5));
        mat_col = lerp(float3(0.92, 0.08, 0.16), float3(0.98, 0.96, 0.96), stripe);
    } else if (hit_mat == 3u) mat_col = float3(0.85, 0.92, 1.00);
    else if (hit_mat == 4u) mat_col = float3(0.45, 0.80, 1.00);
    else if (hit_mat == 5u) mat_col = float3(1.00, 0.78, 0.24);

    // Quick bounced illumination from primary light & nearest fairy/halo light!
    float3 env = is_6dof ? float3(0.35, 0.52, 0.78) : float3(0.22, 0.42, 0.58);
    float3 bounce = mat_col * env;
    uint lc = min(u.counts.x, 12u);
    for (uint i = 0u; i < lc; ++i) {
        float3 L = u.light_pos_rad[i].xyz - hp;
        float d2 = dot(L, L) + 1.5;
        float rad = u.light_pos_rad[i].w;
        float att = saturate(1.0 - d2 / (rad * rad)) / d2;
        bounce += mat_col * u.light_col_int[i].rgb * u.light_col_int[i].w * att * 2.2;
    }
    return bounce;
}

// ==================== PBR BRDF HELPERS (COOK-TORRANCE GGX) ====================

float D_GGX(float ndh, float rough) {
    float a  = rough * rough;
    float a2 = a * a;
    float d  = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-5);
}

float G_Schlick(float ndv, float ndl, float rough) {
    float k = ((rough + 1.0) * (rough + 1.0)) * 0.125;
    float gv = ndv / (ndv * (1.0 - k) + k);
    float gl = ndl / (ndl * (1.0 - k) + k);
    return gv * gl;
}

float3 F_Schlick(float cos_theta, float3 F0) {
    return F0 + (1.0 - F0) * pow(saturate(1.0 - cos_theta), 5.0);
}

// ==================== PASS 1B: 8-MATERIAL PROCEDURAL PBR + HYBRID RT ====================

struct PbrVsIn {
    [[vk::location(0)]] float4 pos_mat   : POSITION;
    [[vk::location(1)]] float4 norm_emis : NORMAL;
    [[vk::location(2)]] float4 col_rough : COLOR0;
};

struct PbrVsOut {
    float4 clip_pos  : SV_Position;
    float3 world_pos : TEXCOORD0;
    float3 normal    : TEXCOORD1;
    float3 color     : TEXCOORD2;
    float  mat_id    : TEXCOORD3;
    float  emissive  : TEXCOORD4;
    float  rough_h   : TEXCOORD5;
};

[shader("vertex")]
PbrVsOut pbr_vs(PbrVsIn v) {
    PbrVsOut o;
    o.clip_pos  = mul(u.view_proj, float4(v.pos_mat.xyz, 1.0));
    o.world_pos = v.pos_mat.xyz;
    o.normal    = v.norm_emis.xyz;
    o.color     = v.col_rough.rgb;
    o.mat_id    = v.pos_mat.w;
    o.emissive  = v.norm_emis.w;
    o.rough_h   = v.col_rough.w;
    return o;
}

[shader("fragment")]
float4 pbr_fs(PbrVsOut i) : SV_Target0 {
    bool is_6dof   = (u.flags_pad.x & 1u) != 0u;
    bool rt_on     = (u.flags_pad.x & (1u << 17u)) != 0u;
    float3 cam_pos = u.cam_pos_time.xyz;
    float sim_time = u.cam_pos_time.w;

    float3 P = i.world_pos;
    float3 N = normalize(i.normal);
    float3 V = normalize(cam_pos - P);
    float dist = length(cam_pos - P);
    uint mat = uint(i.mat_id + 0.5);

    // Default physical PBR parameters (synthesized per ChristmasLand material below!).
    float3 albedo    = i.color;
    float  roughness = (i.rough_h > 0.001) ? i.rough_h : 0.45;
    float  metallic  = 0.0;
    float  clearcoat = 0.0;
    float3 sss_col   = float3(0.0, 0.0, 0.0);
    float  sheen     = 0.0;
    float3 sparkle   = float3(0.0, 0.0, 0.0);

    // Camera-close triplanar micro-detail fade (keeps walls 8K-sharp close up without aliasing far away!).
    float micro_fade = saturate(1.0 - dist / 28.0);

    if (mat == 0u) {
        // MAT_GINGERBREAD: Baked cookie pores (Worley + FBM), Maillard edge browning, warm honey SSS & sugar crystals!
        float crumb = fbm3(P * 2.4);
        float pores = voronoi3(P * 7.5);
        float fine  = noise3(P * 28.0);
        float brown = smoothstep(0.25, 0.85, crumb);
        albedo = albedo * lerp(float3(0.72, 0.58, 0.46), float3(1.18, 1.05, 0.90), brown);
        albedo *= lerp(0.84, 1.04, smoothstep(0.18, 0.55, pores));
        roughness = 0.72 + (1.0 - pores) * 0.14;
        sss_col   = float3(0.42, 0.18, 0.05);
        // Subtle procedural bump from baked crumb!
        float3 bump = float3(noise3(P * 14.0 + float3(0.1,0,0)) - fine,
                             noise3(P * 14.0 + float3(0,0.1,0)) - fine,
                             noise3(P * 14.0 + float3(0,0,0.1)) - fine);
        N = normalize(N + bump * 0.22 * micro_fade);
        // Tiny sparkling sugar grains on baked cookie!
        float sugar = smoothstep(0.965, 0.995, hash31(floor(P * 38.0)));
        sparkle = float3(1.0, 0.92, 0.75) * sugar * micro_fade * 2.2;
    } else if (mat == 1u) {
        // MAT_ICING_CREAM: Soft piped royal icing & fluffy whipped cream swirls + creamy translucent SSS!
        float swirl = sin(P.x * 6.0 + P.z * 6.0 + fbm3(P * 3.0) * 4.5);
        albedo = albedo * (0.96 + 0.04 * swirl);
        roughness = 0.16;
        clearcoat = 0.65;
        sss_col   = float3(0.45, 0.36, 0.28);
        float3 bump = float3(cos(P.x * 6.0), 0.0, cos(P.z * 6.0)) * 0.06 * micro_fade;
        N = normalize(N + bump);
    } else if (mat == 2u) {
        // MAT_CANDY_CANE: Crisp helical red-and-white peppermint stripes + glass clearcoat (RT reflections!)
        float angle = atan2(P.z, P.x);
        float helix = sin(P.y * 5.2 + (P.x + P.z) * 2.2 + angle * 2.0);
        float band  = smoothstep(-0.08, 0.08, helix);
        float thin_stripe = smoothstep(0.72, 0.84, sin(P.y * 15.6 + (P.x + P.z) * 6.6 + angle * 6.0));
        float3 peppermint_red = float3(0.92, 0.04, 0.11);
        float3 sugar_white    = float3(0.98, 0.96, 0.95);
        albedo = lerp(peppermint_red, sugar_white, band);
        albedo = lerp(albedo, float3(0.95, 0.18, 0.24), thin_stripe * 0.35);
        roughness = 0.05;
        clearcoat = 0.95;
        sss_col   = float3(0.28, 0.04, 0.06);
    } else if (mat == 3u) {
        // MAT_POWDER_SNOW: Wind-rippled snow dunes + sub-pixel HDR sparkling crystal micro-glints + cyan SSS!
        float dune = fbm3(float3(P.x * 0.45, P.y * 0.9, P.z * 0.45));
        float ripple = sin(P.x * 2.4 + dune * 4.0) * 0.5 + 0.5;
        albedo = lerp(float3(0.78, 0.88, 1.00), float3(0.98, 0.99, 1.02), 0.55 + 0.45 * ripple);
        roughness = 0.42;
        sss_col   = float3(0.14, 0.36, 0.58);  // Authentic cool arctic cyan subsurface shadow bleed!
        float3 snow_bump = float3(noise3(P * 4.0 + float3(0.2,0,0)) - dune, 0.0, noise3(P * 4.0 + float3(0,0,0.2)) - dune);
        N = normalize(N + snow_bump * 0.14 * micro_fade);
        // Sub-pixel HDR snow crystal micro-glints that genuinely twinkle as you move!
        float3 flake_cell = floor(P * 22.0);
        float3 flake_n = normalize(hash33(flake_cell) * 2.0 - 1.0);
        float glint = pow(max(dot(reflect(-V, N), flake_n), 0.0), 96.0);
        float flake_mask = step(0.72, hash31(flake_cell + 7.3));
        sparkle = float3(0.95, 1.05, 1.25) * glint * flake_mask * 9.5 * saturate(1.2 - dist / 35.0);
    } else if (mat == 4u) {
        // MAT_GLACIAL_ICE: Multi-layer Parallax Voronoi internal ice cracks + razor-sharp RT mirror reflections!
        float3 p_layer1 = P * 1.4 - V * 0.22;
        float3 p_layer2 = P * 2.8 - V * 0.45;
        float crack1 = smoothstep(0.06, 0.22, voronoi3(p_layer1));
        float crack2 = smoothstep(0.05, 0.20, voronoi3(p_layer2));
        float frost  = fbm3(P * 3.5);
        albedo = lerp(float3(0.86, 0.96, 1.05), albedo * float3(0.68, 0.92, 1.08), crack1 * 0.7 + crack2 * 0.3);
        roughness = 0.04 + (1.0 - crack1) * 0.12 + frost * 0.04;
        clearcoat = 1.0;
        sss_col   = float3(0.16, 0.56, 0.82);
        N = normalize(N + (float3(crack1, crack2, frost) - 0.5) * 0.08 * micro_fade);
    } else if (mat == 5u) {
        // MAT_ORNAMENT_BRASS: Pure metallic brushed gold & chrome reflecting live Aurora & Full Moon!
        float brush = noise3(P * float3(24.0, 4.0, 24.0));
        albedo    = i.color * (0.94 + 0.08 * brush);
        metallic  = 0.96;
        roughness = 0.09 + brush * 0.06;
        clearcoat = 0.85;
    } else if (mat == 6u) {
        // MAT_VELVET_WOOL: Cozy Santa velvet & Elf felt with cross-weave micro-pattern + Charlie sheen rim!
        float weave = sin(P.x * 48.0) * sin(P.y * 48.0) * 0.5 + 0.5;
        albedo    = i.color * lerp(0.90, 1.06, weave * micro_fade);
        roughness = 0.82;
        sheen     = 0.75;
    } else {
        // MAT_TOY_ENAMEL (7): Pixar Toy-Story glossy enamel & wet button-eye specular catchlights!
        roughness = (i.rough_h > 0.001) ? i.rough_h : 0.06;
        clearcoat = 0.92;
    }

    float ndv = max(dot(N, V), 0.001);
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);

    // 1. Primary Directional Light (Warm Fairy/Aurora Sun in FPS; Blazing Full Moon in 6DoF) + SDF RT Soft Shadow!
    float3 sun_dir = is_6dof ? normalize(float3(0.28, 0.62, -0.73))
                             : normalize(float3(-0.45, 0.72, -0.52));
    float3 sun_col = is_6dof ? float3(1.15, 1.30, 1.55)
                             : float3(1.10, 0.88, 0.62);

    float shadow = 1.0;
    if (rt_on && i.emissive < 0.5 && dist < 55.0) {
        shadow = trace_soft_shadow(P + N * 0.08, sun_dir, 0.15, 34.0, 7.5);
    }

    float ndl = max(dot(N, sun_dir), 0.0);
    float3 H  = normalize(sun_dir + V);
    float ndh = max(dot(N, H), 0.0);
    float vdh = max(dot(V, H), 0.0);

    float3 F_sun = F_Schlick(vdh, F0);
    float3 spec_sun = (D_GGX(ndh, roughness) * G_Schlick(ndv, ndl, roughness) * F_sun) / max(4.0 * ndv * ndl, 0.001);
    float3 kd_sun = (1.0 - F_sun) * (1.0 - metallic);
    float3 Lo = (kd_sun * albedo / PI + spec_sun) * sun_col * ndl * shadow;

    // Wrap-diffuse Subsurface Scattering (gingerbread honey glow, snowy cyan shadows, creamy whipped cream!).
    float wrap_ndl = saturate((dot(N, sun_dir) + 0.55) / 1.55);
    Lo += albedo * sss_col * sun_col * wrap_ndl * (0.45 + 0.55 * shadow);

    // Dual-lobe clearcoat highlight (glazed candy canes, mirror ice, Toy-Story button eyes!).
    if (clearcoat > 0.01) {
        float cc_spec = D_GGX(ndh, 0.045) * 0.25 * clearcoat;
        Lo += float3(1.0, 1.0, 1.0) * cc_spec * sun_col * ndl * shadow;
    }

    // 2. Real-Time Dynamic Multi-Light HDR Evaluation (48 Warm Fairy Lights, Blazing 6DoF Halo Beacons & Allies!)
    uint light_count = min(u.counts.x, 48u);
    float3 vol_halo = float3(0.0, 0.0, 0.0);
    float3 ray_dir = normalize(P - cam_pos);

    for (uint li = 0u; li < light_count; ++li) {
        float3 lpos = u.light_pos_rad[li].xyz;
        float  lrad = u.light_pos_rad[li].w;
        float3 lcol = u.light_col_int[li].rgb;
        float  lint = u.light_col_int[li].w;

        float3 to_l = lpos - P;
        float d2 = dot(to_l, to_l);
        if (d2 < lrad * lrad) {
            float d = sqrt(d2) + 1e-4;
            float3 L = to_l / d;
            float win = saturate(1.0 - (d / lrad));
            float att = (win * win) / (d2 + 1.2);

            float l_ndl = max(dot(N, L), 0.0);
            float3 lH   = normalize(L + V);
            float l_ndh = max(dot(N, lH), 0.0);
            float l_vdh = max(dot(V, lH), 0.0);

            float3 Fl = F_Schlick(l_vdh, F0);
            float3 l_spec = (D_GGX(l_ndh, max(roughness, 0.06)) * G_Schlick(ndv, l_ndl, max(roughness, 0.06)) * Fl) / max(4.0 * ndv * l_ndl, 0.001);
            float3 l_kd = (1.0 - Fl) * (1.0 - metallic);
            Lo += (l_kd * albedo / PI + l_spec) * lcol * lint * att * l_ndl;
            Lo += albedo * sss_col * lcol * lint * att * 0.35;
        }

        // Analytical 3D Atmospheric Halo Corona around blazing lights in front of surfaces!
        if (lint > 12.0) {
            float3 cam_to_l = lpos - cam_pos;
            float proj_t = dot(cam_to_l, ray_dir);
            if (proj_t > 0.5 && proj_t < dist) {
                float3 closest = cam_pos + ray_dir * proj_t;
                float perp2 = dot(closest - lpos, closest - lpos);
                float halo_r = is_6dof ? 2.4 : 0.75;
                float glow = exp(-perp2 / (halo_r * halo_r)) * (lint * (is_6dof ? 0.022 : 0.012));
                vol_halo += lcol * glow;
            }
        }
    }

    // 3. Polar Hemisphere Ambient IBL + Real-Time Raytraced Glossy Reflections!
    float3 R = reflect(-V, N);
    float3 sky_amb = is_6dof
        ? lerp(float3(0.14, 0.24, 0.42), float3(0.38, 0.58, 0.88), N.y * 0.5 + 0.5)
        : lerp(float3(0.10, 0.16, 0.26), float3(0.16, 0.46, 0.68), N.y * 0.5 + 0.5);

    float3 env_refl = eval_sky(R, is_6dof, sim_time);
    if (rt_on && (clearcoat > 0.45 || metallic > 0.45) && dist < 48.0) {
        // Real-time SDF raytraced reflections on mirror ice, glazed candy canes, ornaments & toy eyes!
        env_refl = trace_reflection(P + N * 0.08, R, is_6dof, sim_time);
    }

    float3 F_env = F_Schlick(ndv, F0);
    float3 ambient = albedo * (1.0 - metallic) * sky_amb * 0.72;
    float refl_strength = saturate(max(metallic, clearcoat * 0.85) * (1.0 - roughness * 0.75));
    ambient += env_refl * lerp(F_env, float3(1.0, 1.0, 1.0) * 0.65, clearcoat * 0.45) * refl_strength;

    // Charlie/Sheen grazing-angle velvet fuzz rim (Santa suit & Elf tunics!).
    if (sheen > 0.01) {
        float rim = pow(1.0 - ndv, 3.2);
        ambient += albedo * float3(1.15, 1.05, 1.0) * rim * sheen * 0.65;
    }

    float3 color = Lo + ambient + sparkle + vol_halo + (i.color * i.emissive);

    // Subtle crisp arctic aerial perspective blending cleanly into the live sky!
    float fog_density = is_6dof ? 0.0038 : 0.0068;
    float fog_t = 1.0 - exp(-dist * fog_density);
    float3 fog_col = eval_sky(ray_dir, is_6dof, sim_time);
    color = lerp(color, fog_col, saturate(fog_t * 0.55));

    return float4(max(color, 0.0), 1.0);
}

// ==================== PASS 2: HDR BLOOM + ANAMORPHIC FLARES + AgX -> HDR10 / EDR / sRGB ====================

struct PostVsOut {
    float4 clip_pos : SV_Position;
    float2 uv       : TEXCOORD0;
};

[shader("vertex")]
PostVsOut post_vs(uint vid : SV_VertexID) {
    float2 p = float2((vid == 1u) ? 3.0 : -1.0, (vid == 2u) ? 3.0 : -1.0);
    bool vk_uv = (u.flags_pad.x & (1u << 18u)) != 0u;
    PostVsOut o;
    o.clip_pos = float4(p, 0.0, 1.0);
    // Vulkan NDC Y=-1 is top (uv.y=0); Metal NDC Y=+1 is top (uv.y=0)!
    o.uv = float2(p.x * 0.5 + 0.5, vk_uv ? (p.y * 0.5 + 0.5) : (0.5 - p.y * 0.5));
    return o;
}

float3 extract_bright(float3 c, float thresh) {
    float lum = max(c.r, max(c.g, c.b));
    float soft = max(lum - thresh, 0.0) / max(lum, 1e-4);
    return c * soft;
}

// True AgX Tone Mapping (explicit dot products — 100% layout-independent across SPIR-V/MSL/DXIL!).
float3 agx_tonemap(float3 val) {
    val = max(val, 1e-6);
    float3 v = float3(
        dot(float3(0.842479062253094, 0.0784335999999992, 0.0792237451477643), val),
        dot(float3(0.0423282422610123, 0.878468636469772, 0.0791661274605434), val),
        dot(float3(0.0423756549057051, 0.0784336,         0.879142973793104),  val)
    );
    v = clamp((log2(v) - (-12.47393)) / (4.026069 - (-12.47393)), 0.0, 1.0);
    float3 v2 = v * v;
    float3 v4 = v2 * v2;
    v = 15.5 * v4 * v2 - 40.14 * v4 * v + 31.96 * v4 - 6.868 * v2 * v + 0.4298 * v2 + 0.1191 * v - 0.00232;
    float3 o = float3(
        dot(float3( 1.19687900512017,  -0.0980208811401368, -0.0990297440797205), v),
        dot(float3(-0.0528968517574562, 1.15190312990417,   -0.0989611768448433), v),
        dot(float3(-0.0529716355144438,-0.0980434501171241,  1.15107367264116),   v)
    );
    return pow(saturate(o), 2.2);
}

float3 rec709_to_rec2020(float3 c) {
    return float3(
        0.627404 * c.r + 0.329283 * c.g + 0.043313 * c.b,
        0.069097 * c.r + 0.919540 * c.g + 0.011362 * c.b,
        0.016391 * c.r + 0.088013 * c.g + 0.895595 * c.b
    );
}

float3 linear_to_pq(float3 L) {
    const float m1 = 0.1593017578125;
    const float m2 = 78.84375;
    const float c1 = 0.8359375;
    const float c2 = 18.8515625;
    const float c3 = 18.6875;
    float3 Lp = pow(saturate(L), m1);
    return pow((c1 + c2 * Lp) / (1.0 + c3 * Lp), m2);
}

float3 linear_to_srgb(float3 c) {
    float3 lo = c * 12.92;
    float3 hi = 1.055 * pow(max(c, 0.0), 1.0 / 2.4) - 0.055;
    return select(c <= 0.0031308, lo, hi);
}

[shader("fragment")]
float4 post_fs(PostVsOut i) : SV_Target0 {
    bool is_6dof     = (u.flags_pad.x & 1u) != 0u;
    uint output_mode = (u.flags_pad.x >> 1u) & 3u;
    float peak_nits  = float((u.flags_pad.x >> 3u) & 0x1FFFu) * 10.0;
    bool flares_on   = (u.flags_pad.x & (1u << 16u)) != 0u;

    float2 uv = i.uv;
    float3 hdr = hdr_scene.Sample(linear_samp, uv).rgb;

    // 1. Multi-Radius Soft HDR Bloom (fairy lights, golden allies, 6DoF blazing halos & Moon!).
    float3 bloom = float3(0.0, 0.0, 0.0);
    const float2 bloom_dirs[8] = {
        float2( 1.0,  0.0), float2(-1.0,  0.0), float2( 0.0,  1.0), float2( 0.0, -1.0),
        float2( 0.707, 0.707), float2(-0.707, 0.707), float2( 0.707,-0.707), float2(-0.707,-0.707)
    };
    for (int k = 0; k < 8; ++k) {
        float2 d1 = bloom_dirs[k] * float2(0.0045, 0.0080);
        float2 d2 = bloom_dirs[k] * float2(0.0140, 0.0250);
        bloom += extract_bright(hdr_scene.Sample(linear_samp, saturate(uv + d1)).rgb, 1.15) * 0.060;
        bloom += extract_bright(hdr_scene.Sample(linear_samp, saturate(uv + d2)).rgb, 1.35) * 0.042;
    }

    // 2. Procedural Anamorphic Cinema Lens Flares, 6-Point Starbursts & Radial Chromatic Ghosts!
    float3 flare = float3(0.0, 0.0, 0.0);
    if (flares_on) {
        float3 streak_tint = is_6dof ? float3(0.55, 0.88, 1.25) : float3(1.15, 0.82, 0.42);
        for (int s = 1; s <= 6; ++s) {
            float fs = float(s);
            float dx = fs * 0.018;
            float w  = exp(-fs * 0.42) * 0.075;
            float3 sl = extract_bright(hdr_scene.Sample(linear_samp, saturate(uv - float2(dx, 0.0))).rgb, 2.2);
            float3 sr = extract_bright(hdr_scene.Sample(linear_samp, saturate(uv + float2(dx, 0.0))).rgb, 2.2);
            flare += (sl + sr) * w * streak_tint;
        }
        // Subtle radial chromatic lens ghost mirrored across screen center!
        float2 ghost_uv = float2(1.0, 1.0) - uv;
        float2 ghost_dir = normalize(float2(0.5, 0.5) - ghost_uv + float2(1e-5, 0.0));
        float3 gr = extract_bright(hdr_scene.Sample(linear_samp, saturate(ghost_uv + ghost_dir * 0.010)).rgb, 3.2);
        float3 gg = extract_bright(hdr_scene.Sample(linear_samp, saturate(ghost_uv)).rgb, 3.2);
        float3 gb = extract_bright(hdr_scene.Sample(linear_samp, saturate(ghost_uv - ghost_dir * 0.010)).rgb, 3.2);
        float vignette = saturate(1.0 - length(uv - float2(0.5, 0.5)) * 1.4);
        flare += float3(gr.r, gg.g, gb.b) * 0.045 * vignette;
    }

    float3 final_hdr = hdr + bloom + flare;

    // Gentle crisp vignette framing the Toy-Story camera lens.
    float2 centered = uv - float2(0.5, 0.5);
    final_hdr *= (1.0 - dot(centered, centered) * 0.28);

    // Subtle triangular blue-noise-style dither to eliminate 10-bit/8-bit sky banding.
    float dither = (hash31(float3(i.clip_pos.xy, u.cam_pos_time.w * 60.0)) - 0.5) / 255.0;

    if (output_mode == 1u) {
        // HDR10 ST.2084 PQ (Windows HDR10): real wide-gamut Rec.2020 luminance up to peak_nits!
        float3 rec2020 = rec709_to_rec2020(max(final_hdr, 0.0));
        float3 nits = rec2020 * 210.0;
        nits = (nits * peak_nits) / (nits + peak_nits);
        return float4(linear_to_pq(nits / 10000.0) + dither * 0.25, 1.0);
    } else if (output_mode == 2u) {
        // Apple M3 Native EDR / Windows scRGB Extended Linear (1.0 = 80 nits, peaks > 1.0 blaze in HDR!).
        float max_edr = peak_nits / 80.0;
        float3 mapped = agx_tonemap(final_hdr * 0.75);
        // Preserve authentic HDR punch above SDR white for blazing beacons, fairy lights, snow glints & Moon!
        float3 excess = max(final_hdr - float3(1.4, 1.4, 1.4), 0.0);
        float3 edr = mapped + (excess * (max_edr - 1.0)) / (excess + (max_edr - 1.0) + 1.0);
        return float4(edr + dither * 0.25, 1.0);
    } else if (output_mode == 3u) {
        return float4(linear_to_srgb(saturate(agx_tonemap(final_hdr))) + dither, 1.0);
    }
    return float4(saturate(agx_tonemap(final_hdr)) + dither, 1.0);
}
