import re
from pathlib import Path

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def edit(path, fn):
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    txt = raw.replace("\r\n", "\n")
    new_txt = fn(txt)
    if new_txt != txt:
        if crlf:
            new_txt = new_txt.replace("\n", "\r\n")
        path.write_bytes(new_txt.encode("utf-8"))
        print(f"OK UPDATED: {path}")
    else:
        print(f"OK (no change): {path}")

# 1. iop_voice.cpp: Double Android audio queue (~85ms) + prevent IRQ underrun
def patch_voice(t):
    t = t.replace(
        "#define MIX_TARGET_BLOCKS       8\n",
        "#ifdef __ANDROID__\n#define MIX_TARGET_BLOCKS       16\n#else\n#define MIX_TARGET_BLOCKS       8\n#endif\n",
        1,
    )
    t = t.replace(
        "#define MIX_MAX_BLOCKS_PER_PASS 8\n",
        "#ifdef __ANDROID__\n#define MIX_MAX_BLOCKS_PER_PASS 12\n#else\n#define MIX_MAX_BLOCKS_PER_PASS 8\n#endif\n",
        1,
    )
    t = t.replace(
        "                if (MioPan_SdIrqSerial() != irq_at_entry)\n                    break;",
        "                if (MioPan_SdIrqSerial() != irq_at_entry && queued >= 1536)\n                    break;",
        1,
    )
    t = t.replace(
        "        SDL_Delay(2);\n",
        "#ifdef __ANDROID__\n        SDL_DelayNS(1000000);\n#else\n        SDL_Delay(2);\n#endif\n",
        1,
    )
    return t
edit(pick("iop_voice.cpp"), patch_voice)

# 2. libgraph.cpp: Larger spin margin on Android so scheduler slack never misses V-blank
def patch_libgraph(t):
    return t.replace(
        "    spin_ticks = SecondsToCounterTicks(limiter, 0.0005);\n",
        "#ifdef __ANDROID__\n"
        "    spin_ticks = SecondsToCounterTicks(limiter, 0.0018);\n"
        "#else\n"
        "    spin_ticks = SecondsToCounterTicks(limiter, 0.0005);\n"
        "#endif\n",
        1,
    )
edit(pick("libgraph.cpp"), patch_libgraph)

# 3. miopan_pacing.cpp: Tolerate slight Android LTPS/120Hz refresh drift (1.5% instead of 0.2%)
def patch_pacing(t):
    return t.replace(
        "std::fabs(field - (double)nominal) > 0.002 * (double)nominal",
        "std::fabs(field - (double)nominal) > 0.015 * (double)nominal",
        1,
    )
edit(pick("miopan_pacing.cpp"), patch_pacing)

# 4. finder_camera.c: Fix Auto-Aim blocked by hanging curtain / doorframe + manual touch pause
def patch_finder(t):
    t = t.replace("if (fwd_dot < 0.35f) continue;", "if (fwd_dot < 0.18f) continue;", 1)
    t = t.replace(
        "s_lock_los = (hit >= best_d - 160.0f) ? 1 : 0;",
        "s_lock_los = (ene_wrk[best_i].ppj.result[0] != 0 || "
        "(ene_wrk[best_i].st.sta & 0x200L) != 0 || hit >= best_d - 320.0f) ? 1 : 0;",
        1,
    )
    t = t.replace(
        "const float lock_k = 1.0f - expf(-5.5f * MioPan_RemakeCamAutoLockStrength() * ldt);",
        "const float lock_k = 1.0f - expf(-7.5f * MioPan_RemakeCamAutoLockStrength() * ldt);",
        1,
    )
    if "s_prev_ly" not in t and "if (fabsf(dy_t) > 0.002f || fabsf(dp_t) > 0.002f || pad_x != 0 || pad_y != 0) s_lock_pause_t = 0.25f;" in t:
        t = t.replace(
            "            if (fabsf(dy_t) > 0.002f || fabsf(dp_t) > 0.002f || pad_x != 0 || pad_y != 0) s_lock_pause_t = 0.25f;",
            "            static float s_prev_ly;\n"
            "            static float s_prev_lp;\n"
            "            static int s_prev_l_ok;\n"
            "            MIOPAN_POSED(s_prev_ly);\n"
            "            MIOPAN_POSED(s_prev_lp);\n"
            "            MIOPAN_POSED(s_prev_l_ok);\n"
            "            const int ext_moved = (s_prev_l_ok != 0 && (fabsf(pMoveBox->rot[1] - s_prev_ly) > 0.003f || fabsf(pPlyrWrk->frot_x - s_prev_lp) > 0.003f));\n"
            "            if (ext_moved || fabsf(dy_t) > 0.002f || fabsf(dp_t) > 0.002f || pad_x != 0 || pad_y != 0) s_lock_pause_t = 0.25f;",
            1,
        )
        t = t.replace(
            "                (void)best_rel;\n            }",
            "                (void)best_rel;\n            }\n"
            "            s_prev_ly = pMoveBox->rot[1];\n"
            "            s_prev_lp = pPlyrWrk->frot_x;\n"
            "            s_prev_l_ok = 1;",
            1,
        )
    return t
edit(pick("finder_camera.c"), patch_finder)

# 5. player.c: Strong Remake flashlight beam & bounce range
def patch_player_flash(t):
    t = re.sub(r"debug_var\.fl_range\s*=\s*1440\.0f;", "debug_var.fl_range = 4200.0f;", t)
    t = re.sub(r"debug_var\.fl_intens\s*=\s*0\.53f;", "debug_var.fl_intens = 1.85f;", t)
    t = re.sub(r"debug_var\.fl2_range\s*=\s*1520\.0f;", "debug_var.fl2_range = 3600.0f;", t)
    t = re.sub(r"debug_var\.fl_range\s*=\s*3420\.0f;", "debug_var.fl_range = 7200.0f;", t)
    t = re.sub(r"debug_var\.fl_intens\s*=\s*0\.73f;", "debug_var.fl_intens = 2.20f;", t)
    t = re.sub(r"debug_var\.fl2_range\s*=\s*1000\.0f;", "debug_var.fl2_range = 2800.0f;", t)
    t = re.sub(r"debug_var\.flrf_range\s*=\s*240\.0f;", "debug_var.flrf_range = 640.0f;", t)
    return t
edit(pick("player.c"), patch_player_flash)

# 6. miopan_ue5_pipeline.cpp: Vivid Remake defaults + keep Bloom & AO ON even in Performa 0.5x
def patch_ue5_max(t):
    i0 = t.find("void LoadDefaultSettings()")
    i1 = t.find("\n}\n", i0)
    if i0 >= 0 and i1 > i0:
        head, body, tail = t[:i0], t[i0:i1], t[i1:]
        for pat, rep in [
            (r"s\.enable_puddle_ssr\s*=\s*\d+;",       "s.enable_puddle_ssr = 0;"),
            (r"s\.enable_gtao_lite\s*=\s*\d+;",        "s.enable_gtao_lite = 1;"),
            (r"s\.enable_bloom\s*=\s*\d+;",            "s.enable_bloom = 1;"),
            (r"s\.ao_intensity\s*=\s*[0-9.]+f;",       "s.ao_intensity = 0.72f;"),
            (r"s\.bloom_intensity\s*=\s*[0-9.]+f;",    "s.bloom_intensity = 1.05f;"),
            (r"s\.bloom_threshold\s*=\s*[0-9.]+f;",    "s.bloom_threshold = 0.36f;"),
            (r"s\.exposure\s*=\s*[0-9.]+f;",           "s.exposure = 1.42f;"),
            (r"s\.bleach_bypass\s*=\s*[0-9.]+f;",      "s.bleach_bypass = 0.08f;"),
            (r"s\.saturation\s*=\s*[0-9.]+f;",         "s.saturation = 1.18f;"),
            (r"s\.contrast\s*=\s*[0-9.]+f;",           "s.contrast = 1.18f;"),
            (r"s\.selective_crimson\s*=\s*[0-9.]+f;",  "s.selective_crimson = 1.00f;"),
            (r"s\.shadow_cool_tint\s*=\s*[0-9.]+f;",   "s.shadow_cool_tint = 0.78f;"),
            (r"s\.rcas_sharpen\s*=\s*[0-9.]+f;",       "s.rcas_sharpen = 0.75f;"),
            (r"s\.depth_clarity\s*=\s*[0-9.]+f;",      "s.depth_clarity = 0.42f;"),
        ]:
            body = re.sub(pat, rep, body)
        t = head + body + tail

    # Also keep Bloom & AO ON when tapping Performa 0.5x so lighting/curves never turn flat
    t = t.replace(
        "        s.enable_sky_dome = 0; s.enable_puddle_ssr = 0; s.enable_gtao_lite = 0;\n"
        "        s.enable_god_rays = 0; s.enable_bloom = 0; s.enable_katana_grade = 1;",
        "        s.enable_sky_dome = 0; s.enable_puddle_ssr = 0; s.enable_gtao_lite = 1;\n"
        "        s.enable_god_rays = 0; s.enable_bloom = 1; s.enable_katana_grade = 1;\n"
        "        s.bloom_intensity = 1.05f; s.bloom_threshold = 0.36f; s.exposure = 1.42f;\n"
        "        s.bleach_bypass = 0.08f; s.saturation = 1.18f; s.contrast = 1.18f;",
        1,
    )
    return t
edit(pick("miopan_ue5_pipeline.cpp"), patch_ue5_max)

print("SELESAI: p9_audio_pacing_aim_maxlight.py")