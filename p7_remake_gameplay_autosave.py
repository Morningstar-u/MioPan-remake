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
# 1. player.c: 100% Remake Movement Inertia, Fast Obscura, Quick Dodge,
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
         "    if (rot == 10.0f || no_move != 0)\n"
         "    {\n"
         "        RotFvector(mb->rot, tv);\n"
         "        PlyrApplyRemakeInertia(tv, 0, is_sprinting);\n"
         "        return;\n"
         "    }\n\n"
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
# 2. ingame.c: Silent Auto-Save on Room Change, Cutscene/Movie End, & Chapter
# ---------------------------------------------------------------------------
ing = pick("ingame.c")
if "MioPan_SilentAutoSaveTick" not in ing.read_text(encoding="utf-8"):
    AUTOSAVE_CORE = (
        "#include <stdlib.h>\n"
        '#include "event/prg/ev_main.h"\n'
        '#include "../sdk/libmc.h"\n'
        '#include "../system/mc/prg/mc.h"\n'
        '#include "../system/mc/prg/mc_set_data.h"\n'
        '#include "../miopan/gameplay/miopan_remake_camera.h"\n\n'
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
        "void IngameWrkInit(int chapter_no"
    )
    patch_one(ing, [
        ("ing_as_core",
         '#include "../miopan/os/miopan_forecast.h"   /* PORT: MioPan_ForecastRun */\n',
         '#include "../miopan/os/miopan_forecast.h"   /* PORT: MioPan_ForecastRun */\n'
         "#include <stdlib.h>\n"
         '#include "event/prg/ev_main.h"\n'
         '#include "../sdk/libmc.h"\n'
         '#include "../system/mc/prg/mc.h"\n'
         '#include "../system/mc/prg/mc_set_data.h"\n'
         '#include "../miopan/gameplay/miopan_remake_camera.h"\n'),
        ("ing_as_defs",
         "void IngameWrkInit(int chapter_no",
         AUTOSAVE_CORE.split("void IngameWrkInit(int chapter_no")[0].split(
             '#include "../miopan/gameplay/miopan_remake_camera.h"\n\n'
         )[1] + "void IngameWrkInit(int chapter_no"),
        ("ing_as_reset",
         "void init_Story_Main(void)\n{",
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
# 3. miopan_ue5_pipeline.cpp: Keep puddle_ssr OFF by default for SD450/SD685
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