import re
from pathlib import Path

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def patch_one(path, ops):
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    for tag, old, new in ops:
        n = text.count(old)
        if n != 1:
            raise RuntimeError(f"{path} [{tag}] matched {n}x (expected 1x)")
        text = text.replace(old, new, 1)
        print(f"OK {path.name} [{tag}]")
    if crlf:
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("utf-8"))

# ---------------------------------------------------------------------------
# 1. Ensure miopan_remake_camera.h & .cpp have missing Remake APIs (per-func)
# ---------------------------------------------------------------------------
cam_h = pick("miopan_remake_camera.h")
h_raw = cam_h.read_bytes().decode("utf-8")
h_crlf = "\r\n" in h_raw
h_txt = h_raw.replace("\r\n", "\n")

DECLS = [
    ("MioPan_RemakeCamSyncPose",            "void  MioPan_RemakeCamSyncPose(float yaw_rad, float pitch_rad);"),
    ("MioPan_RemakeCamSetGhostInfo",        "void  MioPan_RemakeCamSetGhostInfo(int active, float rel_angle_rad, float dist_m);"),
    ("MioPan_RemakeCamSetFatalTime",        "void  MioPan_RemakeCamSetFatalTime(float remain_sec);"),
    ("MioPan_RemakeCamTriggerDodge",        "void  MioPan_RemakeCamTriggerDodge(float side_sign);"),
    ("MioPan_RemakeCamSetCanHeal",          "void  MioPan_RemakeCamSetCanHeal(int can_heal);"),
    ("MioPan_RemakeCamCanHeal",             "int   MioPan_RemakeCamCanHeal(void);"),
    ("MioPan_RemakeCamRequestQuickHeal",    "void  MioPan_RemakeCamRequestQuickHeal(void);"),
    ("MioPan_RemakeCamConsumeQuickHeal",    "int   MioPan_RemakeCamConsumeQuickHeal(void);"),
    ("MioPan_RemakeCamSetAutoSaveToast",    "void  MioPan_RemakeCamSetAutoSaveToast(float sec, int slot_num);"),
    ("MioPan_RemakeCamAutoSaveEnabled",     "int   MioPan_RemakeCamAutoSaveEnabled(void);"),
    ("MioPan_RemakeCamAutoSaveSlot",        "int   MioPan_RemakeCamAutoSaveSlot(void);"),
    ("MioPan_RemakeCamWalkSpeedMult",       "float MioPan_RemakeCamWalkSpeedMult(void);"),
    ("MioPan_RemakeCamRunSpeedMult",        "float MioPan_RemakeCamRunSpeedMult(void);"),
    ("MioPan_RemakeCamAutoLockEnabled",     "int   MioPan_RemakeCamAutoLockEnabled(void);"),
    ("MioPan_RemakeCamAutoLockStrength",    "float MioPan_RemakeCamAutoLockStrength(void);"),
    ("MioPan_RemakeCamFatalTimeEnabled",    "int   MioPan_RemakeCamFatalTimeEnabled(void);"),
    ("MioPan_RemakeCamDirIndicatorEnabled", "int   MioPan_RemakeCamDirIndicatorEnabled(void);"),
    ("MioPan_RemakeCamFastObscuraEnabled",  "int   MioPan_RemakeCamFastObscuraEnabled(void);"),
    ("MioPan_RemakeCamQuickDodgeEnabled",   "int   MioPan_RemakeCamQuickDodgeEnabled(void);"),
    ("MioPan_RemakeCamDrawHudOverlay",      "void  MioPan_RemakeCamDrawHudOverlay(void);"),
]
missing_decls = [line for name, line in DECLS if not re.search(r"\b" + re.escape(name) + r"\s*\(", h_txt)]
if missing_decls:
    anchor_h = "void  MioPan_RemakeCamNotifyShutter(void);"
    if h_txt.count(anchor_h) != 1:
        anchor_h = "void MioPan_RemakeCamNotifyShutter(void);"
    h_txt = h_txt.replace(anchor_h, anchor_h + "\n" + "\n".join(missing_decls), 1)
    if h_crlf:
        h_txt = h_txt.replace("\n", "\r\n")
    cam_h.write_bytes(h_txt.encode("utf-8"))
    print(f"OK {cam_h.name} [added {len(missing_decls)} missing decls]")

cam_cpp = pick("miopan_remake_camera.cpp")
cam_raw = cam_cpp.read_bytes().decode("utf-8")
cam_crlf = "\r\n" in cam_raw
cam_txt = cam_raw.replace("\r\n", "\n")

DEFS = [
    ("MioPan_RemakeCamSyncPose",
     "void MioPan_RemakeCamSyncPose(float yaw_rad, float pitch_rad)\n{\n    (void)yaw_rad; (void)pitch_rad;\n}"),
    ("MioPan_RemakeCamSetGhostInfo",
     "void MioPan_RemakeCamSetGhostInfo(int active, float rel_angle_rad, float dist_m)\n{\n"
     "    s_rc_hud_ghost_active = active ? 1 : 0;\n    s_rc_hud_ghost_angle = rel_angle_rad;\n    s_rc_hud_ghost_dist = dist_m;\n}"),
    ("MioPan_RemakeCamSetFatalTime",
     "void MioPan_RemakeCamSetFatalTime(float remain_sec)\n{\n    s_rc_hud_fatal_time = (remain_sec > 0.0f) ? remain_sec : 0.0f;\n}"),
    ("MioPan_RemakeCamTriggerDodge",
     "void MioPan_RemakeCamTriggerDodge(float side_sign)\n{\n    (void)side_sign;\n    MioPan_RemakeCamNotifyShutter();\n}"),
    ("MioPan_RemakeCamSetCanHeal",
     "void  MioPan_RemakeCamSetCanHeal(int ch)      { s_rc_can_heal = ch ? 1 : 0; }"),
    ("MioPan_RemakeCamCanHeal",
     "int   MioPan_RemakeCamCanHeal(void)           { return s_rc_can_heal; }"),
    ("MioPan_RemakeCamRequestQuickHeal",
     "void  MioPan_RemakeCamRequestQuickHeal(void)  { s_rc_pending_heal = 1; }"),
    ("MioPan_RemakeCamConsumeQuickHeal",
     "int   MioPan_RemakeCamConsumeQuickHeal(void)  { if (!s_rc_pending_heal) return 0; s_rc_pending_heal = 0; return 1; }"),
    ("MioPan_RemakeCamSetAutoSaveToast",
     "void  MioPan_RemakeCamSetAutoSaveToast(float sec, int slot_num) { s_rc_hud_as_toast = sec; s_rc_hud_as_slot = slot_num; }"),
    ("MioPan_RemakeCamAutoSaveEnabled",
     "int   MioPan_RemakeCamAutoSaveEnabled(void)   { return s_rc_autosave_en; }"),
    ("MioPan_RemakeCamAutoSaveSlot",
     "int   MioPan_RemakeCamAutoSaveSlot(void)      { return (s_rc_autosave_slot < 0) ? 0 : ((s_rc_autosave_slot > 4) ? 4 : s_rc_autosave_slot); }"),
    ("MioPan_RemakeCamWalkSpeedMult",
     "float MioPan_RemakeCamWalkSpeedMult(void)     { return s_rc_walk_mult; }"),
    ("MioPan_RemakeCamRunSpeedMult",
     "float MioPan_RemakeCamRunSpeedMult(void)      { return s_rc_run_mult; }"),
    ("MioPan_RemakeCamAutoLockEnabled",
     "int   MioPan_RemakeCamAutoLockEnabled(void)   { return s_rc_auto_lock; }"),
    ("MioPan_RemakeCamAutoLockStrength",
     "float MioPan_RemakeCamAutoLockStrength(void)  { return s_rc_lock_strength; }"),
    ("MioPan_RemakeCamFatalTimeEnabled",
     "int   MioPan_RemakeCamFatalTimeEnabled(void)  { return s_rc_fatal_time; }"),
    ("MioPan_RemakeCamDirIndicatorEnabled",
     "int   MioPan_RemakeCamDirIndicatorEnabled(void){ return s_rc_dir_ind; }"),
    ("MioPan_RemakeCamFastObscuraEnabled",
     "int   MioPan_RemakeCamFastObscuraEnabled(void){ return s_rc_fast_obs; }"),
    ("MioPan_RemakeCamQuickDodgeEnabled",
     "int   MioPan_RemakeCamQuickDodgeEnabled(void) { return s_rc_quick_dodge; }"),
    ("MioPan_RemakeCamDrawHudOverlay",
     "void MioPan_RemakeCamDrawHudOverlay(void)\n{\n"
     "    if (MioPan_RemakeCamEnabled() == 0) { return; }\n"
     "    const ImGuiViewport *vp = ImGui::GetMainViewport();\n"
     "    const float w = vp->Size.x, h = vp->Size.y;\n"
     "    if (w <= 1.0f || h <= 1.0f) { return; }\n"
     "    ImDrawList *dl = ImGui::GetForegroundDrawList();\n"
     "    if (s_rc_hud_as_toast > 0.0f)\n    {\n"
     "        s_rc_hud_as_toast -= ImGui::GetIO().DeltaTime;\n"
     '        char buf[48]; snprintf(buf, sizeof(buf), "AUTO-SAVED (No. %d)", s_rc_hud_as_slot + 1);\n'
     "        const ImVec2 pos(vp->Pos.x + w * 0.03f, vp->Pos.y + h * 0.23f);\n"
     "        const ImVec2 ts = ImGui::CalcTextSize(buf);\n"
     "        dl->AddRectFilled(ImVec2(pos.x - 8, pos.y - 4), ImVec2(pos.x + ts.x + 8, pos.y + ts.y + 4), IM_COL32(24, 12, 14, 185), 6.0f);\n"
     "        dl->AddText(pos, IM_COL32(236, 206, 138, 245), buf);\n    }\n"
     "    if (s_rc_hud_fatal_time > 0.0f)\n    {\n"
     "        const float pulse = 0.55f + 0.45f * sinf((float)ImGui::GetTime() * 14.0f);\n"
     "        dl->AddRect(vp->Pos, ImVec2(vp->Pos.x + w, vp->Pos.y + h), IM_COL32(235, 58, 72, (int)(110 + 115 * pulse)), 0.0f, 0, 5.0f);\n"
     '        const char *lbl = "FATAL TIME"; const ImVec2 ts = ImGui::CalcTextSize(lbl);\n'
     "        dl->AddText(ImVec2(vp->Pos.x + (w - ts.x) * 0.5f, vp->Pos.y + h * 0.14f), IM_COL32(255, 224, 150, (int)(170 + 85 * pulse)), lbl);\n    }\n"
     "    if (s_rc_dir_ind != 0 && s_rc_hud_ghost_active != 0)\n    {\n"
     "        const float a = s_rc_hud_ghost_angle, abs_a = fabsf(a);\n"
     "        const float cx = vp->Pos.x + w * 0.5f, cy = vp->Pos.y + h * 0.065f, r = 18.0f;\n"
     "        const float px = sinf(a), py = -cosf(a);\n"
     "        const bool danger = (abs_a > 0.90f || s_rc_hud_ghost_dist < 3.0f);\n"
     "        const ImU32 ic = danger ? IM_COL32(240, 62, 74, 225) : IM_COL32(130, 210, 255, 195);\n"
     "        dl->AddCircle(ImVec2(cx, cy), r + 3.0f, IM_COL32(22, 14, 16, 130), 24, 1.5f);\n"
     "        dl->AddTriangleFilled(ImVec2(cx + px * r, cy + py * r), ImVec2(cx - py * 6.0f, cy + px * 6.0f), ImVec2(cx + py * 6.0f, cy - px * 6.0f), ic);\n"
     "        if (abs_a > 0.85f)\n        {\n"
     "            const float side = (a > 0.0f) ? 1.0f : -1.0f;\n"
     "            const float ex = vp->Pos.x + w * (side > 0.0f ? 0.95f : 0.05f), ey = vp->Pos.y + h * 0.50f;\n"
     "            dl->AddTriangleFilled(ImVec2(ex + side * 12.0f, ey), ImVec2(ex - side * 8.0f, ey - 16.0f), ImVec2(ex - side * 8.0f, ey + 16.0f), IM_COL32(235, 62, 74, 195));\n"
     "        }\n    }\n}"),
]

missing_defs = [
    code for name, code in DEFS
    if not re.search(r"(?:void|int|float)\s+" + re.escape(name) + r"\s*\([^)]*\)\s*\{", cam_txt)
]
if missing_defs:
    extra_inc = ""
    if "<stdio.h>" not in cam_txt and "<cstdio>" not in cam_txt:
        extra_inc += "#include <stdio.h>\n"
    if "<math.h>" not in cam_txt and "<cmath>" not in cam_txt:
        extra_inc += "#include <math.h>\n"
    if extra_inc:
        cam_txt = re.sub(
            r'(#include\s+"miopan_remake_camera\.h"\n)',
            lambda m: m.group(1) + extra_inc,
            cam_txt,
            count=1,
        )
    RC_VARS = (
        "\nstatic int   s_rc_auto_lock = 1;\n"
        "static float s_rc_lock_strength = 0.85f;\n"
        "static int   s_rc_fatal_time = 1;\n"
        "static int   s_rc_dir_ind = 1;\n"
        "static int   s_rc_fast_obs = 1;\n"
        "static int   s_rc_quick_dodge = 1;\n"
        "static float s_rc_walk_mult = 1.30f;\n"
        "static float s_rc_run_mult = 1.42f;\n"
        "static int   s_rc_autosave_en = 1;\n"
        "static int   s_rc_autosave_slot = 1;\n"
        "static int   s_rc_hud_ghost_active = 0;\n"
        "static float s_rc_hud_ghost_angle = 0.0f;\n"
        "static float s_rc_hud_ghost_dist = 0.0f;\n"
        "static float s_rc_hud_fatal_time = 0.0f;\n"
        "static float s_rc_hud_as_toast = 0.0f;\n"
        "static int   s_rc_hud_as_slot = 1;\n"
        "static int   s_rc_can_heal = 0;\n"
        "static int   s_rc_pending_heal = 0;\n\n"
    )
    m_sh = re.search(r"void\s+MioPan_RemakeCamNotifyShutter\s*\(\s*void\s*\)\s*\{", cam_txt)
    if not m_sh:
        raise RuntimeError("Could not locate MioPan_RemakeCamNotifyShutter in miopan_remake_camera.cpp")
    pos = m_sh.end() - 1
    depth = 0
    end_pos = -1
    while pos < len(cam_txt):
        ch = cam_txt[pos]
        if ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                end_pos = pos + 1
                break
        pos += 1
    if end_pos < 0:
        raise RuntimeError("Unclosed brace in MioPan_RemakeCamNotifyShutter")
    cam_txt = cam_txt[:end_pos] + "\n" + RC_VARS + "\n".join(missing_defs) + "\n" + cam_txt[end_pos:]

    if "Remake Speed / Combat / Auto-Save" not in cam_txt and 'if (ImGui::Button("Quick Turn 180"))' in cam_txt:
        cam_txt = cam_txt.replace(
            '        if (ImGui::Button("Quick Turn 180")) { MioPan_RemakeCamRequestQuickTurn(); }\n    }',
            '        if (ImGui::Button("Quick Turn 180")) { MioPan_RemakeCamRequestQuickTurn(); }\n    }\n'
            '    if (ImGui::CollapsingHeader("Remake Speed / Combat / Auto-Save", ImGuiTreeNodeFlags_DefaultOpen))\n    {\n'
            '        ImGui::SliderFloat("Walk Speed Mult", &s_rc_walk_mult, 1.00f, 1.65f, "%.2fx");\n'
            '        ImGui::SliderFloat("Run Speed Mult", &s_rc_run_mult, 1.00f, 1.70f, "%.2fx");\n'
            '        bool al = (s_rc_auto_lock != 0); if (ImGui::Checkbox("Auto Target Lock", &al)) s_rc_auto_lock = al ? 1 : 0;\n'
            '        ImGui::SliderFloat("Lock Strength", &s_rc_lock_strength, 0.2f, 2.0f, "%.2f");\n'
            '        bool ft = (s_rc_fatal_time != 0); if (ImGui::Checkbox("Fatal Time (No Film Drain)", &ft)) s_rc_fatal_time = ft ? 1 : 0;\n'
            '        bool di = (s_rc_dir_ind != 0); if (ImGui::Checkbox("Direction Indicator", &di)) s_rc_dir_ind = di ? 1 : 0;\n'
            '        bool fo = (s_rc_fast_obs != 0); if (ImGui::Checkbox("Fast Obscura Move / Run", &fo)) s_rc_fast_obs = fo ? 1 : 0;\n'
            '        bool qd = (s_rc_quick_dodge != 0); if (ImGui::Checkbox("Double-Tap RUN Dodge", &qd)) s_rc_quick_dodge = qd ? 1 : 0;\n'
            '        bool ase = (s_rc_autosave_en != 0); if (ImGui::Checkbox("Silent Auto-Save", &ase)) s_rc_autosave_en = ase ? 1 : 0;\n'
            '        const char *slots[] = {"No. 1", "No. 2", "No. 3", "No. 4", "No. 5"};\n'
            '        ImGui::Combo("Auto-Save Slot", &s_rc_autosave_slot, slots, 5);\n'
            '        if (ImGui::Button("Quick Heal")) { MioPan_RemakeCamRequestQuickHeal(); }\n    }',
            1,
        )
    if cam_crlf:
        cam_txt = cam_txt.replace("\n", "\r\n")
    cam_cpp.write_bytes(cam_txt.encode("utf-8"))
    print(f"OK {cam_cpp.name} [added {len(missing_defs)} missing defs]")

# ---------------------------------------------------------------------------
# 2. Ensure finder_camera.c has Auto Target Lock + Touch Look
# ---------------------------------------------------------------------------
fc = pick("finder_camera.c")
fc_txt = fc.read_text(encoding="utf-8")
if "MioPan_RemakeCamAutoLockEnabled" not in fc_txt and "MioPan_InputAimLook(&yaw, &pitch)" in fc_txt:
    patch_one(fc, [
        ("fc_inc", '#include "finder_camera.h"\n',
         '#include "finder_camera.h"\n#include "first_person_camera.h"\n#include "../enemy/enemy.h"\n'
         '#include "../../miopan/io/miopan_touch_controls.h"\n#include "../../miopan/gameplay/miopan_remake_camera.h"\n'
         '#include "../../miopan/rendering/miopan_scenery.h"\n'),
        ("fc_sync_after",
         "    gra3dcamSetFov((float)(m_plyr_camera.GetFOVRate() * FINDER_FOV));   /* 100 */\n"
         "    gra3dApplyCamera(NULL, 1);                                          /* 101 */",
         "    gra3dcamSetFov((float)(m_plyr_camera.GetFOVRate() * FINDER_FOV));   /* 100 */\n"
         "    gra3dApplyCamera(NULL, 1);                                          /* 101 */\n"
         "    if (MioPan_RemakeCamEnabled() != 0 && FirstPersonEnabled() == 0) { MioPan_RemakeCamSyncPose(pPlyrWrk->cmn_wrk.mbox.rot[1], pPlyrWrk->frot_x); }"),
        ("fc_touch_and_lock", "        if (MioPan_InputAimLook(&yaw, &pitch) != 0)\n",
         "        if (MioPan_Forecasting() == 0 && MioPan_RemakeCamEnabled() != 0 && FirstPersonEnabled() == 0)\n        {\n"
         "            static float s_lock_pause_t;\n            static int s_lock_cnt;\n"
         "            static int s_lock_idx = -1;\n            static int s_lock_los;\n"
         "            MIOPAN_POSED(s_lock_pause_t);\n            MIOPAN_POSED(s_lock_cnt);\n"
         "            MIOPAN_POSED(s_lock_idx);\n            MIOPAN_POSED(s_lock_los);\n"
         "            const float ldt = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);\n"
         "            MioPan_TouchState touch; MioPan_RemakeCamConfig cfg;\n"
         "            MioPan_TouchConsumeFrame(&touch); MioPan_RemakeCamGetConfig(&cfg);\n"
         "            const float sy = (cfg.sensitivity * cfg.sensitivity_yaw > 0.05f ? cfg.sensitivity * cfg.sensitivity_yaw : 0.05f);\n"
         "            const float sp = (cfg.sensitivity * cfg.sensitivity_pitch > 0.05f ? cfg.sensitivity * cfg.sensitivity_pitch : 0.05f);\n"
         "            const float ps = (cfg.invert_y != 0) ? -1.0f : 1.0f;\n"
         "            float tzoom = m_plyr_camera.GetFOVRate(); if (tzoom > 1.0f) tzoom = 1.0f; else if (tzoom < 0.2f) tzoom = 0.2f;\n"
         "            const float dy_t = touch.look_delta_yaw * sy * tzoom, dp_t = touch.look_delta_pitch * sp * ps * tzoom;\n"
         "            pMoveBox->rot[1] += dy_t; RotLimitChk(&pMoveBox->rot[1]);\n"
         "            pPlyrWrk->frot_x += dp_t;\n"
         "            if (FINDER_PITCH_LIMIT < pPlyrWrk->frot_x) pPlyrWrk->frot_x = FINDER_PITCH_LIMIT;\n"
         "            else if (pPlyrWrk->frot_x < -FINDER_PITCH_LIMIT) pPlyrWrk->frot_x = -FINDER_PITCH_LIMIT;\n"
         "            RotLimitChk(&pPlyrWrk->frot_x);\n"
         "            if (fabsf(dy_t) > 0.002f || fabsf(dp_t) > 0.002f || pad_x != 0 || pad_y != 0) s_lock_pause_t = 0.25f;\n"
         "            else if (s_lock_pause_t > 0.0f) s_lock_pause_t -= ldt;\n"
         "            float eye_p[3] = { pMoveBox->pos[0], pMoveBox->pos[1] - 709.0f, pMoveBox->pos[2] };\n"
         "            float f_x = sinf(pMoveBox->rot[1]), f_z = cosf(pMoveBox->rot[1]), r_x = cosf(pMoveBox->rot[1]), r_z = -sinf(pMoveBox->rot[1]);\n"
         "            int best_i = -1; float best_score = 99999.0f, best_rel = 0.0f, best_d = 0.0f;\n"
         "            if (MioPan_RemakeCamAutoLockEnabled() != 0 && s_lock_pause_t <= 0.0f)\n            {\n"
         "                s_lock_cnt++;\n"
         "                for (int ei = 0; ei < ENE_WRK_MAX; ei++)\n                {\n"
         "                    if (IsActEnemy(ei) == 0 || ene_wrk[ei].tr_rate == 0) continue;\n"
         "                    const float gx = ene_wrk[ei].mpos.p0[0], gy = ene_wrk[ei].mpos.p0[1], gz = ene_wrk[ei].mpos.p0[2];\n"
         "                    const float dx = gx - eye_p[0], dy = gy - eye_p[1], dz = gz - eye_p[2];\n"
         "                    const float d2 = dx * dx + dy * dy + dz * dz;\n"
         "                    if (d2 < 100.0f || d2 > 14000.0f * 14000.0f) continue;\n"
         "                    const float dist = sqrtf(d2);\n"
         "                    const float fwd_dot = (dx * f_x + dz * f_z) / dist;\n"
         "                    if (fwd_dot < 0.35f) continue;\n"
         "                    const float right_dot = (dx * r_x + dz * r_z) / dist;\n"
         "                    const float ang = fabsf(atan2f(right_dot, fwd_dot));\n"
         "                    const float score = ang + dist * 0.00004f - ((ei == s_lock_idx) ? 0.15f : 0.0f);\n"
         "                    if (score < best_score)\n                    {\n"
         "                        best_score = score; best_i = ei;\n"
         "                        best_rel = atan2f(dx * r_x + dz * r_z, dx * f_x + dz * f_z); best_d = dist;\n"
         "                    }\n"
         "                }\n"
         "                if (best_i >= 0)\n                {\n"
         "                    const float gx = ene_wrk[best_i].mpos.p0[0], gy = ene_wrk[best_i].mpos.p0[1], gz = ene_wrk[best_i].mpos.p0[2];\n"
         "                    const float dx = gx - eye_p[0], dy = gy - eye_p[1], dz = gz - eye_p[2];\n"
         "                    if ((s_lock_cnt & 3) == 0 || best_i != s_lock_idx)\n                    {\n"
         "                        const float inv = 1.0f / best_d;\n"
         "                        const float dir[3] = { dx * inv, dy * inv, dz * inv };\n"
         "                        const float hit = MioPan_SceneryCast(eye_p, dir, best_d, 18.0f, 35.0f);\n"
         "                        s_lock_los = (hit >= best_d - 160.0f) ? 1 : 0;\n"
         "                    }\n"
         "                    s_lock_idx = best_i;\n"
         "                    if (s_lock_los != 0)\n                    {\n"
         "                        const float hz = sqrtf(dx * dx + dz * dz);\n"
         "                        const float want_yaw = atan2f(dx, dz);\n"
         "                        float dyaw = want_yaw - pMoveBox->rot[1];\n"
         "                        while (dyaw > FC_PI) dyaw -= 2.0f * FC_PI;\n"
         "                        while (dyaw < -FC_PI) dyaw += 2.0f * FC_PI;\n"
         "                        const float want_pitch = atan2f(eye_p[1] - gy, hz > 1.0f ? hz : 1.0f);\n"
         "                        float dpitch = want_pitch - pPlyrWrk->frot_x;\n"
         "                        const float lock_k = 1.0f - expf(-5.5f * MioPan_RemakeCamAutoLockStrength() * ldt);\n"
         "                        pMoveBox->rot[1] += dyaw * lock_k; RotLimitChk(&pMoveBox->rot[1]);\n"
         "                        pPlyrWrk->frot_x += dpitch * lock_k;\n"
         "                        if (FINDER_PITCH_LIMIT < pPlyrWrk->frot_x) pPlyrWrk->frot_x = FINDER_PITCH_LIMIT;\n"
         "                        else if (pPlyrWrk->frot_x < -FINDER_PITCH_LIMIT) pPlyrWrk->frot_x = -FINDER_PITCH_LIMIT;\n"
         "                        RotLimitChk(&pPlyrWrk->frot_x);\n"
         "                    }\n"
         "                }\n"
         "                else { s_lock_idx = -1; s_lock_los = 0; }\n"
         "                (void)best_rel;\n"
         "            }\n"
         "        }\n"
         "        if (MioPan_InputAimLook(&yaw, &pitch) != 0)\n"),
    ])

# ---------------------------------------------------------------------------
# 3. Ensure miopan_ui.cpp draws the Remake HUD overlay
# ---------------------------------------------------------------------------
ui = pick("miopan_ui.cpp")
if "MioPan_RemakeCamDrawHudOverlay" not in ui.read_text(encoding="utf-8"):
    patch_one(ui, [
        ("ui_inc_rcam", "namespace MioPanUi\n{",
         '#include "../gameplay/miopan_remake_camera.h"\n\nnamespace MioPanUi\n{'),
        ("ui_draw_hud", "    DrawMainMenuBar();\n",
         "    DrawMainMenuBar();\n    MioPan_RemakeCamDrawHudOverlay();\n"),
    ])

# ---------------------------------------------------------------------------
# 4. player.c: 100% Remake Movement Inertia, Fast Obscura, Quick Dodge,
#              Quick Heal (usable during grabs), and Fatal Time (0 film drain)
# ---------------------------------------------------------------------------
ply = pick("player.c")
if "s_fatal_time_sec" not in ply.read_text(encoding="utf-8"):
    REMAKE_HELPERS = (
        "static float s_fatal_time_sec = 0.0f;\n"
        "static float s_dodge_t = 0.0f;\n"
        "static float s_dodge_cd = 0.0f;\n"
        "static float s_dodge_vx = 0.0f;\n"
        "static float s_dodge_vz = 0.0f;\n"
        "static float s_run_tap_cd = 0.0f;\n"
        "static float s_remake_vx = 0.0f;\n"
        "static float s_remake_vz = 0.0f;\n"
        "MIOPAN_POSED(s_fatal_time_sec);\n"
        "MIOPAN_POSED(s_dodge_t);\n"
        "MIOPAN_POSED(s_dodge_cd);\n"
        "MIOPAN_POSED(s_dodge_vx);\n"
        "MIOPAN_POSED(s_dodge_vz);\n"
        "MIOPAN_POSED(s_run_tap_cd);\n"
        "MIOPAN_POSED(s_remake_vx);\n"
        "MIOPAN_POSED(s_remake_vz);\n\n"
        "static float PlyrTickDt(void)\n"
        "{\n"
        "    const float base = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);\n"
        "    return base * MioPan_ForecastShare();\n"
        "}\n\n"
        "static void PlyrTryQuickDodge(float stick_rot)\n"
        "{\n"
        "    if (MioPan_Forecasting() != 0 || MioPan_RemakeCamEnabled() == 0 ||\n"
        "        MioPan_RemakeCamQuickDodgeEnabled() == 0)\n"
        "    {\n"
        "        return;\n"
        "    }\n"
        "    const float dt = PlyrTickDt();\n"
        "    if (s_dodge_cd > 0.0f)   { s_dodge_cd = (s_dodge_cd > dt) ? (s_dodge_cd - dt) : 0.0f; }\n"
        "    if (s_run_tap_cd > 0.0f) { s_run_tap_cd = (s_run_tap_cd > dt) ? (s_run_tap_cd - dt) : 0.0f; }\n"
        "    if (*paddat[4] == 1)\n"
        "    {\n"
        "        if (s_run_tap_cd > 0.0f && s_dodge_cd <= 0.0f)\n"
        "        {\n"
        "            float dir_yaw = plyr_wrk.cmn_wrk.mbox.rot[1] + 3.1415925f;\n"
        "            float side_sign = 1.0f;\n"
        "            if (stick_rot != 10.0f)\n"
        "            {\n"
        "                dir_yaw = stick_rot + plyr_wrk.prot;\n"
        "                side_sign = (sinf(stick_rot) >= 0.0f) ? 1.0f : -1.0f;\n"
        "            }\n"
        "            const float burst = (GetPALMode() != 0) ? (44.0f * 1.2f) : 44.0f;\n"
        "            s_dodge_vx = burst * sinf(dir_yaw);\n"
        "            s_dodge_vz = burst * cosf(dir_yaw);\n"
        "            s_dodge_t  = 0.22f;\n"
        "            s_dodge_cd = 0.58f;\n"
        "            s_run_tap_cd = 0.0f;\n"
        "            if (plyr_wrk.cmn_wrk.st.invisible_timer < 14)\n"
        "            {\n"
        "                plyr_wrk.cmn_wrk.st.invisible_timer = 14;\n"
        "            }\n"
        "            MioPan_RemakeCamTriggerDodge(side_sign);\n"
        "        }\n"
        "        else\n"
        "        {\n"
        "            s_run_tap_cd = 0.28f;\n"
        "        }\n"
        "    }\n"
        "}\n\n"
        "static void PlyrUpdateQuickHeal(void)\n"
        "{\n"
        "    if (MioPan_Forecasting() != 0) { return; }\n"
        "    int heal_id = -1;\n"
        "    for (int id = 0; id < ITEM_DAT_MAX; id++)\n"
        "    {\n"
        "        if (item_dat[id].type == ITEM_TYPE_HP && GetPlyrItemHaveNum(id) > 0)\n"
        "        {\n"
        "            heal_id = id;\n"
        "            break;\n"
        "        }\n"
        "    }\n"
        "    const int need = (plyr_wrk.cmn_wrk.st.hp > 0 &&\n"
        "                      plyr_wrk.cmn_wrk.st.hp < plyr_wrk.cmn_wrk.st.hpmax) ? 1 : 0;\n"
        "    MioPan_RemakeCamSetCanHeal((heal_id >= 0 && need != 0) ? 1 : 0);\n"
        "    if (heal_id >= 0 && need != 0 && MioPan_RemakeCamConsumeQuickHeal() != 0)\n"
        "    {\n"
        "        u_int nhp = (u_int)plyr_wrk.cmn_wrk.st.hp + (u_int)item_dat[heal_id].value;\n"
        "        if (nhp > plyr_wrk.cmn_wrk.st.hpmax) { nhp = plyr_wrk.cmn_wrk.st.hpmax; }\n"
        "        plyr_wrk.cmn_wrk.st.hp = (u_short)nhp;\n"
        "        plyr_wrk.cmn_wrk.st.rhpdmg = 0;\n"
        "        plyr_wrk.cmn_wrk.st.rhspdmg = 0;\n"
        "        ItemLost(heal_id, 1);\n"
        "        SystemBankPlay(8, 1, 1, 0, (SND_3D_SET *)0, 0x3200, 0x1000);\n"
        "    }\n"
        "}\n\n"
        "static void PlyrApplyRemakeInertia(float *tv, int is_moving, int is_sprinting)\n"
        "{\n"
        "    if (MioPan_Forecasting() != 0) { return; }\n"
        "    const float mult = is_sprinting ? MioPan_RemakeCamRunSpeedMult()\n"
        "                                    : MioPan_RemakeCamWalkSpeedMult();\n"
        "    float tgt_x = is_moving ? (tv[0] * mult) : 0.0f;\n"
        "    float tgt_z = is_moving ? (tv[2] * mult) : 0.0f;\n"
        "    const float dt = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);\n"
        "    const float rate = is_moving ? 13.5f : 16.0f;\n"
        "    const float k = 1.0f - expf(-rate * dt);\n"
        "    s_remake_vx += (tgt_x - s_remake_vx) * k;\n"
        "    s_remake_vz += (tgt_z - s_remake_vz) * k;\n"
        "    if (!is_moving && (s_remake_vx * s_remake_vx + s_remake_vz * s_remake_vz) < 0.02f)\n"
        "    {\n"
        "        s_remake_vx = 0.0f; s_remake_vz = 0.0f;\n"
        "    }\n"
        "    tv[0] = s_remake_vx;\n"
        "    tv[2] = s_remake_vz;\n"
        "}\n\n"
        "static void FinderModeEndJob(void);"
    )
    patch_one(ply, [
        ("pl_helpers", "static void FinderModeEndJob(void);", REMAKE_HELPERS),
        ("pl_finder_end_ft",
         "void SetPlyrFinderEnd2(void)\n{",
         "void SetPlyrFinderEnd2(void)\n{\n    s_fatal_time_sec = 0.0f;\n    MioPan_RemakeCamSetFatalTime(0.0f);"),
        ("pl_finder_qend_ft",
         "void SetPlyrFinderQEnd(void)\n{",
         "void SetPlyrFinderQEnd(void)\n{\n    s_fatal_time_sec = 0.0f;\n    MioPan_RemakeCamSetFatalTime(0.0f);"),
        ("pl_heal_cmn",
         "    if (plyr_wrk.move_lock_cnt == 0)\n    {",
         "    PlyrUpdateQuickHeal();\n    if (plyr_wrk.move_lock_cnt == 0)\n    {"),
        ("pl_heal_dmg",
         "int PlyrDamageCtrl(void)\n{",
         "int PlyrDamageCtrl(void)\n{\n    PlyrUpdateQuickHeal();"),
        ("pl_explore_inertia",
         "    u_char no_move = PlyrMoveStaChk(rot);\n"
         "    GetMoveSpeed(tv);\n"
         "    if (rot == 10.0f || no_move != 0)\n    {\n"
         "        RotFvector(mb->rot, tv);\n"
         "        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;\n"
         "        return;\n    }\n\n"
         "    fr[1] = rot + plyr_wrk.prot;\n"
         "    RotLimitChk(&fr[1]);\n"
         "    float diff = fr[1] - mb->rot[1];\n"
         "    RotLimitChk(&diff);\n"
         "    float step = ((GetPALMode() != 0) ? 0.36f : 0.30f) * MioPan_ForecastShare();\n\n"
         "    RotFvector(fr, tv);\n"
         "    if (fabsf(diff) > step)\n    {\n"
         "        mb->rot[1] += (diff >= 0.0f) ? step : -step;\n"
         "        RotLimitChk(&mb->rot[1]);\n"
         "        plyr_wrk.cmn_wrk.st.mvsta |= 0x400;\n    }\n"
         "    else\n    {\n"
         "        mb->rot[1] = fr[1];\n"
         "        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;\n    }",
         "    u_char no_move = PlyrMoveStaChk(rot);\n"
         "    GetMoveSpeed(tv);\n"
         "    const int is_moving = (rot != 10.0f && no_move == 0);\n"
         "    const int is_sprinting = ((plyr_wrk.cmn_wrk.st.mvsta & 1) != 0);\n"
         "    if (!is_moving)\n    {\n"
         "        RotFvector(mb->rot, tv);\n"
         "        PlyrApplyRemakeInertia(tv, 0, is_sprinting);\n"
         "        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;\n"
         "        return;\n    }\n\n"
         "    fr[1] = rot + plyr_wrk.prot;\n"
         "    RotLimitChk(&fr[1]);\n"
         "    float diff = fr[1] - mb->rot[1];\n"
         "    RotLimitChk(&diff);\n"
         "    const float base_turn = is_sprinting ? 0.28f : 0.34f;\n"
         "    float step = ((GetPALMode() != 0) ? (base_turn * 1.2f) : base_turn) * MioPan_ForecastShare();\n\n"
         "    RotFvector(fr, tv);\n"
         "    PlyrApplyRemakeInertia(tv, 1, is_sprinting);\n"
         "    if (fabsf(diff) > step)\n    {\n"
         "        mb->rot[1] += (diff >= 0.0f) ? step : -step;\n"
         "        RotLimitChk(&mb->rot[1]);\n"
         "        plyr_wrk.cmn_wrk.st.mvsta |= 0x400;\n    }\n"
         "    else\n    {\n"
         "        mb->rot[1] = fr[1];\n"
         "        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;\n    }"),
        ("pl_backpedal_inertia",
         "    u_char no_move = PlyrMoveStaChk(rot);\n"
         "    GetMoveSpeed(tv);\n"
         "    if (rot == 10.0f || no_move != 0) { RotFvector(mb->rot, tv); return; }\n\n"
         "    fr[1] = plyr_wrk.prot + rot;\n"
         "    RotLimitChk(&fr[1]);\n"
         "    RotFvector(fr, tv);",
         "    u_char no_move = PlyrMoveStaChk(rot);\n"
         "    GetMoveSpeed(tv);\n"
         "    const int is_sprinting = ((plyr_wrk.cmn_wrk.st.mvsta & 1) != 0);\n"
         "    if (rot == 10.0f || no_move != 0)\n    {\n"
         "        RotFvector(mb->rot, tv);\n"
         "        PlyrApplyRemakeInertia(tv, 0, is_sprinting);\n"
         "        return;\n    }\n\n"
         "    fr[1] = plyr_wrk.prot + rot;\n"
         "    RotLimitChk(&fr[1]);\n"
         "    RotFvector(fr, tv);\n"
         "    PlyrApplyRemakeInertia(tv, 1, is_sprinting);"),
        ("pl_dodge_nmode",
         "    else if (MioPan_RemakeCamViewActive() != 0)\n    {\n"
         "        if (MioPan_RemakeCamShouldBackPedal() != 0) { PlyrMoveChkRemakeBackPedal(&plyr_wrk.cmn_wrk.mbox, tv, rot); }\n"
         "        else                                        { PlyrMoveChkRemakeExplore(&plyr_wrk.cmn_wrk.mbox, tv, rot); }\n    }",
         "    else if (MioPan_RemakeCamViewActive() != 0)\n    {\n"
         "        PlyrTryQuickDodge(rot);\n"
         "        if (MioPan_RemakeCamShouldBackPedal() != 0) { PlyrMoveChkRemakeBackPedal(&plyr_wrk.cmn_wrk.mbox, tv, rot); }\n"
         "        else                                        { PlyrMoveChkRemakeExplore(&plyr_wrk.cmn_wrk.mbox, tv, rot); }\n"
         "        if (s_dodge_t > 0.0f)\n        {\n"
         "            const float dt = PlyrTickDt();\n"
         "            s_dodge_t = (s_dodge_t > dt) ? (s_dodge_t - dt) : 0.0f;\n"
         "            tv[0] += s_dodge_vx * MioPan_ForecastShare();\n"
         "            tv[2] += s_dodge_vz * MioPan_ForecastShare();\n        }\n    }"),
        ("pl_fast_obscura",
         "        plyr_wrk.spd[2] = (GetPALMode() != 0) ? (10.5f * 1.2f) : 10.5f;",
         "        float obs_spd = 10.5f;\n"
         "        if (MioPan_RemakeCamEnabled() != 0 && MioPan_RemakeCamFastObscuraEnabled() != 0)\n"
         "        {\n"
         "            obs_spd = (*paddat[4] != 0) ? 28.0f : 18.5f;\n"
         "        }\n"
         "        plyr_wrk.spd[2] = (GetPALMode() != 0) ? (obs_spd * 1.2f) : obs_spd;"),
        ("pl_fatal_trigger_sub",
         "    int dmg = PhotoDmgChk2(bWithLenz);\n"
         "    MioPan_RemakeCamNotifyShutter();\n"
         "    PlayerTakePictJob(dmg, bWithLenz);\n"
         "    printf(\"dmg = %d\\n\", dmg);\n\n"
         "    if (m_plyr_camera.camera_film.mFilmType != 0) { ItemLost(m_plyr_camera.camera_film.mFilmType, 1); }",
         "    int dmg = PhotoDmgChk2(bWithLenz);\n"
         "    MioPan_RemakeCamNotifyShutter();\n"
         "    const int in_fatal_now = (MioPan_RemakeCamFatalTimeEnabled() != 0 && s_fatal_time_sec > 0.0f);\n"
         "    if (SPState == SHUTTER_CHANCE_SP && MioPan_RemakeCamFatalTimeEnabled() != 0)\n"
         "    {\n"
         "        s_fatal_time_sec = 4.2f;\n"
         "        MioPan_RemakeCamSetFatalTime(s_fatal_time_sec);\n"
         "    }\n"
         "    PlayerTakePictJob(dmg, bWithLenz);\n"
         "    printf(\"dmg = %d\\n\", dmg);\n\n"
         "    if (m_plyr_camera.camera_film.mFilmType != 0 && in_fatal_now == 0)\n"
         "    {\n"
         "        ItemLost(m_plyr_camera.camera_film.mFilmType, 1);\n"
         "    }"),
        ("pl_fatal_rapid_tm",
         "    plyr_wrk.no_photo_tm = 10;",
         "    plyr_wrk.no_photo_tm = (MioPan_RemakeCamFatalTimeEnabled() != 0 && s_fatal_time_sec > 0.0f) ? 5 : 10;"),
        ("pl_fatal_charger",
         "    if (CPhotoCharger::IsReady(&m_plyr_camera.charger) == 0)",
         "    if (CPhotoCharger::IsReady(&m_plyr_camera.charger) == 0 &&\n"
         "        !(MioPan_RemakeCamFatalTimeEnabled() != 0 && s_fatal_time_sec > 0.0f))"),
        ("pl_fatal_tick_finder",
         "void PlyrFinderCtrl(void)\n{",
         "void PlyrFinderCtrl(void)\n{\n"
         "    if (s_fatal_time_sec > 0.0f && MioPan_Forecasting() == 0)\n"
         "    {\n"
         "        const float fdt = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);\n"
         "        s_fatal_time_sec = (s_fatal_time_sec > fdt) ? (s_fatal_time_sec - fdt) : 0.0f;\n"
         "        MioPan_RemakeCamSetFatalTime(s_fatal_time_sec);\n"
         "    }"),
    ])

# ---------------------------------------------------------------------------
# 5. ingame.c: Silent Auto-Save (defined BEFORE init_Story_Main so all callers see it)
# ---------------------------------------------------------------------------
ing = pick("ingame.c")
if "MioPan_SilentAutoSaveTick" not in ing.read_text(encoding="utf-8"):
    AUTOSAVE_BODY = (
        "static int   s_as_prev_room = -1;\n"
        "static int   s_as_prev_area = -1;\n"
        "static int   s_as_prev_chap = -1;\n"
        "static int   s_as_in_cutscene = 0;\n"
        "static int   s_as_pending = 0;\n"
        "static float s_as_cooldown = 3.0f;\n\n"
        "static int MioPan_WriteMcFileSync(const char *path, const void *buf, int size)\n"
        "{\n"
        "    int cmd = 0, res = 0;\n"
        "    if (sceMcOpen(0, 0, path, sceMcFileAttrWriteable | sceMcFileCreateFile) != 0) { return 0; }\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    if (res < 0) { return 0; }\n"
        "    const int fd = res;\n"
        "    int wr_ok = (sceMcWrite(fd, (void *)buf, size) == 0);\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    if (res < 0) { wr_ok = 0; }\n"
        "    sceMcClose(fd);\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    return wr_ok;\n"
        "}\n\n"
        "static int MioPan_ReadMcFileSync(const char *path, void *buf, int size)\n"
        "{\n"
        "    int cmd = 0, res = 0;\n"
        "    if (sceMcOpen(0, 0, path, sceMcFileAttrReadable) != 0) { return 0; }\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    if (res < 0) { return 0; }\n"
        "    const int fd = res;\n"
        "    int rd_ok = (sceMcRead(fd, buf, size) == 0);\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    if (res < 0) { rd_ok = 0; }\n"
        "    sceMcClose(fd);\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    return rd_ok;\n"
        "}\n\n"
        "static void MioPan_EnsureSaveDirExists(void)\n"
        "{\n"
        "    char search_path[55];\n"
        "    sceMcTblGetDir dir_tbl[18];\n"
        "    int cmd = 0, res = 0;\n"
        "    MemoryCardMakeSearchDirPath(search_path, 0);\n"
        "    if (sceMcGetDir(0, 0, search_path, 0, 18, dir_tbl) == 0)\n"
        "    {\n"
        "        sceMcSync(0, &cmd, &res);\n"
        "        if (res >= GetMemoryCardAllFileNum(0) - 2) { return; }\n"
        "    }\n"
        "    char dir_name[21];\n"
        "    MemoryCardSetDirName(dir_name, 0);\n"
        "    sceMcMkdir(0, 0, dir_name);\n"
        "    sceMcSync(0, &cmd, &res);\n"
        "    for (int f = 0; f < GetMemoryCardDataFileNum(0); f++)\n"
        "    {\n"
        "        char fp[55];\n"
        "        MemoryCardSetFilePath(fp, 0, f);\n"
        "        if (sceMcOpen(0, 0, fp, sceMcFileAttrReadable) == 0)\n"
        "        {\n"
        "            sceMcSync(0, &cmd, &res);\n"
        "            if (res >= 0) { sceMcClose(res); sceMcSync(0, &cmd, &res); continue; }\n"
        "        }\n"
        "        const int sz = GetMemoryCardDataSize(0, f);\n"
        "        char *tmp = (char *)calloc(1, (size_t)sz);\n"
        "        if (tmp != nullptr)\n"
        "        {\n"
        "            memset(tmp + sz - 4, -1, 4);\n"
        "            MioPan_WriteMcFileSync(fp, tmp, sz);\n"
        "            free(tmp);\n"
        "        }\n"
        "    }\n"
        "    char ipath[55];\n"
        "    MemoryCardSetIconSysPath(ipath, 0);\n"
        "    sceMcIconSys isys = MemoryCardSetIconSysData(0);\n"
        "    MioPan_WriteMcFileSync(ipath, &isys, (int)sizeof(isys));\n"
        "    char ico_path[55];\n"
        "    MemoryCardSetIconFilePath(ico_path, 0, 0);\n"
        "    int ico_sz = GetIconDataSize(0, 0);\n"
        "    if (ico_sz <= 0) { ico_sz = 1024; }\n"
        "    void *ico_tmp = calloc(1, (size_t)ico_sz);\n"
        "    if (ico_tmp != nullptr) { MioPan_WriteMcFileSync(ico_path, ico_tmp, ico_sz); free(ico_tmp); }\n"
        "}\n\n"
        "static int MioPan_PerformSilentAutoSave(int slot_idx)\n"
        "{\n"
        "    if (MemoryCardIsInUse()) { return 0; }\n"
        "    if (slot_idx < 0 || slot_idx > 4) { slot_idx = 1; }\n"
        "    MioPan_EnsureSaveDirExists();\n\n"
        "    char head_path[55], sys_path[55], slot_path[55];\n"
        "    MemoryCardSetFilePath(sys_path, 0, 0);\n"
        "    MemoryCardSetFilePath(head_path, 0, 1);\n"
        "    MemoryCardSetFilePath(slot_path, 0, 2 + slot_idx);\n\n"
        "    const int head_sz = GetMemoryCardDataSize(0, 1);\n"
        "    char *head_buf = (char *)malloc((size_t)head_sz);\n"
        "    if (head_buf == nullptr) { return 0; }\n"
        "    if (MioPan_ReadMcFileSync(head_path, head_buf, head_sz) != 0)\n"
        "    {\n"
        "        DevelopMemoryCardLoadData(head_buf, 0, 1);\n"
        "    }\n"
        "    SetMemoryCardPlayDataHead(slot_idx, (char)ingame_wrk.clear_save_flg);\n"
        "    SetMemoryCardSaveDataToBuff(head_buf, 0, 1);\n"
        "    const int head_ok = MioPan_WriteMcFileSync(head_path, head_buf, head_sz);\n"
        "    free(head_buf);\n\n"
        "    const int sys_sz = GetMemoryCardDataSize(0, 0);\n"
        "    char *sys_buf = (char *)malloc((size_t)sys_sz);\n"
        "    if (sys_buf != nullptr)\n"
        "    {\n"
        "        SetMemoryCardSaveDataToBuff(sys_buf, 0, 0);\n"
        "        MioPan_WriteMcFileSync(sys_path, sys_buf, sys_sz);\n"
        "        free(sys_buf);\n"
        "    }\n\n"
        "    const int slot_sz = GetMemoryCardDataSize(0, 2 + slot_idx);\n"
        "    char *slot_buf = (char *)malloc((size_t)slot_sz);\n"
        "    if (slot_buf == nullptr) { return 0; }\n"
        "    SetMemoryCardSaveDataToBuff(slot_buf, 0, 2 + slot_idx);\n"
        "    const int slot_ok = MioPan_WriteMcFileSync(slot_path, slot_buf, slot_sz);\n"
        "    free(slot_buf);\n"
        "    return (head_ok != 0 && slot_ok != 0) ? 1 : 0;\n"
        "}\n\n"
        "static void MioPan_SilentAutoSaveTick(void)\n"
        "{\n"
        "    if (MioPan_Forecasting() != 0 || MioPan_StepFrame() == 0) { return; }\n"
        "    const float dt = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);\n"
        "    if (s_as_cooldown > 0.0f) { s_as_cooldown -= dt; }\n"
        "    if (CheckIngameMission() != 0 || MioPan_RemakeCamAutoSaveEnabled() == 0) { return; }\n\n"
        "    const int room_now = GetPlyrRoomID();\n"
        "    const int area_now = GetPlyrAreaNo();\n"
        "    const int chap_now = ingame_wrk.mChapterNo.Get();\n"
        "    if (s_as_prev_room < 0) { s_as_prev_room = room_now; }\n"
        "    if (s_as_prev_area < 0) { s_as_prev_area = area_now; }\n"
        "    if (s_as_prev_chap < 0) { s_as_prev_chap = chap_now; }\n\n"
        "    int ev_active = (movie_projecterIsReq() != 0 || phase_change_reqs.event_stop_cnt != 0);\n"
        "    if (ev_active == 0)\n"
        "    {\n"
        "        for (int i = 0; i < EVENT_STATE_MAX; i++)\n"
        "        {\n"
        "            const u_char st = ev_wrk.ev_state[i].state;\n"
        "            if (st == EV_STATE_INIT || st == EV_STATE_EXE)\n"
        "            {\n"
        "                ev_active = 1;\n"
        "                break;\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    if (ev_active != 0) { s_as_in_cutscene = 1; }\n"
        "    else if (s_as_in_cutscene != 0)\n"
        "    {\n"
        "        s_as_in_cutscene = 0;\n"
        "        s_as_pending = 1;\n"
        "    }\n\n"
        "    if (room_now != s_as_prev_room || area_now != s_as_prev_area || chap_now != s_as_prev_chap)\n"
        "    {\n"
        "        s_as_prev_room = room_now;\n"
        "        s_as_prev_area = area_now;\n"
        "        s_as_prev_chap = chap_now;\n"
        "        s_as_pending = 1;\n"
        "    }\n\n"
        "    if (s_as_pending == 0 || s_as_cooldown > 0.0f) { return; }\n"
        "    if (ev_active != 0 || plyr_wrk.cmn_wrk.mode != 0 || plyr_wrk.cmn_wrk.st.hp == 0 ||\n"
        "        plyr_wrk.move_lock_cnt != 0 || ingame_wrk.MenuIsLocked() != 0 ||\n"
        "        phase_change_reqs.game_over != 0 || phase_change_reqs.game_over_pre != 0)\n"
        "    {\n"
        "        return;\n"
        "    }\n\n"
        "    const int slot_idx = MioPan_RemakeCamAutoSaveSlot();\n"
        "    if (MioPan_PerformSilentAutoSave(slot_idx) != 0)\n"
        "    {\n"
        "        s_as_pending = 0;\n"
        "        s_as_cooldown = 6.0f;\n"
        "        MioPan_RemakeCamSetAutoSaveToast(2.8f, slot_idx);\n"
        "    }\n"
        "}\n\n"
    )
    patch_one(ing, [
        ("ing_as_inc",
         '#include "../miopan/os/miopan_forecast.h"   /* PORT: MioPan_ForecastRun */\n',
         '#include "../miopan/os/miopan_forecast.h"   /* PORT: MioPan_ForecastRun */\n'
         "#include <stdlib.h>\n"
         '#include "event/prg/ev_main.h"\n'
         '#include "../sdk/libmc.h"\n'
         '#include "../system/mc/prg/mc.h"\n'
         '#include "../system/mc/prg/mc_set_data.h"\n'
         '#include "../miopan/gameplay/miopan_remake_camera.h"\n'),
        ("ing_as_defs_and_reset",
         "void init_Story_Main(void)\n{",
         AUTOSAVE_BODY +
         "void init_Story_Main(void)\n{\n"
         "    s_as_prev_room = -1; s_as_prev_area = -1; s_as_prev_chap = -1;\n"
         "    s_as_in_cutscene = 0; s_as_pending = 0; s_as_cooldown = 3.0f;"),
        ("ing_as_tick",
         "    RoomInCheckMain();                                                  /* 905 */\n"
         "    EventMain();                                                        /* 908 */",
         "    RoomInCheckMain();                                                  /* 905 */\n"
         "    EventMain();                                                        /* 908 */\n"
         "    MioPan_SilentAutoSaveTick();"),
        ("ing_as_door",
         "    if (ret != 0) {\n        SetIngameDoorMode(0);",
         "    if (ret != 0) {\n        s_as_pending = 1;\n        SetIngameDoorMode(0);"),
    ])

# ---------------------------------------------------------------------------
# 6. miopan_ue5_pipeline.cpp: Keep puddle_ssr OFF by default for SD450/SD685
# ---------------------------------------------------------------------------
ue5_cpp = pick("miopan_ue5_pipeline.cpp")
u_raw = ue5_cpp.read_bytes().decode("utf-8")
u_crlf = "\r\n" in u_raw
u_txt = u_raw.replace("\r\n", "\n")
if "s.enable_puddle_ssr = 1;" in u_txt:
    u_txt = u_txt.replace("s.enable_puddle_ssr = 1;", "s.enable_puddle_ssr = 0;", 1)
    if u_crlf:
        u_txt = u_txt.replace("\n", "\r\n")
    ue5_cpp.write_bytes(u_txt.encode("utf-8"))
    print(f"OK {ue5_cpp.name} [default_puddle_ssr_off_for_sd450_sd685]")

print("SELESAI: p7_remake_gameplay_autosave.py")