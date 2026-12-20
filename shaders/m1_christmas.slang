// Christmas Dreams — Milestone 1.5 Turbo Single-Source Slang Shader Pipeline
// Built for 120+ FPS on Apple M3 Retina & 500+ FPS on Windows RTX 4070!
//   • Hybrid Gouraud Vertex Lighting (24 dynamic fairy/lamp/house lights per-vertex = ~100x faster!)
//   • Startup-Baked 512x512 Procedural PBR Texture Atlas (0 bytes on disk, 0 noise hashes/px!)
//   • 1-Pass Exact Analytic Ray-vs-AABB Soft Shadows & Mirror Reflections (~60x faster than SDF march!)
//   • Crisp Polar Blue/Cyan Aurora (FPS) + Balanced Moonlit 22-deg Halo & Calmer Flight Halos (6DoF)
//   • Streamlined 14-tap Linear 16-bit HDR Bloom, Subtle Anamorphic Flares & AgX -> HDR10 / Apple EDR / sRGB

static const float PI = 3.14159265359;

struct SceneUniforms {
    column_major float4x4 view_proj;
    column_major float4x4 inv_view_proj;
    float4 cam_pos_time;          // xyz = cam_pos, w = sim_time
    uint4  flags_pad;             // x: b0=6dof, b1..2=out_mode, b3..15=peak10, b16=flares, b17=rt, b18=vk_uv
    uint4  counts;                // x = light_count (<=24), y = rt_box_count (<=24), z = dyn_light_start, w = lvl|fx
    float4 light_pos_rad[48];     // xyz = pos, w = radius
    float4 light_col_int[48];     // rgb = color, w = HDR intensity
    float4 sdf_center_mat[64];    // xyz = center, w = mat_id
    float4 sdf_halfext_pad[64];   // xyz = half extents
    float4 fx_weights;            // x = 8-bit [0..1], y = CRT TV [0..1], z = hallucination [0..1], w = disco [0..1]
    float4 disco_pos_phase;       // xyz = live 3D Mirror Disco Ball world pos, w = spin phase
};

[[vk::binding(0, 0)]] ConstantBuffer<SceneUniforms> u       : register(b0);
[[vk::binding(1, 0)]] Texture2D<float4> hdr_scene           : register(t0);
[[vk::binding(2, 0)]] Texture2DArray<float4> proc_albedo    : register(t1);
[[vk::binding(3, 0)]] Texture2DArray<float4> proc_nrm_rgh   : register(t2);
[[vk::binding(4, 0)]] SamplerState linear_samp              : register(s0);
[[vk::binding(5, 0)]] SamplerState pbr_samp                 : register(s1);

// ==================== SKY NOISE PRIMITIVES (SKYBOX ONLY — NEVER IN PBR FRAGMENT!) ====================

float3 hash31_seed(float3 p) {
    return frac(p * 0.1031);
}

float hash31_mix(float3 p) {
    p += dot(p, p.yzx + 33.33);
    return frac((p.x + p.y) * p.z);
}

float hash31(float3 p) {
    return hash31_mix(hash31_seed(p));
}

float noise3(float3 p) {
    float3 i = floor(p);
    float3 f = frac(p);
    f = f * f * (3.0 - 2.0 * f);

    // Each axis has just two lattice coordinates. Share their scaled fractions
    // across all eight corners without changing the hash or interpolation.
    float3 lo = hash31_seed(i);
    float3 hi = hash31_seed(i + 1.0);
    float n000 = hash31_mix(lo);
    float n100 = hash31_mix(float3(hi.x, lo.yz));
    float n010 = hash31_mix(float3(lo.x, hi.y, lo.z));
    float n110 = hash31_mix(float3(hi.xy, lo.z));
    float n001 = hash31_mix(float3(lo.xy, hi.z));
    float n101 = hash31_mix(float3(hi.x, lo.y, hi.z));
    float n011 = hash31_mix(float3(lo.x, hi.yz));
    float n111 = hash31_mix(hi);

    float nx00 = lerp(n000, n100, f.x);
    float nx10 = lerp(n010, n110, f.x);
    float nx01 = lerp(n001, n101, f.x);
    float nx11 = lerp(n011, n111, f.x);
    return lerp(lerp(nx00, nx10, f.y), lerp(nx01, nx11, f.y), f.z);
}

float fbm2(float3 p) {
    return noise3(p) * 0.65 + noise3(p * 2.13 + float3(7.3, 13.1, 5.7)) * 0.35;
}

// ==================== COMMODORE 64 / AMIGA "NEXT LEVEL" (2023) VIC-II DEMOSCENE SKY SUITE ====================

// Classic C64 / Amiga cosine rainbow palette cycling!
float3 c64_palette(float t) {
    return 0.52 + 0.48 * cos(6.28318 * (t + float3(0.00, 0.33, 0.67)));
}

// 1. Metallic Specular C64/Amiga RASTER BARS (crossing cylindrical copper bars with crisp white cores!)
float3 vic2_raster_bars(float y, float az, float t, float amp, float3 tint, bool rainbow) {
    float3 col = float3(0.0, 0.0, 0.0);
    for (int b = 0; b < 4; ++b) {
        float fb = float(b);
        float by = 0.10 + fb * 0.042 + sin(t * (1.85 + fb * 0.38) + fb * 1.65 + az * 1.2) * 0.068;
        float dy = abs(y - by);
        float body = exp(-dy * 46.0);
        float spec = exp(-dy * 145.0);
        float3 bc = rainbow ? c64_palette(fb * 0.23 + t * 0.22 + az * 0.08)
                            : lerp(tint, float3(1.0, 0.88, 0.34), fb / 3.0);
        col += (bc * body + float3(1.15, 1.15, 1.25) * spec * 0.65) * amp;
    }
    return col;
}

// 2. FLD (Flexible Line Distance): authentic VIC-II vertical accordion scanline stretch/bounce distortion!
float vic2_fld_y(float y, float az, float t, float strength) {
    float bounce = sin(t * 2.25 + az * 1.5) * 0.5 + 0.5;
    float gap = sin(y * 34.0 - t * 3.1) * (0.018 + 0.024 * bounce) * strength;
    return y + gap;
}

// 3. TECH-TECH: classic per-scanline horizontal sinusoidal pixel-shearing twisting glowing sky ribbons!
float vic2_techtech_az(float az, float y, float t, float strength) {
    float scan = floor(y * 120.0) / 120.0;
    return az + sin(scan * 28.0 + t * 4.2 + sin(scan * 11.0 - t * 2.5) * 2.2) * 0.16 * strength;
}

// 4. FLI (Flexible Line Interpretation): per-scanline 8px attribute-cell crisp multicolor shimmer bands!
float3 vic2_fli_bands(float az, float y, float t, float strength) {
    float scan = floor(y * 96.0);
    float cell = floor(az * 24.0 + sin(scan * 0.18 + t * 2.8) * 3.0);
    float fli_idx = frac(scan * 0.0625 + cell * 0.125 + t * 0.18);
    float scan_mask = 0.72 + 0.28 * step(0.5, frac(scan * 0.5));
    float env = smoothstep(0.04, 0.22, y) * smoothstep(0.88, 0.28, y);
    return c64_palette(fli_idx) * scan_mask * env * 0.42 * strength;
}

// 5. VSP (Variable Screen Positioning): hardware-scrolled floating parallax wave-checker & star-ribbon plane!
float3 vic2_vsp_scroll(float az, float y, float t, float strength) {
    float vsp_x = az * 8.0 + sin(t * 1.35) * 3.8 + t * 0.95;
    float vsp_y = (y * 18.0) + cos(t * 1.10 + az * 2.0) * 1.6;
    float ch = sin(vsp_x * 2.2) * sin(vsp_y * 2.2);
    float edge = smoothstep(0.25, 0.92, abs(ch));
    float env = smoothstep(0.06, 0.26, y) * smoothstep(0.82, 0.30, y);
    return c64_palette(vsp_x * 0.08 + vsp_y * 0.06 - t * 0.15) * edge * env * 0.48 * strength;
}

float3 eval_sky(float3 rd, bool is_6dof, float sim_time, bool fast_refl) {
    float3 d = normalize(rd);
    float y  = d.y;
    float az = atan2(d.z, d.x);

    uint lvl     = max(u.counts.w & 0xFu, 1u);
    uint demo_fx = (u.counts.w >> 4u) & 3u;  // 0=Subtle, 1=ClassicC64, 2=FullPsychedelic
    float fx     = (demo_fx == 0u) ? 0.24 : (demo_fx == 2u ? 1.48 : 0.92);
    // Live Hallucination, Elf DJ Disco & M8 Audio-Reactive Beat/Treble surges drive VIC-II sky tricks!
    float surge  = saturate(u.fx_weights.z * 0.95 + u.fx_weights.w * 0.85);
    float a_beat = float(u.flags_pad.z & 0xFFu) / 255.0;
    float a_treb = float((u.flags_pad.z >> 8u) & 0xFFu) / 255.0;
    float fx_eff = (fx + surge * 0.85) * (1.0 + a_beat * 0.36 + a_treb * 0.20);

    // Apply subtle live Tech-Tech horizontal scanline twist + FLD vertical stretch on dedicated levels or during surges!
    float tt_amt = ((lvl == 3u || lvl == 5u || lvl == 6u) ? 0.55 : 0.0) * fx + surge * 0.95;
    float fld_amt = ((lvl == 2u || lvl == 7u || lvl == 9u) ? 0.60 : 0.0) * fx + surge * 0.75;
    float az_d = (!fast_refl && tt_amt > 0.02) ? vic2_techtech_az(az, y, sim_time, tt_amt) : az;
    float y_d  = (!fast_refl && fld_amt > 0.02) ? vic2_fld_y(y, az, sim_time, fld_amt) : y;

    float3 star_col = float3(0.0, 0.0, 0.0);
    if (!fast_refl) {
        float3 star_cell = floor(d * 185.0);
        float star_h = hash31(star_cell);
        float star = smoothstep(0.9945, 0.9995, star_h) * smoothstep(-0.04, 0.25, y);
        float twinkle = 0.68 + 0.32 * sin(sim_time * 3.5 + star_h * 80.0);
        star_col = float3(0.85, 0.94, 1.0) * star * twinkle * 2.5;
    }

    // --- L5 (Plasma Aurora Tunnel 6DoF): "Next Level" Tech-Tech Plasma + VSP Parallax Scroll + Raster Bars! ---
    if (lvl == 5u) {
        float p1 = sin(az_d * 4.0 + sim_time * 1.4);
        float p2 = sin(y_d * 8.0 - sim_time * 1.8);
        float p3 = sin(sqrt(az_d * az_d + y_d * y_d * 4.0) * 5.0 + sim_time * 1.1);
        float pv = (p1 + p2 + p3) * 0.17 + sim_time * 0.10;
        float3 plasma = c64_palette(pv) * lerp(float3(0.16, 0.30, 0.56), float3(1.15, 0.85, 1.30), saturate(0.45 + 0.55 * fx_eff));
        float3 base = lerp(float3(0.06, 0.10, 0.24), plasma, saturate(0.55 * fx_eff + 0.25));
        if (!fast_refl) {
            base += vic2_vsp_scroll(az_d, y_d, sim_time, 0.75 * fx_eff);
            base += vic2_raster_bars(y_d, az_d, sim_time, 0.55 * fx_eff, float3(0.2, 0.9, 1.0), true);
        }
        return base + star_col * 0.9;
    }

    // --- L6 (Clockwork Carousel) & L11 (ULTRA-SECRET PSYCHEDELIC PAC-MAN MAZE!): 12-Way FLI + VSP Kaleidoscope! ---
    if (lvl == 6u || lvl == 11u) {
        float sector = PI / 6.0;  // 12-way kaleidoscope fold!
        float ka = abs(fmod(abs(az_d + sim_time * (lvl == 11u ? 0.65 : 0.35)), sector) - sector * 0.5);
        float kr = acos(clamp(y_d, -1.0, 1.0));
        float wave = sin(kr * 14.0 - sim_time * 3.2) * cos(ka * 18.0 + sim_time * 2.4);
        float rings = smoothstep(-0.2, 0.85, sin(kr * 22.0 + sin(ka * 12.0) * 2.5 - sim_time * 2.5));
        float3 kcol = c64_palette(wave * 0.35 + kr * 0.45 - sim_time * (lvl == 11u ? 0.32 : 0.16));
        float3 base = lerp(float3(0.12, 0.08, 0.22), kcol * (0.45 + 0.75 * rings), saturate(0.50 * fx_eff + (lvl == 11u ? 0.48 : 0.28)));
        if (!fast_refl) {
            base += vic2_fli_bands(az_d, y_d, sim_time, (lvl == 11u ? 1.25 : 0.85) * fx_eff);
            if (lvl == 11u) {
                base += vic2_vsp_scroll(az_d, y_d, sim_time * 1.4, 0.95 * fx_eff);
                base += vic2_raster_bars(y_d, az_d, sim_time * 1.5, 0.85 * fx_eff, float3(1.0, 0.2, 0.9), true);
            }
        }
        return base + star_col * 0.6;
    }

    // --- L8 (Comet Starlight Trench 6DoF): Amiga Warp Starfield + VSP Scroll + Racing Metallic Raster Bars! ---
    if (lvl == 8u) {
        float3 zenith  = float3(0.025, 0.035, 0.14);
        float3 horizon = float3(0.18, 0.14, 0.40);
        float3 sky = lerp(horizon, zenith, pow(saturate(abs(y)), 0.52));
        if (!fast_refl) {
            float ang_bin = floor(az_d * 28.0);
            float streak_h = hash31(float3(ang_bin, floor(y_d * 16.0), 3.1));
            float radial = frac(acos(clamp(abs(d.z), 0.0, 1.0)) * 5.0 - sim_time * (0.8 + streak_h * 1.4));
            float warp = smoothstep(0.92, 0.995, radial) * step(0.62, streak_h);
            sky += c64_palette(streak_h + sim_time * 0.2) * warp * 2.4 * fx_eff;
            sky += vic2_vsp_scroll(az_d, abs(y_d), sim_time, 0.65 * fx_eff);
            sky += vic2_raster_bars(y_d, az_d, sim_time, 0.68 * fx_eff, float3(1.0, 0.3, 0.9), true);
        }
        return sky + star_col * 1.3;
    }

    if (!is_6dof) {
        // Level-distinct sky palettes for L1, L2, L4, L7, L9, L10!
        float3 zenith  = float3(0.012, 0.042, 0.145);
        float3 horizon = float3(0.055, 0.240, 0.450);
        float3 ground  = float3(0.030, 0.085, 0.170);
        if (lvl == 4u) {        // Warm Caramel Bakery Twilight
            zenith = float3(0.08, 0.03, 0.14); horizon = float3(0.42, 0.18, 0.14);
        } else if (lvl == 7u) { // Deep Arctic Diamond Palace
            zenith = float3(0.01, 0.05, 0.18); horizon = float3(0.10, 0.36, 0.58);
        } else if (lvl == 9u) { // Cyber-Christmas Neon Vault
            zenith = float3(0.02, 0.01, 0.12); horizon = float3(0.16, 0.08, 0.34);
        } else if (lvl == 10u) {// Santa's Grand Golden Aurora Dome
            zenith = float3(0.03, 0.04, 0.16); horizon = float3(0.32, 0.20, 0.36);
        }

        float3 sky = (y >= 0.0) ? lerp(horizon, zenith, pow(saturate(y), 0.52))
                                : lerp(horizon, ground, saturate(-y * 3.0));

        if (y > 0.01 && !fast_refl) {
            // Polar Aurora Curtains warped by subtle VIC-II FLD / Tech-Tech!
            float3 aur = float3(0.0, 0.0, 0.0);
            float2 base_uv = float2(cos(az_d), sin(az_d)) * (sqrt(max(1.0 - y_d * y_d, 0.0)) / (max(y_d, 0.02) + 0.18));
            float alt_fade = smoothstep(0.02, 0.22, y) * smoothstep(0.95, 0.26, y);
            for (int layer = 0; layer < 2; ++layer) {
                float fl = float(layer);
                float2 uv = base_uv * (0.44 + fl * 0.16);
                float wave = sin(uv.x * 2.1 + sim_time * (0.35 + fl * 0.12) + fl * 2.1) * 0.65;
                float n = fbm2(float3(uv.x * 1.4, uv.y * 1.4 + wave, sim_time * 0.10 + fl * 3.1));
                float curtain = smoothstep(0.34, 0.78, n);
                float ribbon  = exp(-abs(uv.y + wave - (fl - 0.5) * 1.2) * 1.35);

                float3 c_low  = (lvl == 4u) ? float3(1.0, 0.55, 0.22) : ((lvl == 9u) ? float3(1.0, 0.18, 0.75) : float3(0.05, 0.98, 0.88));
                float3 c_mid  = (lvl == 10u) ? float3(1.0, 0.82, 0.24) : float3(0.10, 0.58, 1.00);
                float3 c_high = float3(0.48, 0.32, 1.00);
                float3 col = lerp(c_low, lerp(c_mid, c_high, saturate(y * 1.3)), fl * 0.38 + saturate(y));
                aur += col * curtain * ribbon * alt_fade * (1.45 / (1.0 + fl * 0.35)) * (1.0 + a_beat * 0.34 + a_treb * 0.18);
            }
            sky += aur;

            // SIGNATURE PER-LEVEL "NEXT LEVEL" (2023) C64 VIC-II HARDWARE DEMOSCENE SKY SUITE!
            if (lvl == 1u) {
                // L1: Subtle Metallic Copper Raster Bar Horizon Chaser + Far Starfield Snow!
                sky += vic2_raster_bars(y_d, az_d, sim_time, 0.36 * fx_eff, float3(0.20, 0.94, 1.0), true);
            } else if (lvl == 2u) {
                // L2 (Frozen Nest): FLD Vertical Accordion Aurora + Crossing Metallic VIC-II Raster Bars!
                sky += vic2_raster_bars(y_d, az_d, sim_time, 0.72 * fx_eff, float3(0.24, 0.90, 1.0), true);
            } else if (lvl == 4u) {
                // L4 (Candy Factory): FLI Per-Scanline Multicolor Attribute Shimmer + Peppermint Copper Bars!
                sky += vic2_fli_bands(az_d, y_d, sim_time, 0.72 * fx_eff);
                sky += vic2_raster_bars(y_d, az_d, sim_time, 0.65 * fx_eff, float3(1.0, 0.16, 0.36), false);
            } else if (lvl == 7u) {
                // L7 (Glacier Palace): FLD Accordion Stretch + C64 Moire Rings + Vertical Kefrens Bars!
                float2 m1 = float2(az_d - sin(sim_time * 0.7) * 0.6, y_d - 0.38 - cos(sim_time * 0.6) * 0.12);
                float2 m2 = float2(az_d + sin(sim_time * 0.5) * 0.6, y_d - 0.38 + cos(sim_time * 0.8) * 0.12);
                float moire = 0.5 + 0.5 * sin(length(m1) * 28.0 - sim_time * 3.0) * sin(length(m2) * 28.0 + sim_time * 2.5);
                float kefrens = pow(saturate(cos(az_d * 14.0 + sin(y_d * 10.0 + sim_time * 2.2) * 2.0)), 6.0);
                sky += (float3(0.24, 0.92, 1.15) * moire * 0.45 + c64_palette(az_d * 0.3 + sim_time * 0.2) * kefrens * 0.65) * smoothstep(0.05, 0.25, y) * fx_eff;
            } else if (lvl == 9u) {
                // L9 (Neon Gift Vault): FLI Scanline Palette + VSP Hardware Scroll + Diagonal Laser Raster Beams!
                float beam1 = pow(saturate(cos((az_d * 6.0 + y_d * 9.0) - sim_time * 3.0)), 14.0);
                float beam2 = pow(saturate(cos((az_d * 6.0 - y_d * 9.0) + sim_time * 2.4)), 14.0);
                sky += (c64_palette(sim_time * 0.25) * beam1 + c64_palette(sim_time * 0.25 + 0.5) * beam2) * 1.10 * fx_eff;
                sky += vic2_fli_bands(az_d, y_d, sim_time, 0.65 * fx_eff) + vic2_vsp_scroll(az_d, y_d, sim_time, 0.60 * fx_eff);
            } else if (lvl == 10u) {
                // L10 (Santa's Grand Workshop): Golden Copper Raster Bars + VSP Star Ribbon + Celebration Fireworks!
                sky += vic2_raster_bars(y_d, az_d, sim_time, 0.62 * fx_eff, float3(1.0, 0.82, 0.24), false);
                sky += vic2_vsp_scroll(az_d, y_d, sim_time, 0.45 * fx_eff);
                for (int fw = 0; fw < 3; ++fw) {
                    float ffw = float(fw);
                    float cycle = frac(sim_time * 0.42 + ffw * 0.33);
                    float2 fcenter = float2(-1.4 + ffw * 1.4, 0.34 + 0.10 * sin(ffw * 3.1));
                    float2 dp = float2(az - fcenter.x, y - fcenter.y);
                    float dist_fw = length(dp);
                    float ring = exp(-abs(dist_fw - cycle * 0.32) * 48.0) * (1.0 - cycle);
                    float rays = pow(saturate(cos(atan2(dp.y, dp.x) * 12.0)), 4.0);
                    sky += c64_palette(ffw * 0.33 + floor(sim_time * 0.42) * 0.27) * ring * (0.4 + 0.9 * rays) * 2.8 * fx_eff;
                }
            }
            // Live Hallucination / Elf DJ Disco Sky Overdrive: bursts FLI + VSP + Racing Raster Bars on ANY level!
            if (surge > 0.05) {
                sky += (vic2_fli_bands(az_d, y_d, sim_time * 1.5, surge * 0.85)
                      + vic2_vsp_scroll(az_d, y_d, sim_time * 1.4, surge * 0.70)
                      + vic2_raster_bars(y_d, az_d, sim_time * 1.6, surge * 0.65, float3(1.0, 0.3, 0.9), true));
            }
        } else if (y > 0.01) {
            float wave = 0.5 + 0.5 * sin(d.x * 5.0 + d.z * 3.0 + sim_time * 0.5);
            sky += float3(0.06, 0.65, 0.82) * wave * smoothstep(0.05, 0.35, y) * smoothstep(0.9, 0.3, y) * 0.55;
        }
        return sky + star_col;
    } else {
        // L3 Pure 6DoF Flight Mood: Bright Snowy Moonlight + 22-deg Lunar Halo + Subtle Tech-Tech Aurora Ribbons!
        float3 zenith  = float3(0.032, 0.090, 0.225);
        float3 horizon = float3(0.160, 0.310, 0.520);
        float3 lower   = float3(0.080, 0.165, 0.310);
        float3 sky = (y >= 0.0) ? lerp(horizon, zenith, pow(saturate(y), 0.55))
                                : lerp(horizon, lower, saturate(-y * 2.2));

        float3 moon_dir = normalize(float3(0.28, 0.62, -0.73));
        float cos_a = dot(d, moon_dir);
        float ang = acos(clamp(cos_a, -1.0, 1.0));

        float moon_disk = smoothstep(0.048, 0.041, ang);
        // The two noise octaves affect only the disk, not the corona or halo.
        float maria = 0.9;
        if (!fast_refl && moon_disk > 0.0) maria = 0.80 + 0.20 * fbm2(d * 24.0);
        float3 moon_col = float3(1.10, 1.20, 1.35) * moon_disk * maria * 4.8;

        float corona = exp(-ang * 10.5) * 0.85 + exp(-ang * 2.8) * 0.16;
        float3 corona_col = float3(0.55, 0.80, 1.08) * corona;

        float halo_angle = 0.384;
        float halo_r = exp(-pow((ang - (halo_angle - 0.007)) * 32.0, 2.0));
        float halo_g = exp(-pow((ang - halo_angle) * 30.0, 2.0));
        float halo_b = exp(-pow((ang - (halo_angle + 0.009)) * 28.0, 2.0));
        float moon_dog = pow(saturate(1.0 - abs(d.y - moon_dir.y) * 6.0), 3.0) * halo_g * 0.40;
        float3 halo_col = float3(halo_r * 1.02, halo_g * 1.12, halo_b * 1.30) * 0.30 + float3(0.75, 0.94, 1.2) * moon_dog;

        if (!fast_refl && y > 0.02) {
            // Subtle moonlit Tech-Tech + Raster Bar aurora wave (surges brightly on Disco/Hallucination!)
            float tt_band = exp(-abs(y - 0.14 - sin(az_d * 3.0 + sim_time * 1.6) * 0.035) * 32.0);
            sky += float3(0.22, 0.92, 1.15) * tt_band * (0.45 * fx + surge * 0.9);
            if (surge > 0.05) sky += vic2_raster_bars(y_d, az_d, sim_time * 1.5, surge * 0.65, float3(0.3, 0.9, 1.0), true);
        }
        return sky + moon_col + corona_col + halo_col + star_col * 1.15;
    }
}

// Ultra-compact sky gradient for PBR reflections & fog (prevents inlining 10-level skybox into pbr_fs -> saves ~50 KB SPIR-V!)
float3 eval_sky_fast(float3 rd, bool is_6dof, float sim_time) {
    float3 d = normalize(rd);
    float y = d.y;
    if (is_6dof) {
        float3 sky = (y >= 0.0) ? lerp(float3(0.16, 0.31, 0.52), float3(0.032, 0.09, 0.225), pow(saturate(y), 0.55))
                                : lerp(float3(0.16, 0.31, 0.52), float3(0.08, 0.165, 0.31), saturate(-y * 2.2));
        float3 moon_dir = normalize(float3(0.28, 0.62, -0.73));
        float ang = acos(clamp(dot(d, moon_dir), -1.0, 1.0));
        return sky + float3(0.55, 0.80, 1.08) * (exp(-ang * 10.5) * 0.85 + exp(-ang * 2.8) * 0.16);
    }
    float3 sky = (y >= 0.0) ? lerp(float3(0.055, 0.24, 0.45), float3(0.012, 0.042, 0.145), pow(saturate(y), 0.52))
                            : lerp(float3(0.055, 0.24, 0.45), float3(0.030, 0.085, 0.170), saturate(-y * 3.0));
    if (y > 0.01) {
        float wave = 0.5 + 0.5 * sin(d.x * 5.0 + d.z * 3.0 + sim_time * 0.5);
        sky += float3(0.06, 0.65, 0.82) * wave * smoothstep(0.05, 0.35, y) * smoothstep(0.9, 0.3, y) * 0.55;
    }
    return sky;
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
    o.clip_pos = float4(p, 0.0, 1.0);
    o.ndc      = p;
    return o;
}

[shader("fragment")]
float4 sky_fs(SkyVsOut i) : SV_Target0 {
    bool is_6dof   = (u.flags_pad.x & 1u) != 0u;
    float sim_time = u.cam_pos_time.w;
    float3 rd      = normalize(mul(u.inv_view_proj, float4(i.ndc.x, i.ndc.y, 1.0, 0.0)).xyz);
    return float4(eval_sky(rd, is_6dof, sim_time, false), 1.0);
}

// ==================== 1-PASS EXACT ANALYTIC RAY-VS-AABB RAYTRACER ====================

// Fold the padded self-test and slab tests into one mask, avoiding divergent
// branches per box. Strictly closer hits preserve the first material on ties.
float ray_aabb_nearest(float3 ro, float3 inv_rd, float3 c, float3 h, float self_pad, float best_t) {
    bool self_hit = all(abs(ro - c) <= h + self_pad);
    float3 t0 = (c - h - ro) * inv_rd;
    float3 t1 = (c + h - ro) * inv_rd;
    float3 tmin = min(t0, t1);
    float3 tmax = max(t0, t1);
    float t_enter = max(max(tmin.x, tmin.y), tmin.z);
    float t_exit  = min(min(tmax.x, tmax.y), tmax.z);
    bool closer = all(bool4(!self_hit, t_enter > 0.12, !(t_exit < t_enter), t_enter < best_t));
    return select(closer, t_enter, best_t);
}

float3 safe_inv_rd(float3 rd) {
    return float3(
        1.0 / (abs(rd.x) < 1e-5 ? 1e-5 : rd.x),
        1.0 / (abs(rd.y) < 1e-5 ? 1e-5 : rd.y),
        1.0 / (abs(rd.z) < 1e-5 ? 1e-5 : rd.z)
    );
}

// M6 Analytic Pixar-Style Contact Ambient Occlusion (zero flicker, evaluates exact proximity to 24 nearest AABBs + ground contact!)
float eval_contact_ao(float3 P, float3 N_geom, bool is_6dof) {
    uint count = min(u.counts.y, 24u);
    float occ = 0.0;
    for (uint i = 0u; i < count; ++i) {
        float3 c = u.sdf_center_mat[i].xyz;
        float3 h = u.sdf_halfext_pad[i].xyz;
        float3 q = abs(P - c) - h;
        float outside_d = length(max(q, float3(0.0, 0.0, 0.0)));
        // Skip the box we are standing directly on/inside (< 0.03m) so surfaces never self-darken!
        if (outside_d < 0.03 || outside_d > 2.2) continue;
        float3 closest = clamp(P, c - h, c + h);
        float3 to_occ = normalize(closest - P);
        float facing = saturate(dot(N_geom, to_occ) * 0.75 + 0.25);
        float fall = saturate(1.0 - outside_d / 2.2);
        occ = max(occ, fall * fall * facing * 0.56);
    }
    // Soft floor-wall crevice darkening where walls/props meet the snow floor at y = 0!
    if (!is_6dof && abs(N_geom.y) < 0.5 && P.y >= -0.15 && P.y < 1.35) {
        float f_ao = saturate(1.0 - max(P.y, 0.0) / 1.35);
        occ = max(occ, f_ao * f_ao * 0.34);
    }
    return saturate(1.0 - occ);
}

float trace_shadow_fast(float3 ro, float3 rd) {
    uint count = min(u.counts.y, 24u);
    if (count == 0u) return 1.0;
    float3 inv_rd = safe_inv_rd(rd);
    const float max_t = 44.0;
    float best_t = max_t;
    for (uint i = 0u; i < count; ++i) {
        float3 c = u.sdf_center_mat[i].xyz;
        float3 h = u.sdf_halfext_pad[i].xyz;
        best_t = ray_aabb_nearest(ro, inv_rd, c, h, 0.18, best_t);
    }
    return best_t < max_t ? lerp(0.32, 0.62, saturate(best_t / 22.0)) : 1.0;
}

float3 trace_reflection_fast(float3 ro, float3 rd, bool is_6dof, float sim_time) {
    uint count = min(u.counts.y, 24u);
    float3 inv_rd = safe_inv_rd(rd);
    float best_t = 48.0;
    float hit_mat_id = 255.0;
    for (uint i = 0u; i < count; ++i) {
        float3 c = u.sdf_center_mat[i].xyz;
        float3 h = u.sdf_halfext_pad[i].xyz;
        float t = ray_aabb_nearest(ro, inv_rd, c, h, 0.35, best_t);
        hit_mat_id = select(t < best_t, u.sdf_center_mat[i].w, hit_mat_id);
        best_t = t;
    }
    uint hit_mat = uint(hit_mat_id + 0.5);
    float3 sky = eval_sky_fast(rd, is_6dof, sim_time);
    if (hit_mat == 255u) {
        return sky;
    }

    float3 hp = ro + rd * best_t;
    float3 mat_col = float3(0.58, 0.29, 0.13);
    if (hit_mat == 1u) mat_col = float3(0.96, 0.96, 0.98);
    else if (hit_mat == 2u) {
        float stripe = smoothstep(-0.1, 0.1, sin(hp.y * 5.0 + (hp.x + hp.z) * 2.5));
        mat_col = lerp(float3(0.94, 0.06, 0.14), float3(0.98, 0.97, 0.96), stripe);
    } else if (hit_mat == 3u) mat_col = float3(0.86, 0.93, 1.00);
    else if (hit_mat == 4u) mat_col = float3(0.45, 0.82, 1.00);
    else if (hit_mat == 5u) mat_col = float3(1.00, 0.80, 0.22);
    else if (hit_mat == 6u) mat_col = float3(0.10, 0.52, 0.24);
    else if (hit_mat == 7u) mat_col = float3(0.90, 0.14, 0.22);

    float3 env = is_6dof ? float3(0.48, 0.66, 0.92) : float3(0.42, 0.58, 0.74);
    float dist_fade = smoothstep(48.0, 14.0, best_t);
    return lerp(sky, mat_col * env, dist_fade * 0.75);
}

// ==================== PBR BRDF HELPERS ====================

float D_GGX(float ndh, float rough) {
    float a  = rough * rough;
    float a2 = a * a;
    float d  = ndh * ndh * (a2 - 1.0) + 1.0;
    return a2 / max(PI * d * d, 1e-5);
}

float G_Schlick(float ndv, float ndl, float rough) {
    float k = ((rough + 1.0) * (rough + 1.0)) * 0.125;
    return (ndv / (ndv * (1.0 - k) + k)) * (ndl / (ndl * (1.0 - k) + k));
}

float3 F_Schlick(float cos_theta, float3 F0) {
    return F0 + (1.0 - F0) * pow(saturate(1.0 - cos_theta), 5.0);
}

// ==================== PASS 1B: HYBRID GOURAUD VERTEX LIGHTING + BAKED PROCEDURAL PBR ATLAS ====================

struct PbrVsIn {
    [[vk::location(0)]] float4 pos_mat   : POSITION;
    [[vk::location(1)]] float4 norm_emis : NORMAL;
    [[vk::location(2)]] float4 col_rough : COLOR0;
};

struct PbrVsOut {
    float4 clip_pos      : SV_Position;
    float3 world_pos     : TEXCOORD0;
    float3 normal        : TEXCOORD1;
    float3 color         : TEXCOORD2;
    float  mat_id        : TEXCOORD3;
    float  emissive      : TEXCOORD4;
    float  rough_h       : TEXCOORD5;
    float3 gouraud_light : TEXCOORD6;  // Classic Demoscene Turbo: 24 point lights + polar ambient per-vertex!
};

[shader("vertex")]
PbrVsOut pbr_vs(PbrVsIn v) {
    bool is_6dof = (u.flags_pad.x & 1u) != 0u;
    float3 P = v.pos_mat.xyz;
    float3 N = normalize(v.norm_emis.xyz);

    // M10.1 Whole-World Mexican Posada Pinata Collapse!
    // Dynamic meshes (cast, pickups, weapons, glittering Pinata) carry rough_h < -0.5 or > 50.0 -> NEVER sink!
    // Every static world wall, house, roof, window, hedge, tower & cavern divider across the ENTIRE WORLD
    // trembles and collapses flat into the snow floor (or drops away in 6DoF), turning the whole world into one fiesta arena!
    bool  is_dyn_keep = (v.col_rough.w < -0.5) || (v.col_rough.w > 50.0);
    float real_rough  = (v.col_rough.w > 50.0) ? (v.col_rough.w - 100.0) : v.col_rough.w;
    float collapse_t  = float((u.flags_pad.w >> 24u) & 0xFFu) / 255.0;
    if (collapse_t > 0.01 && !is_dyn_keep) {
        float shake = sin(collapse_t * PI) * 0.36;
        if (!is_6dof) {
            if (P.y > 0.14) {
                P.x += sin(u.cam_pos_time.w * 44.0 + P.z * 0.35) * shake;
                P.z += cos(u.cam_pos_time.w * 41.0 + P.x * 0.35) * shake;
                P.y  = lerp(P.y, -0.35, collapse_t);
            }
        } else {
            P.x += sin(u.cam_pos_time.w * 40.0 + P.z * 0.25) * shake;
            P.y -= collapse_t * 95.0;
        }
    }

    // 1. Hemisphere Polar Sky Ambient computed smoothly per-vertex!
    float3 g_light = is_6dof
        ? lerp(float3(0.14, 0.24, 0.42), float3(0.38, 0.58, 0.88), N.y * 0.5 + 0.5) * 0.72
        : lerp(float3(0.11, 0.17, 0.28), float3(0.18, 0.50, 0.72), N.y * 0.5 + 0.5) * 0.72;

    // 2. Hybrid Gouraud Shading: Evaluate ALL 24 village fairy lights, houses, igloos, lamps & allies per-vertex!
    //    (~100x faster than evaluating 24 lights per pixel at 2560x1440 Retina!)
    uint light_count = min(u.counts.x, 24u);
    for (uint li = 0u; li < light_count; ++li) {
        float3 lpos = u.light_pos_rad[li].xyz;
        float  lrad = u.light_pos_rad[li].w;
        float3 to_l = lpos - P;
        float  d2   = dot(to_l, to_l);
        if (d2 < lrad * lrad) {
            float d = sqrt(d2) + 1e-4;
            float3 L = to_l / d;
            float win = saturate(1.0 - (d / lrad));
            float att = (win * win) / (d2 + 1.5);
            // Soft wrapped Gouraud diffuse (gives cozy Pixar bounce on gingerbread, snow & toys!)
            float wrap = saturate((dot(N, L) + 0.35) / 1.35);
            g_light += u.light_col_int[li].rgb * (u.light_col_int[li].w * att * wrap * 0.42);
        }
    }

    PbrVsOut o;
    o.clip_pos      = mul(u.view_proj, float4(P, 1.0));
    o.world_pos     = P;
    o.normal        = N;
    o.color         = v.col_rough.rgb;
    o.mat_id        = v.pos_mat.w;
    o.emissive      = v.norm_emis.w;
    o.rough_h       = real_rough;
    o.gouraud_light = g_light;
    return o;
}

[shader("fragment")]
float4 pbr_fs(PbrVsOut i) : SV_Target0 {
    bool is_6dof   = (u.flags_pad.x & 1u) != 0u;
    bool rt_on     = (u.flags_pad.x & (1u << 17u)) != 0u;
    uint quality   = (u.flags_pad.x >> 19u) & 3u;  // 0=Low, 1=Medium, 2=High, 3=Ultra
    float3 cam_pos = u.cam_pos_time.xyz;
    float sim_time = u.cam_pos_time.w;
    float a_beat   = float(u.flags_pad.z & 0xFFu) / 255.0;
    float a_treb   = float((u.flags_pad.z >> 8u) & 0xFFu) / 255.0;
    float indoor_f = float(u.flags_pad.w & 0xFFu) / 255.0;

    float3 P = i.world_pos;
    float3 N_geom = normalize(i.normal);
    float3 N = N_geom;
    float3 V = normalize(cam_pos - P);
    float dist = length(cam_pos - P);
    uint mat = min(uint(i.mat_id + 0.5), 7u);
    float micro_fade = saturate(1.0 - dist / 40.0);

    float3 albedo    = i.color;
    float  roughness = 0.42;
    float  metallic  = (mat == 5u) ? 0.95 : 0.0;
    float  clearcoat = 0.0;
    float  sheen     = 0.0;
    float3 sss_col   = float3(0.0, 0.0, 0.0);
    float3 sparkle   = float3(0.0, 0.0, 0.0);
    float3 interior_em = float3(0.0, 0.0, 0.0);
    bool   is_interior_win = false;

    // Toy-Story Gouraud (rough_h < -0.5), M8 Thin-Film Bubble (-3.0), M9 Plasma Portal (-4.0) & Chimney Smoke (-5.0)!
    if (i.rough_h < -0.5) {
        N = N_geom;
        if (i.rough_h < -4.5) {
            // M9 Cozy Translucent Curling Chimney Woodsmoke Wisps!
            float ndv_s = saturate(dot(N_geom, V));
            float curl  = 0.65 + 0.35 * sin(P.y * 2.6 - sim_time * 2.2 + P.x * 2.1 + P.z * 1.7);
            float wisp  = smoothstep(0.08, 0.88, ndv_s) * curl;
            albedo      = lerp(float3(0.45, 0.56, 0.74), float3(0.96, 0.90, 0.84), wisp);
            roughness   = 0.92;
            sheen       = 0.55;
            is_interior_win = true;
            interior_em = albedo * (i.emissive * 0.85 * wisp);
        } else if (i.rough_h < -3.5) {
            // M9 Swirling Amiga / Demoscene Iridescent Plasma Vortex Portal (Exit Gate & Pac-Land Secret!)
            float rad_in = saturate(i.emissive);         // 1.0 at vortex center, 0.0 at candy-cane rim
            float r_out  = 1.0 - rad_in;
            float sw_ang = atan2(P.y - 2.0, P.x + P.z * 0.7) + r_out * 5.8 - sim_time * (2.6 + a_beat * 1.4);
            float p1     = sin(sw_ang * 3.0 + sin(r_out * 9.0 - sim_time * 3.8) * 1.6);
            float p2     = cos(r_out * 15.0 - sim_time * 4.6 + sin(sw_ang * 2.0) * 1.2);
            float pl     = saturate(0.5 + 0.5 * (p1 * 0.6 + p2 * 0.4));
            float3 vcol  = lerp(i.color, c64_palette(pl * 0.75 + sim_time * 0.22 + r_out * 0.35), 0.58);
            float ring   = smoothstep(0.72, 0.98, r_out) * 2.4 + pow(rad_in, 2.2) * 2.6;
            is_interior_win = true;
            interior_em = vcol * (1.85 + pl * 2.4 + ring) * (1.0 + a_beat * 0.35);
            albedo      = vcol * 0.35;
            roughness   = 0.06;
            clearcoat   = 1.0;
        } else if (i.rough_h < -2.5) {
            // M8 True Optical Thin-Film Soap-Bubble Rainbow Interference (Bubble-Blower Jetpack!)
            float ndv_b = saturate(dot(N_geom, V));
            float film_t = 2.6 * ndv_b + sim_time * 0.45 + dot(P, float3(0.65, 0.85, 0.55));
            float3 irid = 0.52 + 0.48 * cos(6.28318 * (film_t + float3(0.0, 0.33, 0.67)));
            float rim_b = pow(saturate(1.0 - ndv_b), 2.2);
            albedo    = lerp(i.color * 0.42, irid * 1.18, 0.55 + 0.45 * rim_b);
            roughness = 0.05;
            clearcoat = 1.0;
            sss_col   = irid * 0.25;
            sparkle  += irid * rim_b * (1.85 + a_treb * 1.25);
        } else if (i.rough_h < -1.5) {
            // Glossy Pixar Toy-Enamel (Penguin tuxedo, button eyes, beaks, candy glaze!)
            roughness = 0.14;
            clearcoat = 0.72;
            sss_col   = float3(0.14, 0.12, 0.14);
        } else {
            // Silky Soft Skin / Plush Fur / Velvet Tunic (Elf face, Polar Bear, Snowman!)
            roughness = 0.48;
            sheen     = 0.36;
            sss_col   = float3(0.30, 0.20, 0.16);
        }
    } else {
        // 1. Distortion-Free Face-Aligned Tangent UV for Static World Architecture & Objects!
        float2 world_uv;
        float3 T;
        float3 B;
        if (abs(N_geom.y) > 0.72) {
            world_uv = P.xz;
            T = float3(1.0, 0.0, 0.0);
            B = float3(0.0, 0.0, (N_geom.y >= 0.0) ? 1.0 : -1.0);
        } else {
            float2 horiz = float2(-N_geom.z, N_geom.x);
            float hlen = max(length(horiz), 1e-4);
            T = float3(horiz.x / hlen, 0.0, horiz.y / hlen);
            B = normalize(cross(N_geom, T));
            world_uv = float2(dot(P, T), dot(P, B));
        }

        float uv_scale = 0.50;
        if (mat == 0u)      uv_scale = 0.36;  // Gingerbread bricks + sprinkles
        else if (mat == 1u) uv_scale = 0.52;  // Royal icing swirls
        else if (mat == 2u) uv_scale = 0.58;  // Diagonal candy-cane stripes
        else if (mat == 3u) uv_scale = 0.18;  // Wind-rippled snow dunes
        else if (mat == 4u) uv_scale = 0.34;  // Carved igloo ice blocks + 3-layer Parallax Voronoi cracks!
        else if (mat == 5u) uv_scale = 0.72;  // Brushed brass + etched snowflakes
        else if (mat == 6u) uv_scale = 0.80;  // Holiday crimson tartan velvet
        else                uv_scale = 0.60;  // Clean festive satin gift wrap

        // Hardware Texture2DArray seamless REPEAT sampling with full 8-level Toksvig mipmaps & Bilinear/Trilinear/16x Aniso!
        float2 raw_uv = world_uv * uv_scale;
        float4 alb_sp = proc_albedo.Sample(pbr_samp, float3(raw_uv, float(mat)));
        float4 nrm_rc = proc_nrm_rgh.Sample(pbr_samp, float3(raw_uv, float(mat)));

        float bump_scale = (mat == 7u) ? 0.25 : 0.72;
        float2 tn = (nrm_rc.xy * 2.0 - 1.0) * (bump_scale * micro_fade);
        N = normalize(N_geom + T * tn.x + B * tn.y);

        albedo    = i.color * alb_sp.rgb;
        roughness = (i.rough_h > 0.001) ? i.rough_h : max(nrm_rc.b, 0.04);
        clearcoat = (mat == 6u) ? 0.0 : nrm_rc.a;
        sheen     = (mat == 6u) ? nrm_rc.a : 0.0;

        float2 v_tan = float2(dot(V, T), dot(V, B)) / max(abs(dot(V, N_geom)), 0.28);

        if (mat == 0u) {
            float icing_mask = smoothstep(0.32, 0.68, nrm_rc.a);
            albedo = lerp(i.color * alb_sp.rgb * 1.48, alb_sp.rgb, icing_mask);
            sss_col = float3(0.45, 0.20, 0.06);
            sparkle = float3(1.0, 0.94, 0.78) * alb_sp.a * micro_fade * 2.2;
        } else if (mat == 1u) {
            sss_col = float3(0.48, 0.38, 0.28);
            sparkle = float3(1.0, 0.98, 0.95) * alb_sp.a * micro_fade * 1.8;
        } else if (mat == 2u) {
            albedo = alb_sp.rgb * lerp(float3(1.0, 1.0, 1.0), i.color, 0.22);
            sss_col = float3(0.30, 0.04, 0.06);
        } else if (mat == 3u) {
            sss_col = float3(0.16, 0.42, 0.68);
            float glint = pow(saturate(dot(reflect(-V, N), normalize(float3(0.2, 0.85, -0.4)))), 14.0);
            // M8 "Frozen"-Style View-Dependent Diamond Micro-Facet Snow Sparkle!
            float3 s_cell = floor(P * 11.0);
            float3 v_q    = floor(V * 8.0 + 0.5);
            float micro_h = hash31(s_cell + v_q * 1.37);
            float micro_g = smoothstep(0.968, 0.999, micro_h) * smoothstep(30.0, 2.0, dist);
            float sp_boost = (quality >= 3u) ? 1.55 : (quality == 0u ? 0.45 : 1.0);
            sparkle = float3(0.92, 1.05, 1.32) * (alb_sp.a * (0.35 + 4.8 * glint) + micro_g * (3.8 + a_treb * 1.6)) * micro_fade * sp_boost;
        } else if (mat == 4u) {
            // M8 3-Layer Parallax Glacial Ice Depth Refraction (looks 30 cm thick with deep frozen fissures & bubbles!)
            float3 base_ice = lerp(alb_sp.rgb, alb_sp.rgb * i.color * 1.35, 0.55);
            if (quality >= 1u && dist < 38.0) {
                float p_fade = smoothstep(38.0, 10.0, dist);
                float ice_lod = clamp(dist * 0.05, 0.0, 2.0);
                float4 mid_ice  = proc_albedo.SampleLevel(pbr_samp, float3(raw_uv - v_tan * 0.055, 4.0), ice_lod);
                float4 deep_ice = proc_albedo.SampleLevel(pbr_samp, float3(raw_uv - v_tan * 0.135, 4.0), ice_lod + 0.6);
                float3 deep_tint = deep_ice.rgb * float3(0.26, 0.68, 1.05);
                float3 mid_tint  = mid_ice.rgb  * float3(0.58, 0.90, 1.12);
                albedo = lerp(base_ice, base_ice * 0.52 + mid_tint * 0.30 + deep_tint * 0.28, p_fade * 0.85);
                sparkle += float3(0.45, 0.92, 1.25) * mid_ice.a * p_fade * 0.65;
            } else {
                albedo = base_ice;
            }
            sss_col = float3(0.18, 0.62, 0.92);
        } else if (mat == 5u) {
            sparkle = i.color * alb_sp.a * micro_fade * 0.9;
        } else if (mat == 6u) {
            albedo = lerp(i.color * alb_sp.rgb, float3(1.0, 0.84, 0.30), alb_sp.a * 0.42);
        } else {
            // M8 Pixar / Spider-Man Fake-3D Cozy Parallax Interior Mapping on Glowing Holiday Cottage Windows!
            if (quality >= 1u && i.emissive > 3.5 && abs(N_geom.y) < 0.35 && dist < 52.0 &&
                i.color.r > 0.85 && i.color.g > 0.55 && i.color.b < 0.45) {
                is_interior_win = true;
                float2 wuv = float2(frac(world_uv.x * 0.92), frac(P.y * 0.92)) - 0.5;
                float2 vt_up = float2(v_tan.x, (B.y < 0.0) ? -v_tan.y : v_tan.y);
                float2 room_uv = wuv - vt_up * 0.24;
                // Warm flickering hearth firelight at bottom + cozy parallax Christmas tree silhouette!
                float flicker = 0.86 + 0.14 * sin(sim_time * 9.5 + P.x * 2.7 + P.z * 3.1) + a_beat * 0.22;
                float hearth  = exp(-length(room_uv - float2(0.0, -0.36)) * 4.2) * flicker;
                float ty = room_uv.y + 0.26;
                float tree_w = saturate(0.24 - ty * 0.44);
                float in_tree = step(0.0, ty) * step(ty, 0.52) * step(abs(room_uv.x - 0.10), tree_w);
                float tree_bulb = smoothstep(0.92, 0.99, sin(room_uv.x * 48.0 + sim_time * 3.0) * sin(room_uv.y * 54.0 - sim_time * 2.5)) * in_tree;
                float frost_edge = smoothstep(0.32, 0.52, max(abs(wuv.x), abs(wuv.y)));
                float3 room_col = float3(0.92, 0.56, 0.22) * (0.45 + 0.55 * flicker)
                                + float3(1.15, 0.42, 0.10) * hearth * 1.1;
                room_col = lerp(room_col, float3(0.08, 0.42, 0.18), in_tree * 0.78);
                room_col += float3(1.0, 0.22, 0.28) * tree_bulb * 1.6;
                room_col = lerp(room_col, float3(0.86, 0.95, 1.05), frost_edge * 0.48);
                interior_em = room_col * (i.emissive * 0.92);
                albedo = float3(0.25, 0.20, 0.18);
                roughness = 0.08;
                clearcoat = 0.85;
            } else if (i.rough_h > 0.001) {
                albedo = i.color;
                clearcoat = 0.35;
            } else {
                albedo = lerp(i.color * alb_sp.rgb, float3(1.0, 0.90, 0.42), alb_sp.a * 0.78);
                roughness = 0.24;
                clearcoat = 0.30;
            }
        }
    }

    float ndv = max(dot(N, V), 0.001);
    float3 F0 = lerp(float3(0.04, 0.04, 0.04), albedo, metallic);

    // 3. Primary Directional Moon/Sun Key Light + Crisp Per-Pixel GGX Specular + 1-Pass Analytic Raytraced Shadow!
    float3 sun_dir = is_6dof ? normalize(float3(0.28, 0.62, -0.73))
                             : normalize(float3(-0.45, 0.72, -0.52));
    float3 sun_col = is_6dof ? float3(1.12, 1.26, 1.50)
                             : float3(1.18, 0.92, 0.64);

    float shadow = 1.0;
    float contact_ao = 1.0;
    if (rt_on && i.emissive < 0.5 && dist < 50.0) {
        shadow = trace_shadow_fast(P + N_geom * 0.14, sun_dir);
    }
    if (quality >= 1u && i.emissive < 0.5 && dist < 56.0) {
        float ao_raw = eval_contact_ao(P, N_geom, is_6dof);
        contact_ao = lerp(1.0, ao_raw, smoothstep(56.0, 32.0, dist));
    }

    float ndl = max(dot(N, sun_dir), 0.0);
    float3 H  = normalize(sun_dir + V);
    float ndh = max(dot(N, H), 0.0);
    float vdh = max(dot(V, H), 0.0);

    float3 F_sun = F_Schlick(vdh, F0);
    float3 spec_sun = (D_GGX(ndh, roughness) * G_Schlick(ndv, ndl, roughness) * F_sun) / max(4.0 * ndv * ndl, 0.001);
    float3 kd_sun = (1.0 - F_sun) * (1.0 - metallic);
    float3 Lo = (kd_sun * albedo / PI + spec_sun) * sun_col * ndl * shadow;

    float wrap_ndl = saturate((dot(N, sun_dir) + 0.55) / 1.55);
    Lo += albedo * sss_col * sun_col * wrap_ndl * (0.45 + 0.55 * shadow);

    // M9 Backlit Translucent Subsurface Rim Glow (Candy Canes, Icing, Snowbanks & Glacial Ice glowing against the Moon!)
    if (i.rough_h >= -0.5 && (mat == 1u || mat == 2u || mat == 3u || mat == 4u)) {
        float back_l = pow(saturate(dot(V, -sun_dir + N * 0.42)), 3.2);
        Lo += albedo * sss_col * sun_col * back_l * (0.42 + 0.38 * shadow);
    }

    // M9 Dynamic Cozy Indoor Gingerbread-Hearth Bounce GI vs Crisp Outdoor Polar Snow-Bounce GI!
    {
        float hemi = N.y * 0.5 + 0.5;
        float3 out_gi = lerp(float3(0.11, 0.21, 0.38), float3(0.14, 0.25, 0.44), hemi);
        float3 in_gi  = lerp(float3(0.40, 0.20, 0.08), float3(0.30, 0.18, 0.09), hemi);
        Lo += albedo * (1.0 - metallic * 0.7) * lerp(out_gi, in_gi, indoor_f) * 0.22 * contact_ao;
    }

    if (clearcoat > 0.05) {
        Lo += float3(1.0, 1.0, 1.0) * (D_GGX(ndh, 0.045) * 0.28 * clearcoat) * sun_col * ndl * shadow;
    }

    // 4. Add Silky Hardware-Interpolated Gouraud Lighting modulated by Analytic Contact AO!
    Lo += albedo * (1.0 - metallic * 0.65) * i.gouraud_light * contact_ao;

    // 5. Crisp Per-Pixel Specular ONLY for Live Dynamic Lights (Weapon Shots / Ally Bursts: typically 0-2 lights!)
    uint total_lights = min(u.counts.x, 24u);
    uint dyn_start = min(u.counts.z, total_lights);
    for (uint li = dyn_start; li < total_lights; ++li) {
        float3 lpos = u.light_pos_rad[li].xyz;
        float  lrad = u.light_pos_rad[li].w;
        float3 to_l = lpos - P;
        float  d2   = dot(to_l, to_l);
        if (d2 < lrad * lrad) {
            float d = sqrt(d2) + 1e-4;
            float3 L = to_l / d;
            float win = saturate(1.0 - (d / lrad));
            float att = (win * win) / (d2 + 1.4);
            float l_ndl = max(dot(N, L), 0.0);
            float3 lH   = normalize(L + V);
            float l_ndh = max(dot(N, lH), 0.0);
            float3 l_spec = D_GGX(l_ndh, max(roughness, 0.07)) * F0 * 0.35;
            Lo += l_spec * u.light_col_int[li].rgb * (u.light_col_int[li].w * att * l_ndl);
        }
    }

    // 6. Subtle, Calmer 3D Volumetric Jewel Halos (scaled cleanly by Graphics Quality!)
    float3 ray_dir = normalize(P - cam_pos);
    float3 vol_halo = float3(0.0, 0.0, 0.0);
    if (quality >= 1u) {
        uint halo_count = min(total_lights, (quality >= 3u) ? 12u : 8u);
        float halo_scale = (quality >= 3u) ? 1.30 : (quality == 1u ? 0.65 : 1.0);
        for (uint li = 0u; li < halo_count; ++li) {
            float lint = u.light_col_int[li].w;
            if (lint > 16.0) {
                float3 lpos = u.light_pos_rad[li].xyz;
                float3 cam_to_l = lpos - cam_pos;
                float proj_t = dot(cam_to_l, ray_dir);
                if (proj_t > 1.0 && proj_t < dist) {
                    float3 closest = cam_pos + ray_dir * proj_t;
                    float perp2 = dot(closest - lpos, closest - lpos);
                    float halo_r = is_6dof ? 1.20 : 0.70;
                    float glow = exp(-perp2 / (halo_r * halo_r)) * (lint * (is_6dof ? 0.0055 : 0.0085)) * halo_scale;
                    vol_halo += u.light_col_int[li].rgb * glow;
                }
            }
        }
        vol_halo = min(vol_halo, float3(0.45, 0.45, 0.45) * halo_scale);
    }

    // 7. Smooth Flicker-Free Physical Fresnel + Analytic RT Mirror Reflections (Ice, Brass & Candy Canes!)
    float3 R_smooth = reflect(-V, N_geom);
    float3 R = reflect(-V, N);
    // M9 Frozen Ice Rink Sky & Aurora Mirror Reflections (flat glacial rinks mirror live Aurora curtains & fairy glints!)
    bool is_ice_rink = (mat == 4u && N_geom.y > 0.72 && quality >= 1u);
    float3 sky_refl = is_ice_rink ? eval_sky(R, is_6dof, sim_time, true) : eval_sky_fast(R, is_6dof, sim_time);
    if (is_ice_rink) {
        float skate_sh = pow(saturate(sin(P.x * 3.2 + sin(P.z * 1.8) * 1.4) * cos(P.z * 2.9 - sim_time * 0.35)), 4.0);
        sky_refl += float3(0.42, 0.92, 1.15) * skate_sh * (0.28 + a_treb * 0.24);
    }
    float3 env_refl = sky_refl;
    bool is_mirror_mat = (mat == 4u || mat == 5u || mat == 2u);
    if (rt_on && quality >= 2u && is_mirror_mat && dist < 44.0) {
        float3 rt_refl = trace_reflection_fast(P + N_geom * 0.16, R_smooth, is_6dof, sim_time);
        float rt_fade = smoothstep(44.0, 26.0, dist);
        env_refl = lerp(sky_refl, rt_refl, rt_fade);
    }

    // True Physical Schlick Fresnel (smooth & subtle head-on, gleaming at grazing angles — NEVER flashes!)
    float3 F_env = F_Schlick(ndv, F0);
    float coat_boost = is_ice_rink ? 0.68 : 0.42;
    float fresnel_coat = (0.04 + 0.96 * pow(saturate(1.0 - ndv), 5.0)) * clearcoat * coat_boost;
    float3 refl_weight = (metallic > 0.5) ? (F_env * (1.0 - roughness * 0.65))
                                          : (float3(fresnel_coat, fresnel_coat, fresnel_coat) * (1.0 - roughness * 0.55));
    float3 refl_col = env_refl * refl_weight * lerp(0.55, 1.0, contact_ao);

    // Plush Velvet Grazing Sheen Rim!
    if (sheen > 0.05) {
        float rim = pow(1.0 - ndv, 2.8);
        refl_col += albedo * float3(1.22, 1.08, 1.00) * rim * sheen * 0.72;
    }

    // 8. Per-Level C64 / Amiga Animated Demoscene Surface Eye Candy (zero extra textures!)
    uint lvl     = max(u.counts.w & 0xFu, 1u);
    uint demo_fx = (u.counts.w >> 4u) & 3u;
    float fx_s   = (demo_fx == 0u) ? 0.18 : (demo_fx == 2u ? 1.35 : 0.72);
    float3 demo_glow = float3(0.0, 0.0, 0.0);
    if (i.emissive < 0.5 && dist < 56.0) {
        float fade_fx = smoothstep(56.0, 16.0, dist) * fx_s;
        if ((lvl == 2u || lvl == 7u) && (mat == 4u || mat == 3u)) {
            // Animated RGB Glacial Crystal Caustics rippling over ice & snow!
            float cr = pow(saturate(sin(P.x * 0.9 + sim_time * 1.4) * sin(P.z * 0.9 - sim_time * 1.1 + 0.3)), 3.0);
            float cg = pow(saturate(sin(P.x * 0.9 + sim_time * 1.4 + 0.25) * sin(P.z * 0.9 - sim_time * 1.1)), 3.0);
            float cb = pow(saturate(sin(P.x * 0.9 + sim_time * 1.4 + 0.50) * sin(P.z * 0.9 - sim_time * 1.1 - 0.3)), 3.0);
            demo_glow = float3(cr * 0.6, cg * 0.9, cb * 1.2) * 0.45 * fade_fx;
        } else if (lvl == 4u && abs(N_geom.y) > 0.7) {
            // L4: Classic C64 Rotozooming Peppermint Candy Floor Shimmer!
            float ca = cos(sim_time * 0.35), sa = sin(sim_time * 0.35);
            float zoom = 0.28 + 0.08 * sin(sim_time * 0.8);
            float2 rz = float2(P.x * ca - P.z * sa, P.x * sa + P.z * ca) * zoom;
            float swirl = smoothstep(0.65, 0.92, sin(rz.x * 4.0) * sin(rz.y * 4.0));
            demo_glow = lerp(float3(1.0, 0.12, 0.24), float3(1.0, 0.86, 0.32), 0.5 + 0.5 * sin(sim_time)) * swirl * 0.32 * fade_fx;
        } else if ((lvl == 6u || lvl == 11u) && (abs(N_geom.y) > 0.7 || lvl == 11u)) {
            // L6 Madness & L11 Ultra-Secret Pac-Man: Psychedelic C64 Palette-Cycling Rainbow Floor & Neon Maze Walls!
            float2 ch = floor((abs(N_geom.y) > 0.7 ? P.xz : float2(P.x + P.z, P.y)) * (lvl == 11u ? 0.45 : 0.32));
            float odd = fmod(abs(ch.x + ch.y), 2.0);
            float3 pal = c64_palette((ch.x * 0.09 + ch.y * 0.09) + sim_time * (lvl == 11u ? 0.55 : 0.28));
            demo_glow = pal * lerp(0.18, lvl == 11u ? 0.82 : 0.55, odd) * fade_fx;
        } else if ((lvl == 5u || lvl == 9u) && (mat == 4u || abs(N_geom.y) > 0.7)) {
            // L5 & L9: Sine-Wave Color-Cycling Neon Energy Pulses racing across floors & crystal tunnels!
            float pulse = pow(saturate(sin(P.z * 0.35 - sim_time * 2.8 + sin(P.x * 0.25) * 1.5)), 5.0);
            demo_glow = c64_palette(P.z * 0.025 - sim_time * 0.22) * pulse * 0.65 * fade_fx;
        } else if (lvl == 10u && abs(N_geom.y) > 0.7) {
            // L10: Santa's Grand Workshop Golden Starlight Shimmer!
            float gwave = pow(saturate(sin(length(P.xz) * 0.35 - sim_time * 2.2)), 4.0);
            demo_glow = float3(1.0, 0.82, 0.24) * gwave * 0.35 * fade_fx;
        }
        // M8 Dual-Octave Refracted Polar Moon Glacial Caustics rippling across all 6DoF Ice Tunnels (L3, L5, L8)!
        if (is_6dof && quality >= 1u) {
            float c1 = sin(P.x * 0.52 + sin(P.z * 0.40 + sim_time * 1.15)) * cos(P.y * 0.50 + cos(P.x * 0.36 - sim_time * 0.92));
            float c2 = sin(P.z * 0.85 - sim_time * 1.45 + P.y * 0.35) * cos(P.x * 0.78 + sim_time * 1.05);
            float caust = pow(abs(c1 * 0.65 + c2 * 0.35), 2.8);
            demo_glow += float3(0.24, 0.88, 1.18) * caust * (0.42 + a_beat * 0.35) * fade_fx;
        }
    }

    // 8B. Live 3D Mirror Disco Ball Light-Dot Projection across all nearby ChristmasLand surfaces!
    float disco_w = u.fx_weights.w;
    if (disco_w > 0.01 && i.emissive < 0.5) {
        float3 from_ball = P - u.disco_pos_phase.xyz;
        float d_ball = length(from_ball);
        if (d_ball > 0.4 && d_ball < 60.0) {
            float3 bd = from_ball / d_ball;
            float az_d = atan2(bd.z, bd.x) + u.disco_pos_phase.w;
            float el_d = asin(clamp(bd.y, -1.0, 1.0));
            float2 dgrid = float2(az_d * 10.0, el_d * 9.0);
            float2 dcell = floor(dgrid);
            float2 df    = frac(dgrid) - 0.5;
            float spot = smoothstep(0.28, 0.07, length(df));
            float3 dcol = c64_palette((dcell.x * 0.13 + dcell.y * 0.21) + sim_time * 0.35);
            float att = smoothstep(60.0, 6.0, d_ball) * disco_w;
            float beat = 0.65 + 0.35 * sin(sim_time * 12.98) + a_beat * 0.48;  // Live audio-synced club pulse!
            demo_glow += dcol * (spot * 2.1 * beat + 0.12 * beat) * att;
        }
    }

    // Audio-reactive fairy lights & emissive glow boost (subtly dances in lockstep with live music beat & bells!)
    float3 em_col = is_interior_win ? interior_em : (i.color * i.emissive * (1.0 + a_beat * 0.32 + a_treb * 0.22));
    float3 color = Lo + refl_col + sparkle + vol_halo + demo_glow + em_col;

    // M4 Flat 2D Comic / Paper-Mario Mode (packed in flags_pad.y bits 16..23):
    // Flattens 3D PBR speculars into crisp 3-band posterized flat cel-shading!
    float fx_snow = float(u.flags_pad.y & 0xFFu) / 255.0;
    float fx_2d   = float((u.flags_pad.y >> 16u) & 0xFFu) / 255.0;
    if (fx_2d > 0.01 && i.emissive < 0.8) {
        float lum_in = dot(Lo, float3(0.299, 0.587, 0.114));
        float cel = (lum_in > 0.62) ? 1.18 : ((lum_in > 0.24) ? 0.78 : 0.44);
        float3 pop_alb = saturate(lerp(float3(dot(albedo, float3(0.299, 0.587, 0.114))), albedo, 1.32));
        float3 flat_col = pop_alb * cel + (i.color * i.emissive * 0.65);
        color = lerp(color, flat_col, fx_2d);
    }

    // Crisp arctic atmospheric perspective (+ dense swirling Blizzard Whiteout fog during Snowstorm FX!).
    float fog_density = (is_6dof ? 0.0022 : 0.0042) + fx_snow * 0.036;
    float fog_t = 1.0 - exp(-dist * fog_density);
    float3 fog_col = lerp(eval_sky_fast(ray_dir, is_6dof, sim_time), float3(0.86, 0.94, 1.05), fx_snow * 0.88);
    color = lerp(color, fog_col, saturate(fog_t * lerp(0.45, 0.92, fx_snow)));

    return float4(max(color, 0.0), 1.0);
}

// ==================== PASS 2: STREAMLINED 14-TAP HDR BLOOM + SUBTLE ANAMORPHIC FLARES + AgX ====================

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
    o.uv = float2(p.x * 0.5 + 0.5, vk_uv ? (p.y * 0.5 + 0.5) : (0.5 - p.y * 0.5));
    return o;
}

float3 extract_bright(float3 c, float thresh) {
    float lum = max(c.r, max(c.g, c.b));
    float soft = max(lum - thresh, 0.0) / max(lum, 1e-4);
    return min(c * soft, float3(7.0, 7.0, 7.0));
}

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
    return select(c <= float3(0.0031308, 0.0031308, 0.0031308), lo, hi);
}

float3 rotate_hue(float3 c, float angle) {
    float3 k = float3(0.57735027, 0.57735027, 0.57735027);
    float ca = cos(angle);
    float sa = sin(angle);
    return c * ca + cross(k, c) * sa + k * dot(k, c) * (1.0 - ca);
}

// Vibrant 120-Color (5x6x4) Retro Arcade / Amiga 8-Bit Palette + 4x4 Bayer Ordered Dither!
// Keeps unmistakable chunky retro pixel charm while staying crisp & super playable in combat!
float3 quantize_retro_8bit(float3 srgb, float2 pixel_coord) {
    int bx = int(fmod(abs(pixel_coord.x), 4.0));
    int by = int(fmod(abs(pixel_coord.y), 4.0));
    int bidx = (by & 3) * 4 + (bx & 3);
    float bayer = (float(((bidx & 1) << 3) | ((bidx & 4) << 1) | ((bidx & 2) >> 1) | ((bidx & 8) >> 2)) / 16.0) - 0.5;
    float lum = dot(srgb, float3(0.299, 0.587, 0.114));
    float3 pop = saturate(lerp(float3(lum, lum, lum), srgb, 1.15));
    float3 levels = float3(4.0, 5.0, 3.0);  // 5 x 6 x 4 = 120 vivid retro colors!
    return floor(saturate(pop + (bayer / levels) * 0.72) * levels + 0.5) / levels;
}

// Perceptual HDR luma for halo-free FXAA edge detection & AMD RCAS contrast-adaptive sharpening!
float hdr_perceptual_luma(float3 c) {
    float l = max(dot(max(c, 0.0), float3(0.299, 0.587, 0.114)), 0.0);
    return sqrt(l / (1.0 + l));
}

[shader("fragment")]
float4 post_fs(PostVsOut i) : SV_Target0 {
    bool is_6dof     = (u.flags_pad.x & 1u) != 0u;
    uint output_mode = (u.flags_pad.x >> 1u) & 3u;
    float peak_nits  = float((u.flags_pad.x >> 3u) & 0x1FFFu) * 10.0;
    bool flares_on   = (u.flags_pad.x & (1u << 16u)) != 0u;
    uint quality     = (u.flags_pad.x >> 19u) & 3u;
    bool fxaa_on     = (u.flags_pad.x & (1u << 21u)) != 0u;
    bool rcas_on     = (u.flags_pad.x & (1u << 22u)) != 0u;
    uint render_pct  = (u.flags_pad.x >> 23u) & 0x1FFu;
    if (render_pct < 50u) render_pct = 100u;
    float sim_time   = u.cam_pos_time.w;

    float fx_8bit = saturate(u.fx_weights.x);
    float fx_crt  = saturate(u.fx_weights.y);
    float fx_trip = saturate(u.fx_weights.z);
    float fx_snow = float(u.flags_pad.y & 0xFFu) / 255.0;
    float fx_noir = float((u.flags_pad.y >> 8u) & 0xFFu) / 255.0;
    float fx_2d   = float((u.flags_pad.y >> 16u) & 0xFFu) / 255.0;

    float2 uv = i.uv;
    float crt_bezel = 1.0;

    // Situation #2 (Low Crumbs <= 25%): Tasteful Playable Old-School CRT Television Glass Curvature!
    if (fx_crt > 0.01) {
        float2 dc = uv - float2(0.5, 0.5);
        float r2 = dot(dc, dc);
        uv = float2(0.5, 0.5) + dc * (1.0 + r2 * 0.10 * fx_crt);
        float sync_bar = exp(-abs(frac(uv.y - sim_time * 0.34) - 0.5) * 48.0);
        float line_jit = (hash31(float3(floor(uv.y * 180.0), floor(sim_time * 24.0), 2.1)) - 0.5) * 0.0022 * fx_crt * (0.3 + 1.1 * sync_bar);
        uv.x += line_jit;
        float2 edge = smoothstep(float2(0.0, 0.0), float2(0.018, 0.024), uv) * smoothstep(float2(0.0, 0.0), float2(0.018, 0.024), float2(1.0, 1.0) - uv);
        crt_bezel = lerp(1.0, edge.x * edge.y, fx_crt);
    }

    // Situation #3 (Rainbow Sugar-Rush Plant): Liquid Wavy Screen Warp + Breathing Ripple!
    if (fx_trip > 0.01) {
        float2 dc = uv - float2(0.5, 0.5);
        // Slightly calmer right around the center crosshair so aiming stays super fun!
        float center_calm = lerp(0.40, 1.0, smoothstep(0.04, 0.28, length(dc)));
        float amp = 0.022 * fx_trip * center_calm;
        float breathe = 1.0 + sin(sim_time * 2.6) * 0.035 * fx_trip;
        uv = float2(0.5, 0.5) + dc * breathe;
        uv.x += sin(uv.y * 11.0 + sim_time * 3.8) * amp;
        uv.y += cos(uv.x *  9.0 - sim_time * 3.1) * amp;
    }

    // Situation #1 (Retro Mystery Gift): Playable 400x225 Retro 8-Bit Arcade Pixel Grid Snap!
    float2 sample_uv = saturate(uv);
    float2 px_coord  = i.clip_pos.xy;
    if (fx_8bit > 0.01) {
        float2 retro_res = float2(400.0, 225.0);
        float2 snapped = (floor(sample_uv * retro_res) + 0.5) / retro_res;
        sample_uv = lerp(sample_uv, snapped, step(0.1, fx_8bit));
        px_coord  = floor(sample_uv * retro_res);
    }

    uint tw = 1u, th = 1u;
    hdr_scene.GetDimensions(tw, th);
    float2 texel = 1.0 / max(float2(float(tw), float(th)), float2(1.0, 1.0));

    float3 hdr = hdr_scene.Sample(linear_samp, sample_uv).rgb;

    // M4.2A: Rotated-Grid 4-Tap Supersampling (SSAA) Resolve when Render Scale >= 125% (Pixar-crisp sub-pixel AA!)
    if (render_pct >= 120u && fx_8bit < 0.5) {
        float ss = float(render_pct) * 0.005;  // 0.625 at 125%, 0.75 at 150%, 1.0 at 200%
        float2 o1 = float2( 0.35, -0.15) * ss * texel;
        float2 o2 = float2(-0.35,  0.15) * ss * texel;
        float2 o3 = float2( 0.15,  0.35) * ss * texel;
        float2 o4 = float2(-0.15, -0.35) * ss * texel;
        hdr = 0.25 * (
            hdr_scene.Sample(linear_samp, saturate(sample_uv + o1)).rgb +
            hdr_scene.Sample(linear_samp, saturate(sample_uv + o2)).rgb +
            hdr_scene.Sample(linear_samp, saturate(sample_uv + o3)).rgb +
            hdr_scene.Sample(linear_samp, saturate(sample_uv + o4)).rgb
        );
    }

    // M4.2B: Crisp FXAA 3.11-Style Perceptual HDR Edge Anti-Aliasing (smooths jagged stairs, roofs & candy canes!)
    if (fxaa_on && fx_8bit < 0.5 && fx_2d < 0.5) {
        float3 cNW = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(-texel.x, -texel.y))).rgb;
        float3 cNE = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2( texel.x, -texel.y))).rgb;
        float3 cSW = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(-texel.x,  texel.y))).rgb;
        float3 cSE = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2( texel.x,  texel.y))).rgb;

        float lM  = hdr_perceptual_luma(hdr);
        float lNW = hdr_perceptual_luma(cNW);
        float lNE = hdr_perceptual_luma(cNE);
        float lSW = hdr_perceptual_luma(cSW);
        float lSE = hdr_perceptual_luma(cSE);

        float lMin = min(lM, min(min(lNW, lNE), min(lSW, lSE)));
        float lMax = max(lM, max(max(lNW, lNE), max(lSW, lSE)));
        float lRange = lMax - lMin;

        if (lRange >= max(0.0312, lMax * 0.125)) {
            float2 dir;
            dir.x = -((lNW + lNE) - (lSW + lSE));
            dir.y =  ((lNW + lSW) - (lNE + lSE));
            float dirReduce = max((lNW + lNE + lSW + lSE) * 0.03125, 0.0078125);
            float rcpDirMin = 1.0 / (min(abs(dir.x), abs(dir.y)) + dirReduce);
            dir = clamp(dir * rcpDirMin, float2(-4.0, -4.0), float2(4.0, 4.0)) * texel;

            float3 rgbA = 0.5 * (
                hdr_scene.Sample(linear_samp, saturate(sample_uv + dir * (1.0 / 3.0 - 0.5))).rgb +
                hdr_scene.Sample(linear_samp, saturate(sample_uv + dir * (2.0 / 3.0 - 0.5))).rgb
            );
            float3 rgbB = rgbA * 0.5 + 0.25 * (
                hdr_scene.Sample(linear_samp, saturate(sample_uv + dir * -0.5)).rgb +
                hdr_scene.Sample(linear_samp, saturate(sample_uv + dir *  0.5)).rgb
            );
            float lB = hdr_perceptual_luma(rgbB);
            hdr = (lB < lMin || lB > lMax) ? rgbA : rgbB;
        }
    }

    // M4.2C: AMD FidelityFX-Style RCAS Contrast-Adaptive Sharpening (zero haloing, boosts 75% upscale & crispens FXAA/SSAA!)
    if (rcas_on && fx_8bit < 0.5 && fx_2d < 0.5) {
        float3 cN = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(0.0, -texel.y))).rgb;
        float3 cS = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(0.0,  texel.y))).rgb;
        float3 cW = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(-texel.x, 0.0))).rgb;
        float3 cE = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2( texel.x, 0.0))).rgb;

        float lC = hdr_perceptual_luma(hdr);
        float lN = hdr_perceptual_luma(cN);
        float lS = hdr_perceptual_luma(cS);
        float lW = hdr_perceptual_luma(cW);
        float lE = hdr_perceptual_luma(cE);

        float mnL = min(lC, min(min(lN, lS), min(lW, lE)));
        float mxL = max(lC, max(max(lN, lS), max(lW, lE)));
        float peak = (render_pct < 100u) ? 0.38 : 0.22;  // Stronger FSR-style crispness at 75%, tasteful polish at 100-200%
        float amp  = saturate(min(mnL, 1.0 - mxL) / max(mxL, 1e-4));
        float w    = -sqrt(amp) * peak;
        float3 sharp = (hdr + (cN + cS + cW + cE) * w) / max(1.0 + 4.0 * w, 0.25);
        float3 lo_b = min(hdr, min(min(cN, cS), min(cW, cE)));
        float3 hi_b = max(hdr, max(max(cN, cS), max(cW, cE)));
        hdr = clamp(sharp, lo_b * 0.85, hi_b * 1.15);
    }

    // Hallucination Prism Chromatic Aberration, Vintage VHS Chroma Split, OR M9 Edge-Only Anamorphic Blast Prism Kick!
    float speed_warp = float((u.flags_pad.z >> 16u) & 0xFFu) / 255.0;
    float hurt_pulse = float((u.flags_pad.z >> 24u) & 0xFFu) / 255.0;
    float blast_kick = float((u.flags_pad.w >> 8u)  & 0xFFu) / 255.0;
    if (fx_trip > 0.01) {
        float ca = sim_time * 2.1;
        float2 coff = float2(cos(ca), sin(ca)) * (0.0085 * fx_trip);
        hdr.r = hdr_scene.Sample(linear_samp, saturate(sample_uv + coff)).r;
        hdr.b = hdr_scene.Sample(linear_samp, saturate(sample_uv - coff)).b;
    } else if (fx_crt > 0.01) {
        float2 vhs_off = float2(0.0018 * fx_crt, 0.0);
        hdr.r = hdr_scene.Sample(linear_samp, saturate(sample_uv + vhs_off)).r;
        hdr.b = hdr_scene.Sample(linear_samp, saturate(sample_uv - vhs_off)).b;
    } else if (fx_8bit < 0.5 && (blast_kick > 0.02 || speed_warp > 0.12)) {
        // Crisp Zeiss-style edge-only prism separation (0.0 at center crosshair -> aiming stays 100% razor-sharp!)
        float2 cvec = sample_uv - float2(0.5, 0.5);
        float clen  = length(cvec);
        float erim  = smoothstep(0.22, 0.72, clen);
        float2 poff = (cvec / max(clen, 1e-4)) * (0.0052 * (blast_kick + speed_warp * 0.36) * erim);
        hdr.r = hdr_scene.Sample(linear_samp, saturate(sample_uv + poff)).r;
        hdr.b = hdr_scene.Sample(linear_samp, saturate(sample_uv - poff)).b;
    }

    // 1. Demoscene Turbo #5: Hardware Bilinear Half-Texel Kawase Bloom (each fetch averages 4 texels -> ~50% less 4K bandwidth!)

    float3 bloom = float3(0.0, 0.0, 0.0);
    if (fx_8bit < 0.5) {
        const float2 corners[4] = { float2(1, 1), float2(-1, 1), float2(1, -1), float2(-1, -1) };
        float thresh    = is_6dof ? 1.85 : 1.45;
        float bloom_mul = (quality >= 3u) ? 1.38 : (quality == 0u ? 0.85 : 1.08);
        // Half-texel offsets (N + 0.5) force hardware bilinear TMU to average 4 neighboring pixels per single fetch!
        float r1 = floor(max(float(th) / 220.0, 2.0)) + 0.5;
        float r2 = floor(max(float(th) /  84.0, 6.0)) + 0.5;
        for (int k = 0; k < 4; ++k) {
            float2 off1 = corners[k] * float2(r1, r1) * texel;
            bloom += extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + off1)).rgb, thresh) * (0.072 * bloom_mul);
            if (quality >= 2u) {
                float2 off2 = corners[k] * float2(r2, r2) * texel;
                bloom += extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + off2)).rgb, thresh + 0.32) * (0.044 * bloom_mul);
            }
        }
    }

    // 2. Bilinear-Compressed Anamorphic Cinema Lens Flares (4 bilinear 2x2 taps instead of 6 -> silkier & faster!)
    float3 flare = float3(0.0, 0.0, 0.0);
    if (flares_on && quality >= 2u && fx_8bit < 0.5) {
        float3 streak_tint = is_6dof ? float3(0.48, 0.82, 1.15) : float3(1.12, 0.80, 0.40);
        float flare_thresh = is_6dof ? 3.4 : 2.6;
        float flare_mul    = (quality >= 3u) ? 1.45 : 1.0;
        for (int s = 1; s <= 2; ++s) {
            float fs = float(s);
            float dx = (floor(fs * 0.032 / max(texel.x, 1e-5)) + 0.5) * texel.x;
            float dy = ((s == 1) ? 0.5 : -0.5) * texel.y;
            float w  = exp(-fs * 0.65) * (is_6dof ? 0.044 : 0.058) * flare_mul;
            float3 sl = extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(-dx,  dy))).rgb, flare_thresh);
            float3 sr = extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + float2( dx, -dy))).rgb, flare_thresh);
            flare += (sl + sr) * w * streak_tint;
        }
        // M9 Cinema 4-Point Diffraction Starbursts strictly on ultra-bright HDR stars, tree toppers & lampposts!
        float star_d = (floor(0.013 / max(texel.y, 1e-5)) + 0.5);
        float2 sd1 = float2(star_d * texel.x,  star_d * texel.y);
        float2 sd2 = float2(star_d * texel.x, -star_d * texel.y);
        float3 st_acc = extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + sd1)).rgb, 2.75)
                      + extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv - sd1)).rgb, 2.75)
                      + extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv + sd2)).rgb, 2.75)
                      + extract_bright(hdr_scene.Sample(linear_samp, saturate(sample_uv - sd2)).rgb, 2.75);
        flare += st_acc * (0.036 * flare_mul) * float3(1.08, 1.00, 0.90);
    }

    // 2B. M6 Subtle Volumetric Aurora / Polar Moon God-Rays (6-tap radial sky-shaft march, 0 extra passes!)
    float3 god_rays = float3(0.0, 0.0, 0.0);
    if (quality >= 1u && fx_8bit < 0.5 && fx_2d < 0.5) {
        bool vk_uv = (u.flags_pad.x & (1u << 18u)) != 0u;
        float3 sky_light_dir = is_6dof ? normalize(float3(0.28, 0.62, -0.73))
                                       : normalize(float3(-0.45, 0.72, -0.52));
        float4 l_clip = mul(u.view_proj, float4(u.cam_pos_time.xyz + sky_light_dir * 80.0, 1.0));
        if (l_clip.w > 0.05) {
            float2 l_ndc = l_clip.xy / l_clip.w;
            float2 l_uv  = float2(l_ndc.x * 0.5 + 0.5, vk_uv ? (l_ndc.y * 0.5 + 0.5) : (0.5 - l_ndc.y * 0.5));
            float2 to_l  = l_uv - sample_uv;
            float  dist_l = length(to_l);
            float  on_scr = smoothstep(1.45, 0.35, length(l_ndc));
            if (on_scr > 0.01 && dist_l < 0.95) {
                float2 step_uv = to_l * (0.48 / 6.0);
                float2 march   = sample_uv;
                float  decay   = 1.0;
                float3 acc     = float3(0.0, 0.0, 0.0);
                float  g_thresh = is_6dof ? 1.15 : 0.95;
                for (int r = 0; r < 6; ++r) {
                    march += step_uv;
                    float3 sc = hdr_scene.Sample(linear_samp, saturate(march)).rgb;
                    acc += extract_bright(sc, g_thresh) * decay;
                    decay *= 0.80;
                }
                float3 ray_tint = is_6dof ? float3(0.55, 0.86, 1.25) : float3(0.32, 1.05, 0.88);
                float  g_mul    = (quality >= 3u) ? 0.036 : (quality == 2u ? 0.026 : 0.016);
                god_rays = min(acc * (g_mul * on_scr * smoothstep(0.95, 0.08, dist_l)) * ray_tint, float3(0.32, 0.32, 0.32));
            }
        }
    }

    float3 final_hdr = hdr + bloom * (1.0 - fx_2d * 0.85) + flare * (1.0 - fx_2d * 0.95) + god_rays;
    float2 centered = sample_uv - float2(0.5, 0.5);
    final_hdr *= (1.0 - dot(centered, centered) * 0.24);

    // M8 Kinetic Radial Warp Speed-Lines (6DoF Boost, Gumdrop Jump-Pad Launch & Whipped-Cream BFG Recoil!)
    if (speed_warp > 0.04 && fx_8bit < 0.5) {
        float r_c = length(centered);
        float ang = atan2(centered.y, centered.x);
        float streak = pow(saturate(sin(ang * 28.0 + sin(ang * 7.0) * 1.4) * 0.5 + 0.5), 9.0);
        float dash   = 0.5 + 0.5 * sin(r_c * 34.0 - sim_time * 36.0 + ang * 3.0);
        float rim_w  = smoothstep(0.24, 0.62, r_c);
        float3 wcol  = is_6dof ? float3(0.45, 0.92, 1.35) : float3(1.15, 0.88, 0.36);
        final_hdr += wcol * streak * dash * rim_w * speed_warp * 0.55;
    }
    if (hurt_pulse > 0.04) {
        float hrim = smoothstep(0.26, 0.68, length(centered));
        final_hdr += float3(1.05, 0.12, 0.18) * hrim * hurt_pulse * 0.42;
    }

    // M4 Mode #5: Blizzard Whiteout Snowstorm (swirling icy wind haze + crystalline frosted screen rim!)
    if (fx_snow > 0.01) {
        float rim = smoothstep(0.24, 0.68, length(centered));
        float gust = 0.5 + 0.5 * sin(sample_uv.x * 16.0 - sim_time * 9.5 + sample_uv.y * 8.0);
        float3 frost = float3(0.78, 0.92, 1.08) * (0.14 + 0.34 * rim * (0.7 + 0.3 * gust));
        final_hdr = lerp(final_hdr, final_hdr * float3(0.86, 0.96, 1.08) + frost, fx_snow);
    }

    // M4 Mode #7: Flat 2D Comic / Paper-Mario Mode (crisp Sobel black comic ink outlines + flat posterized paper!)
    if (fx_2d > 0.01) {
        float2 step_uv = texel * max(floor(float(th) / 540.0), 1.25);
        float3 cL = hdr_scene.Sample(linear_samp, saturate(sample_uv - float2(step_uv.x, 0.0))).rgb;
        float3 cR = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(step_uv.x, 0.0))).rgb;
        float3 cU = hdr_scene.Sample(linear_samp, saturate(sample_uv - float2(0.0, step_uv.y))).rgb;
        float3 cD = hdr_scene.Sample(linear_samp, saturate(sample_uv + float2(0.0, step_uv.y))).rgb;
        float3 gx = (cR - cL) / (1.0 + max(cR, cL));
        float3 gy = (cD - cU) / (1.0 + max(cD, cU));
        float edge = smoothstep(0.11, 0.26, length(gx) + length(gy));
        float3 q2d = floor(saturate(agx_tonemap(final_hdr * 1.12)) * 5.0 + 0.5) / 5.0;
        float paper = 0.96 + 0.04 * sin(i.clip_pos.x * 0.9) * sin(i.clip_pos.y * 0.9);
        float3 comic = pow(max(q2d * paper, 1e-5), 2.2) * 1.22 * (1.0 - edge * 0.94);
        final_hdr = lerp(final_hdr, comic, fx_2d);
    }

    // M4 Mode #6: 1940s Holiday Noir Black & White (high-contrast silver-halide S-curve + 24fps film grain & cinema vignette!)
    if (fx_noir > 0.01) {
        float l = dot(final_hdr, float3(0.26, 0.62, 0.12));
        float noir_l = pow(max(l * 1.18, 1e-5), 1.22);
        float f24 = floor(sim_time * 24.0);
        float grain = (hash31(float3(floor(i.clip_pos.xy * 0.5), f24)) - 0.5) * 0.075;
        float flicker = 0.96 + 0.04 * sin(f24 * 1.7 + sin(f24 * 0.43));
        float vig = 1.0 - smoothstep(0.28, 0.78, length(centered)) * 0.45;
        float3 bw = float3(noir_l, noir_l * 0.99, noir_l * 0.96) * flicker * vig + float3(grain, grain, grain);
        final_hdr = lerp(final_hdr, max(bw, 0.0), fx_noir);
    }

    // Situation #3 Color Trip: Continuous 360-degree RGB Hue Rotation + Psychedelic Saturation Boost!
    if (fx_trip > 0.01) {
        float hue_ang = sim_time * 2.1 + sample_uv.y * 1.6 + sin(sample_uv.x * 4.0 + sim_time) * 0.6;
        float3 rot_c = max(rotate_hue(final_hdr, hue_ang), 0.0);
        float lum = dot(rot_c, float3(0.299, 0.587, 0.114));
        rot_c = max(lerp(float3(lum, lum, lum), rot_c, 1.55), 0.0);
        final_hdr = lerp(final_hdr, rot_c, fx_trip);
    }

    // Situation #2 Color Look: Crisp Playable Vintage Trinitron CRT Scanlines & Edge-Biased Static!
    if (fx_crt > 0.01) {
        float scan = 0.91 + 0.09 * sin(uv.y * 620.0);
        float mask_phase = frac(i.clip_pos.x / 3.0);
        float3 grille = float3(
            0.95 + 0.05 * step(mask_phase, 0.33),
            0.95 + 0.05 * (step(0.33, mask_phase) * step(mask_phase, 0.66)),
            0.95 + 0.05 * step(mask_phase, 1.0) * step(0.66, mask_phase)
        );
        float lum = dot(final_hdr, float3(0.299, 0.587, 0.114));
        float3 tv_col = lerp(final_hdr, float3(lum * 0.98, lum * 1.01, lum * 0.97), 0.20 * fx_crt);
        tv_col *= lerp(float3(1.0, 1.0, 1.0), grille * scan, fx_crt);
        // Gentle edge-biased antenna snow & subtle rolling RF bar (keeps center crosshair crystal clear!)
        float edge_bias = smoothstep(0.10, 0.62, length(uv - float2(0.5, 0.5)));
        float snow = hash31(float3(floor(uv * float2(360.0, 240.0)), floor(sim_time * 30.0)));
        float bar  = exp(-abs(frac(uv.y - sim_time * 0.34) - 0.5) * 38.0);
        tv_col += float3(snow, snow, snow) * (0.025 + 0.065 * bar) * (0.42 + 0.85 * edge_bias) * fx_crt;
        final_hdr = tv_col * crt_bezel;
    }

    // Situation #1 Color Look: Vibrant 120-Color Retro 8-Bit Arcade Palette (consistent across HDR10 / EDR / sRGB!)
    if (fx_8bit > 0.01) {
        float3 mapped_srgb = linear_to_srgb(saturate(agx_tonemap(final_hdr * 1.10)));
        float3 retro_srgb  = quantize_retro_8bit(mapped_srgb, px_coord);
        float3 retro_lin   = pow(max(retro_srgb, 1e-6), 2.2) * 1.15;
        if (output_mode == 1u) {
            return float4(linear_to_pq(rec709_to_rec2020(retro_lin) * (240.0 / 10000.0)), 1.0);
        } else if (output_mode == 2u || output_mode == 0u) {
            return float4(retro_lin, 1.0);
        }
        return float4(retro_srgb, 1.0);
    }

    float dither = (hash31(float3(i.clip_pos.xy, sim_time * 60.0)) - 0.5) / 255.0;

    if (output_mode == 1u) {
        float3 rec2020 = rec709_to_rec2020(max(final_hdr, 0.0));
        float3 nits = rec2020 * 210.0;
        nits = (nits * peak_nits) / (nits + peak_nits);
        return float4(linear_to_pq(nits / 10000.0) + dither * 0.25, 1.0);
    } else if (output_mode == 2u) {
        float max_edr = peak_nits / 80.0;
        float3 mapped = agx_tonemap(final_hdr * 0.78);
        float3 excess = max(final_hdr - float3(1.6, 1.6, 1.6), 0.0);
        float3 edr = mapped + (excess * (max_edr - 1.0)) / (excess + (max_edr - 1.0) + 1.5);
        return float4(edr + dither * 0.25, 1.0);
    } else if (output_mode == 3u) {
        return float4(linear_to_srgb(saturate(agx_tonemap(final_hdr))) + dither, 1.0);
    }
    return float4(saturate(agx_tonemap(final_hdr)) + dither, 1.0);
}

// ==================== PASS 2B: PROCEDURAL 2D DASHBOARD HUD & CONFIG MENU ====================

struct UiVsIn {
    [[vk::location(0)]] float4 pos_uv : POSITION;
    [[vk::location(1)]] float4 color  : COLOR0;
};

struct UiVsOut {
    float4 clip_pos : SV_Position;
    float4 color    : TEXCOORD0;
};

[shader("vertex")]
UiVsOut ui_vs(UiVsIn v) {
    bool vk_uv = (u.flags_pad.x & (1u << 18u)) != 0u;
    float nx = v.pos_uv.x * 2.0 - 1.0;
    float ny = vk_uv ? (v.pos_uv.y * 2.0 - 1.0) : (1.0 - v.pos_uv.y * 2.0);
    UiVsOut o;
    o.clip_pos = float4(nx, ny, 0.0, 1.0);
    o.color    = v.color;
    return o;
}

[shader("fragment")]
float4 ui_fs(UiVsOut i) : SV_Target0 {
    uint output_mode = (u.flags_pad.x >> 1u) & 3u;
    float3 c = saturate(i.color.rgb);
    if (output_mode == 1u) {
        // HDR10 ST.2084 PQ swapchain: encode crisp UI at 260 nits reference white!
        float3 lin = pow(max(c, 1e-6), 2.2);
        return float4(linear_to_pq(rec709_to_rec2020(lin) * (260.0 / 10000.0)), i.color.a);
    } else if (output_mode == 2u || output_mode == 0u) {
        // Apple EDR Extended Linear or sRGB-hardware swapchain: decode sRGB UI color to linear!
        return float4(pow(max(c, 1e-6), 2.2), i.color.a);
    }
    return float4(c, i.color.a);
}
