// FILE: /home/zero_rom/zero2np/src/ingame/plyr/player.c
// Full rewrite with MioPan Remake Camera integration (decoupled yaw, back-pedal/turn,
// flashlight follow, finder inheritance, and shutter recoil).

#include "player.h"

#include "plyr_mdl.h"
#include "../enemy/enemy.h"
#include "../enemy/fene_entry.h"
#include "../../common/utility.h"
#include "../../common/utility2.h"
#include "../../common/variable.h"
#include "../../graphics/graph3d/g3ddbg.h"
#include "../../graphics/graphics.h"
#include "../../graphics/graph2d/g2d_draw.h"
#include "../../graphics/graph2d/fade.h"
#include "../../graphics/obj_draw_ctrl.h"
#include "../../ingame/event/prg/ev_open.h"
#include "../../graphics/graph3d/gra3dConst.h"
#include "../../graphics/effect/effect_sub.h"
#include "../../graphics/effect/effect_ene.h"
#include "../../graphics/effect/effect_scr.h"
#include "../../graphics/effect/effect_obj.h"
#include "../photo/photo_dat.h"
#include "../photo/photo.h"
#include "../enemy/fly_ctrl.h"
#include "../enemy/enemy_dat.h"
#include "../mission.h"
#include "../menu/play_data.h"
#include "../item/prg/soul_list.h"
#include "../item/dat/item_dat.h"
#include "../../graphics/motion/accessory.h"
#include "../../graphics/motion/motion.h"
#include "../../ingame/item/prg/item.h"
#include "../../ingame/map/MapFog.h"
#include "../../ingame/map/MapHit.h"
#include "../../ingame/map/MhCtl.h"
#include "../../ingame/map/map_hit_check.h"
#include "../../ingame/map/map_rectangle.h"
#include "../../ingame/menu/plyr_room_info.h"
#include "../../ingame/movie_room_menu/prg/movie_projecter.h"
#include "../../ingame/event/prg/ev_macro.h"
#include "../../ingame/camera/map_camera.h"
#include "../../ingame/camera/finder_camera.h"
#include "../../ingame/camera/first_person_camera.h"
#include "../../ingame/camera/third_person_camera.h"
#include "../../miopan/gameplay/miopan_remake_camera.h"
#include "../../ingame/photo/finder_dpad.h"
#include "../../ingame/photo/finder_mouse.h"
#include "../../ingame/photo/m_plyr_camera.h"
#include "../../miopan/io/miopan_input.h"
#include "../../miopan/os/miopan_step.h"
#include "../../ingame/photo/finder.h"
#include "../../ingame/ingame.h"
#include "../../ingame/ingame_effect.h"
#include "sister.h"
#include "sis_mdl.h"
#include "../../system/pad/pad.h"
#include "unit_ctl.h"
#include "../../graphics/graph3d/gra3d.h"
#include "../../system/os/system.h"

#include <float.h>
#include <libvu0.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include "../../graphics/graph3d/g3dxVu0.h"
#include "../../miopan/os/miopan_forecast.h"
#include "../../miopan/os/miopan_redraw.h"

static void FinderModeEndJob(void);
static void PlayerTakePictJob(int iDmg, int bWithLenz);

static PLAYERFLASHLIGHTTYPE s_FlashlightType;
static char look_at_pre_kaidan_flg;
static int  finder_off_lock_timer_cnt;
static int  gbLenzShot;
static int  iBusterCountThisTime;

static const float aDmgRateByDifficulty[4] = { 1.5f, 1.0f, 0.8f, 0.5f };
static const float combo_point_mag[3]      = { 1.3f, 3.5f, 4.5f };
static const float combo_sb_point_mag[3]   = { 1.0f, 1.0f, 1.0f };

static u_short cam_cng_tm;
PLCMN_WRK *pl_sta[2] = { &plyr_wrk.cmn_wrk, &sis_wrk.cmn_wrk };
CPLYR_SND_BUF_PLAY mio_deadly_player;

int GetPlyrAreaNo(void)    { return plyr_wrk.cmn_wrk.pr_info.area_no; }
int GetPlyrOldAreaNo(void) { return plyr_wrk.cmn_wrk.pr_info.area_old; }
int GetPlyrRoomID(void)    { return plyr_wrk.cmn_wrk.pr_info.room_id; }

void SetPlyrAreaNo(int area_no)
{
    if (MioPan_Forecasting() == 0)
    {
        CFEneEntry::AreaChange(&fene_entry, area_no, plyr_wrk.cmn_wrk.pr_info.area_no);
    }
    plyr_wrk.cmn_wrk.pr_info.area_no = (u_char)area_no;
    PlyrFlashlight(1);
}

int   GetPlyrFloor(void)              { return plyr_wrk.cmn_wrk.floor; }
int   GetPlyrEquipmentFilmType(void)  { return m_plyr_camera.camera_film.mFilmType; }
float PlayerGetNowHPPercentage(void)  { return (float)plyr_wrk.cmn_wrk.st.hp / (float)plyr_wrk.cmn_wrk.st.hpmax; }
float PlayerGetNowMPPercentage(void)  { return (float)plyr_wrk.cmn_wrk.st.sp / (float)plyr_wrk.cmn_wrk.st.spmax; }
int   InFinderMode(void)              { return ((u_char)(plyr_wrk.cmn_wrk.mode - 5) < 3); }
int   InDamageState(void)             { return ((u_char)(plyr_wrk.cmn_wrk.mode - 1) < 4); }
int   IsPlayerInBattle(void)          { return ((plyr_wrk.cmn_wrk.st.sta & 0x20) != 0); }
int   PlayerModeIsFinder(void)        { return plyr_wrk.cmn_wrk.mode == 6; }

int PlyrOutsideCheck(void)
{
    int ret = 1;
    if (plyr_wrk.cmn_wrk.pr_info.area_no > 12)
    {
        ret = 0;
        if (plyr_wrk.cmn_wrk.pr_info.area_no == 65)
        {
            ret = 1;
        }
    }
    return ret;
}

void playerSetFlashlightType(PLAYERFLASHLIGHTTYPE pft)
{
    G3DASSERT(s_FlashlightType < NUM_PLAYERFLASHLIGHTTYPE, "");
    s_FlashlightType = pft;
}

PLAYERFLASHLIGHTTYPE playerGetFlashlightType(void)
{
    G3DASSERT(s_FlashlightType < NUM_PLAYERFLASHLIGHTTYPE, "");
    return s_FlashlightType;
}

void SetPlyrAnime(u_char anime_no, u_char frame)
{
    if (anime_no == 0 && plyr_wrk.anime_no == 0) { return; }
    plyr_wrk.cmn_wrk.st.sta &= ~0x2000;
    SetPlyrNeckFlg(CheckPlayerNeckSW(anime_no));
    plyr_wrk.anime_no = anime_no;
    ReqPlayerAnime(frame);
}

void SetPlayerFloor(int floor) { plyr_wrk.cmn_wrk.floor = (short)floor; }

void SetPlyrRoomID(int room_id)
{
    plyr_wrk.cmn_wrk.pr_info.room_id = (u_char)room_id;
    if (MioPan_Forecasting() != 0) { return; }
    if (IsPlayerInBattle() == 0 && movie_projecterIsReq() != 0) { movie_projecterPlay(); }
    else { movie_projecterStop(); }
}

void PlayerChangeMode(int iMode)
{
    int bBack = InFinderMode();
    printf("Plyr Mode Transfer From %d To ", plyr_wrk.cmn_wrk.mode);
    plyr_wrk.cmn_wrk.mode = (u_char)iMode;
    printf("%d\n", iMode & 0xff);
    if (InFinderMode() == 0 && bBack != 0) { FinderModeEndJob(); }
}

void ReqPlyrDead(int mode)
{
    SendIngameGameOverPre(1);
    plyr_wrk.cmn_wrk.mode = 9;
    plyr_wrk.modedead     = (u_char)mode;
}

void PlyrMepachiCtrl(void)
{
    static int no = GetRandValI(200);
    if (IsPlayerMimParts(5) == 0 && --no == -1)
    {
        ReqPlayerMim(5, 0);
        no = GetRandValI(200);
    }
}

static void PlyrAttractSisMain(void)
{
    float dist = GetDist_Sister2Player();
    LOOK_AT_PARAM param;
    static int rand_sec = GetRandValI(4) * 30 + 120;

    if (IsSisterTurn() != 0)
    {
        param.eye_spd   = 0.79999995f;
        param.head_spd  = 0.19999999f;
        param.chest_spd = 0.099999994f;
    }
    else
    {
        param.eye_spd   = 0.12f;
        param.head_spd  = 0.06f;
        param.chest_spd = 0.03f;
    }

    sceVu0CopyVector(param.pos, plyr_wrk.cmn_wrk.headpos);

    if (5000.0f < dist)      { SisNeckRegisterTarget(&param, LTP_MAYU_MIO_FAR, FLT_MAX); }
    else if (dist < 750.0)   { SisNeckRegisterTarget(&param, LTP_MAYU_MIO_NEAR, FLT_MAX); }
    else if (rand_sec-- >= 0){ SisNeckRegisterTarget(&param, LTP_MAYU_MIO_MIDDLE, FLT_MAX); }
    else if (rand_sec < -900){ rand_sec = GetRandValI(4) * 30 + 120; }
}

int InFinderFrameSub(float *pos, float *p_dist, float sight_range, float limit_dist)
{
    float tx = 0.0f, ty = 0.0f;
    int ret = (OutSightChk(pos, gra3dGetCamera()->matCoord[3],
                           plyr_wrk.cmn_wrk.mbox.rot[1], sight_range, limit_dist) == 0 &&
               FrameInsideChk(pos, &tx, &ty) != 0) ? 1 : 0;
    *p_dist = GetDist((float)plyr_wrk.fp[0] - tx, (float)plyr_wrk.fp[1] - ty);
    return ret;
}

void PlyrRoomCheck(void)
{
    if (plyr_wrk.cmn_wrk.pr_info.camera_no_old != plyr_wrk.cmn_wrk.pr_info.camera_no)
    {
        cam_cng_tm = (GetPALMode() != 0) ? 16 : 20;
        if (plyr_wrk.cmn_wrk.pr_info.area_no != plyr_wrk.cmn_wrk.pr_info.area_old)
        {
            plyr_wrk.cmn_wrk.st.mvsta |= 0x200;
        }
    }
    plyr_wrk.cmn_wrk.pr_info.camera_no_old = plyr_wrk.cmn_wrk.pr_info.camera_no;
    plyr_wrk.cmn_wrk.pr_info.camera_no     = (u_char)MrecIsCameraChange();
    plyr_wrk.cmn_wrk.pr_info.area_old      = plyr_wrk.cmn_wrk.pr_info.area_no;
}

float GetNearestDistFromPlyrToEnemy(void)
{
    float ll = 99999.0f;
    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        if (IsAliveEnemy(i) != 0)
        {
            float l = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mbox.pos);
            if (l < ll) { ll = l; }
        }
    }
    return ll;
}

static const int door_ani_tbl[16][2] = {
    { 30, 31 }, { 26, 27 }, { 28, 29 }, { 24, 25 },
    { 38, 39 }, { 36, 37 }, { 38, 39 }, { 36, 37 },
    { 32, 33 }, { 34, 35 }, { 40, 41 }, { 40, 41 },
    { 42, 43 }, { 42, 43 }, { 44, 45 }, { 46, 47 }
};

static int door_anime_no;

int DoorMotionIsEnd(void) { return CheckPlyrAnimeEnd(door_anime_no); }

void ReqPlyrDoorMotion(int door_type, int phase)
{
    int anime_no = (door_type < 16) ? door_ani_tbl[door_type][phase] : -1;
    if (anime_no < 1) { printf("ERR! NO PLAYER_ANIM[%d]\n", door_type); return; }
    SetPlyrAnime((u_char)anime_no, 10);
    door_anime_no = anime_no;
    PlayerChangeMode(8);
    if (phase == 0)
    {
        EnemyAnimLock();
        plyr_wrk.cmn_wrk.st.sta |= 0x8;
        ClearPlyrMoveStatus();
    }
    else if (phase == 1)
    {
        plyr_wrk.cmn_wrk.st.sta |= 0x10;
    }
}

int PlyrOpenDoor(void)
{
    if (plyr_wrk.cmn_wrk.mode == 8 && DoorMotionIsEnd() != 0 && (plyr_wrk.cmn_wrk.st.sta & 0x10) != 0)
    {
        plyr_wrk.cmn_wrk.st.sta &= ~0x2018;
        PlayerChangeMode(0);
        plyr_wrk.door_flg = 1;
        EnemyAnimUnlock();
        MapHitDeleteDoorFlg(1);
        SetPlayerHitRadius(150.0f);
        return 1;
    }
    return 0;
}

void   ClearPlyrDoorFlg(void)   { plyr_wrk.door_flg = 0; }
u_char GetPlyrDoorFlg(void)     { return plyr_wrk.door_flg; }
int    GetPlyrDoorMoveFlg(void) { return (DoorMotionIsEnd() == 0 || (plyr_wrk.cmn_wrk.st.sta & 8) == 0) ? 1 : 0; }

void MovePlyrStairs(void)
{
    float fw, rotw;
    if (MrecGetStaInfo(&rotw, plyr_wrk.cmn_wrk.floor, plyr_wrk.cmn_wrk.mbox.pos) < 1)
    {
        if ((plyr_wrk.cmn_wrk.st.mvsta & 0xf0) != 0) { plyr_wrk.cmn_wrk.st.mvsta &= ~0xf0; }
        return;
    }
    fw = rotw - plyr_wrk.cmn_wrk.mbox.rot[1];
    RotLimitChk(&fw);
    fw = (fw * 180.0f) / 3.1415925f;

    if (fw > -65.0f && fw < 65.0f)
    {
        if ((plyr_wrk.cmn_wrk.st.mvsta & 1) != 0)      { plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta | 0x40) & ~0x10; }
        else if ((plyr_wrk.cmn_wrk.st.mvsta & 2) != 0) { plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta | 0x10) & ~0x40; }
        else                                           { plyr_wrk.cmn_wrk.st.mvsta &= ~0xf0; }
        return;
    }
    if ((fw >= -180.0f && fw < -115.0f) || (fw > 115.0f && fw <= 180.0f))
    {
        if ((plyr_wrk.cmn_wrk.st.mvsta & 1) != 0)      { plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta | 0x80) & ~0x20; }
        else if ((plyr_wrk.cmn_wrk.st.mvsta & 2) != 0) { plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta | 0x20) & ~0x80; }
        else                                           { plyr_wrk.cmn_wrk.st.mvsta &= ~0xf0; }
        return;
    }
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0xf0) != 0) { plyr_wrk.cmn_wrk.st.mvsta &= ~0xf0; }
}

int CheckPlyrAnimeEnd(int anime_no)
{
    if ((plyr_wrk.cmn_wrk.st.sta & 0x2000) != 0) { return 1; }
    if (anime_no != (int)plyr_wrk.anime_no)      { return 1; }
    return 0;
}

void PlyrCondCheck(void)
{
    if ((u_short)(plyr_wrk.cmn_wrk.st.hp - 1) < 1200 && GetSynchroModeFlg() != 1)
    {
        if (mio_deadly_player.play_id == CSND_BUF_PLAY_NO_ID)
        {
            mio_deadly_player.play_id = plyr_mdlBankPlay(3, 1, 1, 0, nullptr, 0x3200, 0x1000);
        }
    }
    else if (mio_deadly_player.play_id != CSND_BUF_PLAY_NO_ID)
    {
        SndBufFadeStop(mio_deadly_player.play_id, 10);
        mio_deadly_player.play_id = CSND_BUF_PLAY_NO_ID;
    }

    plyr_wrk.cmn_wrk.st.sta_old = plyr_wrk.cmn_wrk.st.sta;
    if (plyr_wrk.cmn_wrk.st.cond_tm != 0) { plyr_wrk.cmn_wrk.st.cond_tm--; }

    if (plyr_wrk.cmn_wrk.st.cond == 1)
    {
        VibrateRequest2(0, 0xff);
        if (plyr_wrk.cmn_wrk.st.cond_tm != 0 && LeverGachaChk() != 0) { plyr_wrk.cmn_wrk.st.cond_tm--; }
    }
    else if (plyr_wrk.cmn_wrk.st.cond == 2)
    {
        if (plyr_wrk.cmn_wrk.st.cond_old != 2) { MapFogStartFogEv(4, 4, 4, 500, 0x226, 10, 0xff); }
        if ((u_char)(plyr_wrk.cmn_wrk.mode - 1) < 4) { plyr_wrk.cmn_wrk.st.cond_tm = 0; }
        if (plyr_wrk.cmn_wrk.st.cond_tm == 0) { MapFogEndFogEv(30); }
    }

    plyr_wrk.cmn_wrk.st.cond_old = plyr_wrk.cmn_wrk.st.cond;
    if (plyr_wrk.cmn_wrk.st.cond_tm == 0) { plyr_wrk.cmn_wrk.st.cond = 0; }
    if (plyr_wrk.shutter_tm != 0)         { plyr_wrk.shutter_tm--; }
}

void PlyrSEStop(void)
{
    if ((u_short)(plyr_wrk.cmn_wrk.st.hp - 1) < 1200 && mio_deadly_player.play_id != CSND_BUF_PLAY_NO_ID)
    {
        SndBufFadeStop(mio_deadly_player.play_id, 10);
        mio_deadly_player.play_id = CSND_BUF_PLAY_NO_ID;
    }
}

void RTSpiritsDownModeOn(int time) { m_plyr_camera.filament.rt_ev_wrk.sptime = time; m_plyr_camera.filament.rt_ev_wrk.sptype = 1; }
void RTSpiritsDownModeOff(void)    { m_plyr_camera.filament.rt_ev_wrk.sptype = 0; }

void ReqPlyrHPSPdownP(PLCMN_WRK *cmn, u_short per) { if (debug_var.muteki == 0) { cmn->st.rhspdmg += (u_short)((per * cmn->st.spmax) / 100); } }
void ReqPlyrHPdownP(PLCMN_WRK *cmn, u_short per)   { if (debug_var.muteki == 0) { cmn->st.rhpdmg  += (u_short)((per * cmn->st.hpmax) / 100); } }
void ReqPlyrSPdownP(PLCMN_WRK *cmn, u_short per)   { if (debug_var.muteki == 0) { cmn->st.rspdmg  += (u_short)((per * cmn->st.spmax) / 100); } }
void ReqPlyrHPSPdown(PLCMN_WRK *cmn, u_short deg)  { if (debug_var.muteki == 0) { cmn->st.rhspdmg += deg; } }
void ReqPlyrHPdown(PLCMN_WRK *cmn, u_short deg)    { if (debug_var.muteki == 0) { cmn->st.rhpdmg  += deg; } }
void ReqPlyrSPdown(PLCMN_WRK *cmn, u_short deg)    { if (debug_var.muteki == 0) { cmn->st.rspdmg  += deg; } }

u_char PlyrAvoidCheck(void)
{
    plyr_wrk.avoid_tm++;
    if (plyr_wrk.avoid_tm >= plyr_wrk.avoid_st &&
        plyr_wrk.avoid_tm < (u_short)(plyr_wrk.avoid_st + plyr_wrk.avoid_sp) &&
        (*paddat[13] == 1 || *paddat[14] == 1))
    {
        plyr_wrk.avoid_flg++;
    }
    return (plyr_wrk.avoid_tm >= (u_short)(plyr_wrk.avoid_st + plyr_wrk.avoid_sp));
}

u_char LeverGachaChk(void)
{
    static u_char lever_dir_old;
    u_char result = 0;
    if (PlyrLeverInputChk() == 2 && lever_dir_old != pad[0].an_dir[0])
    {
        lever_dir_old = pad[0].an_dir[0];
        result = 1;
    }
    return result;
}

void SetPlyrFinderIn(void)
{
    float  tv[4], dist[2];
    u_char trgt = 0xff, n = 0, i;

    if (InFinderMode() != 0) { return; }

    PlayerChangeMode(5);
    SetPlyrNeckFlg(0);
    plyr_wrk.frot_x = 0.0f;

    if (FirstPersonViewActive() != 0)
    {
        plyr_wrk.frot_x = FirstPersonGetPitch();
    }
    if (ThirdPersonViewActive() != 0)
    {
        plyr_wrk.cmn_wrk.mbox.rot[1] = ThirdPersonGetYaw();
        plyr_wrk.frot_x              = ThirdPersonGetPitch();
    }
    if (MioPan_RemakeCamViewActive() != 0)
    {
        plyr_wrk.cmn_wrk.mbox.rot[1] = MioPan_RemakeCamGetYaw();
        plyr_wrk.frot_x              = MioPan_RemakeCamGetPitch();
    }

    plyr_wrk.fp[0] = 320;
    plyr_wrk.fp[1] = 224;
    plyr_wrk.finder_tm = 0;
    SetPlyrAnime(0x30, 0);
    plyr_wrk.no_photo_tm = 8;
    dist[1] = 0.0f;

    for (i = 0; i < ENE_WRK_MAX; i++)
    {
        if (ene_wrk[i].status != ENE_STATUS_ACT)      { continue; }
        if (ene_wrk[i].st.hp == 0)                    { continue; }
        if ((ene_wrk[i].st.sta & 0x1000100) != 0x100) { continue; }
        if (ene_wrk[i].tr_rate == 0)                  { continue; }
        if ((ene_wrk[i].attr & 0x40) != 0)            { continue; }

        n++;
        float d = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mbox.pos);
        if (d <= 2500.0f)
        {
            dist[0] = d;
            if (dist[1] == 0.0f || d < dist[1]) { dist[1] = d; trgt = i; }
        }
    }

    if (trgt != 0xff && n == 1)
    {
        g3dxVu0CopyVector(tv, plyr_wrk.cmn_wrk.mbox.pos);
        tv[1] += -709.0f;
        GetTrgtRot(tv, ene_wrk[trgt].mpos.p0, plyr_wrk.cmn_wrk.mbox.rspd, 3);
        plyr_wrk.cmn_wrk.mbox.rspd[1] -= plyr_wrk.cmn_wrk.mbox.rot[1];
        RotLimitChk(&plyr_wrk.cmn_wrk.mbox.rspd[1]);
        plyr_wrk.frot_x = plyr_wrk.cmn_wrk.mbox.rspd[0];
        plyr_wrk.cmn_wrk.mbox.rspd[0] = 0.0f;
    }
    else
    {
        _ClearVector(plyr_wrk.cmn_wrk.mbox.rspd);
    }

    for (i = 0; i < ENE_WRK_MAX; i++) { IsActEnemy(i); }
    ReqFinderCamera();
}

void SetPlyrFinder(void)     { PlayerChangeMode(6); PlayerDrawLock(); ReqFinderFadeIn(); }
void SetPlyrFinderEnd(void)  { if (plyr_wrk.finder_tm == 0) { plyr_wrk.finder_tm = 2; } }
void SetPlyrFinderEnd1(void) { SetPlyrAnime(0x31, 0); }

void SetPlyrFinderEnd2(void)
{
    PlayerChangeMode(7);
    PlayerDrawUnlock();
    ReqFinderFadeOut();
    SetPlyrNeckFlg(1);
    for (u_char i = 0; i < ENE_WRK_MAX; i++) { IsActEnemy(i); }
}

void SetPlyrFinderQEnd(void)
{
    if ((u_char)(plyr_wrk.cmn_wrk.mode - 5) < 2)
    {
        if (plyr_wrk.cmn_wrk.mode == 6) { PlayerDrawUnlock(); }
        ReqFinderFadeOut();
        FinderDispInit();
        PlayerChangeMode(0);
    }
}

void PlyrFinderIn(void)
{
    plyr_wrk.preShutterChanceState = SHUTTER_CHANCE_NONE;
    plyr_wrk.nowShutterChanceState = SHUTTER_CHANCE_NONE;
    finder_off_lock_timer_cnt      = 0;
    plyr_wrk.finder_tm++;
    if (plyr_wrk.finder_tm > 10)
    {
        ReqFinderInOverRap(8);
        SetPlyrFinder();
        plyr_wrk.finder_tm = 0;
    }
    PlyrMotionMovement();
}

void PlyrFinderEnd(void)
{
    if (CheckPlyrAnimeEnd(0x31) != 0) { PlayerChangeMode(0); }
    PlyrMotionMovement();
}

static void ShutterChanceChangeJob(void)
{
    int bZoomIn = 0;
    if (plyr_wrk.nowShutterChanceState != SHUTTER_CHANCE_NONE)
    {
        bZoomIn = (CPhotoCharger::IsReady(&m_plyr_camera.charger) != 0);
    }
    if (bZoomIn) { CNPlyrCamera::ReqZoomIn(&m_plyr_camera); }
    else if (plyr_wrk.preShutterChanceState != SHUTTER_CHANCE_NONE &&
             plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_NONE)
    {
        CNPlyrCamera::ReqZoomOut(&m_plyr_camera);
    }

    if (IsInCombo() != 0)
    {
        if (plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_NONE) { CSPChance::Set(&m_plyr_camera.sp, 0); }
    }
    else if (plyr_wrk.nowShutterChanceState != SHUTTER_CHANCE_SP)
    {
        CSPChance::Set(&m_plyr_camera.sp, 0);
    }

    if (plyr_wrk.preShutterChanceState != plyr_wrk.nowShutterChanceState &&
        (plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_SP ||
         (plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_NORMAL && IsInCombo() != 0)))
    {
        CSPChance::Set(&m_plyr_camera.sp, 1);
    }
}

static void FinderModeEndJob(void)
{
    CNPlyrCamera::ReqZoomOut(&m_plyr_camera);
    CSPChance::Set(&m_plyr_camera.sp, 0);
    CNEquipTrayWrk::End(&m_plyr_camera.eq_tray);
    _ClearVector(plyr_wrk.cmn_wrk.mbox.rspd);
    plyr_wrk.cmn_wrk.st.sta &= ~0x40000;
}

void GetPlayerPos(float *pos)                 { g3dxVu0CopyVector(pos, plyr_wrk.cmn_wrk.mbox.pos); }
void GetPlayerFinderPos(float *fx, float *fy) { *fx = (float)plyr_wrk.fp[0]; *fy = (float)plyr_wrk.fp[1]; }

void SetPlayerPos(float *pos)
{
    float vw[4];
    sceVu0SubVector(vw, pos, plyr_wrk.cmn_wrk.mbox.pos);
    sceVu0AddVector(plyr_wrk.cmn_wrk.headpos, plyr_wrk.cmn_wrk.headpos, vw);
    g3dxVu0CopyVector(plyr_wrk.cmn_wrk.mbox.pos, pos);
}

void SetPlayerRot(float *rot)      { g3dxVu0CopyVector(plyr_wrk.cmn_wrk.mbox.rot, rot); }
void SetPlayerHitRadius(float fLen){ plyr_wrk.hit_rad = fLen; }
void ClearPlyrMoveStatus(void)     { plyr_wrk.cmn_wrk.mbox.rspd[1] = 0.0f; plyr_wrk.cmn_wrk.st.mvsta &= ~0x1800; }
int  IsFinderLocked(void)          { return (plyr_wrk.finder_lock_cnt != 0); }

int PlayerFinderLock(void)
{
    m_plyr_camera.filament.DrawLock();
    plyr_wrk.finder_lock_cnt++;
    return (InFinderMode() != 0) ? -1 : 0;
}

void PlayerFinderUnlock(void)
{
    plyr_wrk.finder_lock_cnt--;
    m_plyr_camera.filament.DrawUnlock();
    if (plyr_wrk.finder_lock_cnt < 0) { PRINT_ASSERT("finder_lock_cnt is under 0"); }
}

void PlayerShutterLock(void)   { plyr_wrk.shutter_lock_cnt++; }
void PlayerShutterUnlock(void) { plyr_wrk.shutter_lock_cnt--; }
void PlayerMoveLock(void)      { plyr_wrk.move_lock_cnt++; }
void PlayerMoveUnlock(void)    { plyr_wrk.move_lock_cnt--; }
void PlayerActionLock(void)    { plyr_wrk.action_lock_cnt++; }
void PlayerActionUnlock(void)  { plyr_wrk.action_lock_cnt--; }
void PlayerRunLock(void)       { plyr_wrk.run_lock_cnt++; }
void PlayerRunUnlock(void)     { plyr_wrk.run_lock_cnt--; }
void PlayerCurseLock(void)     { plyr_wrk.ane_curse_lock++; }
void PlayerCurseUnlock(void)   { plyr_wrk.ane_curse_lock--; }
void PlayerLock(void)          { PlayerMoveLock(); PlayerActionLock(); PlayerFinderLock(); }
void PlayerUnlock(void)        { PlayerMoveUnlock(); PlayerActionUnlock(); PlayerFinderUnlock(); }
void SetSave_PlyrWrk(MC_SAVE_DATA *data) { data->addr = (u_char *)&plyr_wrk; data->size = sizeof(plyr_wrk); }

void PlyrSpotMoveCtrl(void)
{
    float rv[4], r, rcng_adj;
    if (plyr_wrk.cmn_wrk.st.cond == 1 || plyr_wrk.cmn_wrk.st.cond == 3) { return; }

    r = 0.0f;
    rcng_adj = 0.034906581f;
    if ((u_char)(pad[0].analog[1] + 0xd0) > 0xa0)
    {
        float t = -(((float)(int)(pad[0].analog[1] - 0x80) * 1.5707962f) / 127.0f);
        rcng_adj = 0.104719743f;
        r = (t > 0.69813162f) ? 0.69813162f : ((t < -0.34906581f) ? -0.34906581f : t);
    }
    if (plyr_wrk.spot_rot[0] < r) { float n = plyr_wrk.spot_rot[0] + rcng_adj; plyr_wrk.spot_rot[0] = (n < r) ? n : r; }
    else                          { float n = plyr_wrk.spot_rot[0] - rcng_adj; plyr_wrk.spot_rot[0] = (r < n) ? n : r; }

    r = 0.0f;
    rcng_adj = 0.034906581f;
    if ((u_char)(pad[0].analog[0] + 0xd0) > 0xa0)
    {
        float t = ((float)(int)(pad[0].analog[0] - 0x80) * 1.5707962f) / 127.0f;
        r = (t > 0.52359873f) ? 0.52359873f : ((t < -0.52359873f) ? -0.52359873f : t);
        rcng_adj = 0.104719743f;
        GetTrgtRot(plyr_wrk.cmn_wrk.mbox.pos, gra3dGetCamera()->matCoord[3], rv, 2);
        rv[1] -= plyr_wrk.cmn_wrk.mbox.rot[1];
        RotLimitChk(&rv[1]);
    }
    if (plyr_wrk.spot_rot[1] < r) { float n = plyr_wrk.spot_rot[1] + rcng_adj; plyr_wrk.spot_rot[1] = (n < r) ? n : r; }
    else                          { float n = plyr_wrk.spot_rot[1] - rcng_adj; plyr_wrk.spot_rot[1] = (r < n) ? n : r; }
}

static float PlyrSpotEase(float now, float to)
{
    const float pace = 0.104719743f;
    if (now + pace < to) { return now + pace; }
    return (to < now - pace) ? now - pace : to;
}

static void PlyrSpotFollowView(void)
{
    const int remake = (MioPan_RemakeCamViewActive() != 0);
    float pitch = remake ? MioPan_RemakeCamGetPitch() : ThirdPersonGetPitch();
    float yaw   = (remake ? MioPan_RemakeCamGetYaw() : ThirdPersonGetYaw()) - plyr_wrk.cmn_wrk.mbox.rot[1];

    if (plyr_wrk.cmn_wrk.st.cond == 1 || plyr_wrk.cmn_wrk.st.cond == 3) { return; }

    RotLimitChk(&yaw);
    if (fabsf(yaw) > 1.5707961f) { yaw = 0.0f; pitch = 0.0f; }
    pitch = (pitch < -0.34906581f) ? -0.34906581f : ((pitch > 0.69813162f) ? 0.69813162f : pitch);
    yaw   = (yaw   < -0.52359873f) ? -0.52359873f : ((yaw   > 0.52359873f) ? 0.52359873f : yaw);

    plyr_wrk.spot_rot[0] = PlyrSpotEase(plyr_wrk.spot_rot[0], pitch);
    plyr_wrk.spot_rot[1] = PlyrSpotEase(plyr_wrk.spot_rot[1], yaw);
}

int FrameInsideChk(float *tv, float *tx, float *ty)
{
    GetCamI2DPos(tv, tx, ty);
    float minx = (float)plyr_wrk.fp[0] - (float)photo_frame_tbl[0][0] * 0.5f;
    float maxx = (float)plyr_wrk.fp[0] + (float)photo_frame_tbl[0][0] * 0.5f;
    float miny = (float)plyr_wrk.fp[1] - (float)photo_frame_tbl[0][1] * 0.5f;
    float maxy = (float)plyr_wrk.fp[1] + (float)photo_frame_tbl[0][1] * 0.5f;
    return (minx <= *tx && *tx <= maxx && miny <= *ty && *ty <= maxy) ? 1 : 0;
}

static void _SetFlashlightHand(int move_sw)
{
    float vref[4], mpos1[4], mpos2[4], wpos11[4], wpos21[4], wpos12[4], wpos22[4], wlm[4][4];
    float xrot, yrot, y, z, py, pz, rfy, rfz, range, intens, rfrange;
    static int old_out_info = -1;
    MIOPAN_POSED(old_out_info);

    int out_info = PlyrOutsideCheck();
    if (old_out_info != out_info)
    {
        if (out_info != 0)
        {
            debug_var.fl_py = -39.0f; debug_var.fl_pz = -204.0f; debug_var.fl_y = 90.0f; debug_var.fl_z = 200.0f;
            debug_var.fl_range = 1440.0f; debug_var.fl_intens = 0.53f; debug_var.fl2_range = 1520.0f;
        }
        else
        {
            debug_var.fl_py = -23.0f; debug_var.fl_pz = -130.0f; debug_var.fl_y = 65.0f; debug_var.fl_z = 200.0f;
            debug_var.fl_range = 3420.0f; debug_var.fl_intens = 0.73f; debug_var.fl2_range = 1000.0f;
        }
        debug_var.flrf_y = 82.0f; debug_var.flrf_z = 145.0f; debug_var.flrf_range = 240.0f;
    }
    old_out_info = out_info;

    py = debug_var.fl_py; pz = debug_var.fl_pz; y = debug_var.fl_y; z = debug_var.fl_z;
    range = debug_var.fl_range * plyr_wrk.fl_pow; intens = debug_var.fl_intens;
    rfy = debug_var.flrf_y; rfz = debug_var.flrf_z; rfrange = debug_var.flrf_range * plyr_wrk.fl_pow;

    if (debug_var.fl_sw == 0 && (plyr_wrk.cmn_wrk.st.sta & 0x8000) == 0)
    {
        plyr_wrk.fl.Type = G3DLIGHTTYPE_FORCE_DWORD;
        plyr_wrk.fl2.Type = G3DLIGHTTYPE_FORCE_DWORD;
        plyr_wrk.spot_rot[0] = 0.0f;
        plyr_wrk.spot_rot[1] = 0.0f;
        return;
    }

    if (move_sw != 0 && (u_char)(plyr_wrk.cmn_wrk.mode - 1) >= 4 &&
        plyr_wrk.cmn_wrk.mode != 8 && plyr_wrk.move_lock_cnt == 0 && FirstPersonViewActive() == 0)
    {
        if (ThirdPersonViewActive() != 0 || MioPan_RemakeCamViewActive() != 0) { PlyrSpotFollowView(); }
        else { PlyrSpotMoveCtrl(); }
    }

    if (plyr_wrk.cmn_wrk.mode == 6)
    {
        y = 42.0f; yrot = plyr_wrk.cmn_wrk.mbox.rot[1]; xrot = plyr_wrk.frot_x;
    }
    else if (FirstPersonViewActive() != 0)
    {
        plyr_wrk.spot_rot[0] = 0.0f; plyr_wrk.spot_rot[1] = 0.0f;
        yrot = plyr_wrk.cmn_wrk.mbox.rot[1]; xrot = FirstPersonGetPitch();
    }
    else
    {
        xrot = plyr_wrk.spot_rot[0];
        yrot = plyr_wrk.spot_rot[1] + plyr_wrk.cmn_wrk.mbox.rot[1];
        RotLimitChk(&yrot);
    }

    plyr_wrk.fl.Type = G3DLIGHT_SPOT;
    plyr_wrk.fl = gra3dGetLightRef(0x26);

    _SetVector(wpos11, 0.0f, 0.0f, z, 1.0f); _SetVector(wpos12, 0.0f, y, 0.0f, 1.0f);
    sceVu0UnitMatrix(wlm); sceVu0RotMatrixX(wlm, wlm, xrot); sceVu0RotMatrixY(wlm, wlm, yrot);
    sceVu0TransMatrix(wlm, wlm, wpos12); sceVu0ApplyMatrix(mpos1, wlm, wpos11);

    _SetVector(wpos21, 0.0f, 0.0f, pz, 1.0f); _SetVector(wpos22, 0.0f, py, 0.0f, 1.0f);
    sceVu0UnitMatrix(wlm); sceVu0RotMatrixX(wlm, wlm, xrot); sceVu0RotMatrixY(wlm, wlm, plyr_wrk.cmn_wrk.mbox.rot[1]);
    sceVu0TransMatrix(wlm, wlm, wpos22); sceVu0ApplyMatrix(mpos2, wlm, wpos21);

    sceVu0AddVector(mpos2, plyr_wrk.bwp, mpos2);
    mpos1[3] = 1.0f; mpos2[3] = 1.0f;
    if (debug_var.fl_line != 0) { sceVu0AddVector(wpos21, mpos2, mpos1); }

    g3dxVu0CopyVector(plyr_wrk.fl.vPosition, mpos2);
    sceVu0Normalize(plyr_wrk.fl.vDirection, mpos1);
    if (debug_var.fl_line != 0) { DrawLine(mpos2, 0xff, 0x80, 0x80, 0x80, wpos21, 0xff, 0x80, 0x80, 0x80); }

    plyr_wrk.fl2.Type = G3DLIGHTTYPE_FORCE_DWORD;
    plyr_wrk.fl.vDiffuse[0] = plyr_wrk.fl.vDiffuse[1] = plyr_wrk.fl.vDiffuse[2] = plyr_wrk.fl.vDiffuse[3] = 1.0f;
    plyr_wrk.fl.vSpecular[0] = plyr_wrk.fl.vSpecular[1] = plyr_wrk.fl.vSpecular[2] = plyr_wrk.fl.vSpecular[3] = 1.0f;
    gra3dSetLightIntens(&plyr_wrk.fl, intens);
    plyr_wrk.fl.fMinRange = range * 0.125f; plyr_wrk.fl.fMaxRange = range; plyr_wrk.fl.fFalloff = 1.0f;

    _SetVector(vref, 0.0f, rfy, rfz, 1.0f);
    sceVu0UnitMatrix(wlm); sceVu0RotMatrixX(wlm, wlm, xrot); sceVu0RotMatrixY(wlm, wlm, yrot);
    sceVu0TransMatrix(wlm, wlm, plyr_wrk.bwp); sceVu0ApplyMatrix(vref, wlm, vref);
    if (debug_var.fl_line != 0) { DrawCrossLine(vref); }

    g3dxVu0CopyVector(plyr_wrk.reflectionlight.vPosition, vref);
    g3dxVu0CopyVector(plyr_wrk.reflectionlight.vDiffuse, plyr_wrk.fl.vDiffuse);
    plyr_wrk.reflectionlight.Type = G3DLIGHT_POINT;
    plyr_wrk.reflectionlight.fMinRange = rfrange * 0.5f;
    plyr_wrk.reflectionlight.fMaxRange = rfrange;
}

static void _SetFlashlightStep(int move_sw)
{
    (void)move_sw;
    plyr_wrk.fl.Type = G3DLIGHT_POINT;
    plyr_wrk.fl2.Type = G3DLIGHTTYPE_FORCE_DWORD;
    plyr_wrk.reflectionlight.Type = G3DLIGHT_POINT;
    _ClearVector(plyr_wrk.fl.vDirection);
    _ClearVector(plyr_wrk.reflectionlight.vDirection);

    plyr_wrk.fl.vPosition[0] = plyr_wrk.cmn_wrk.mbox.pos[0];
    plyr_wrk.fl.vPosition[1] = plyr_wrk.cmn_wrk.mbox.pos[1] + debug_var.fYFlashlightStep;
    plyr_wrk.fl.vPosition[2] = plyr_wrk.cmn_wrk.mbox.pos[2];
    plyr_wrk.fl.vPosition[3] = 1.0f;

    plyr_wrk.fl.vDiffuse[0] = plyr_wrk.fl.vDiffuse[1] = plyr_wrk.fl.vDiffuse[2] = plyr_wrk.fl.vDiffuse[3] = 1.0f;
    plyr_wrk.fl.vSpecular[0] = plyr_wrk.fl.vSpecular[1] = plyr_wrk.fl.vSpecular[2] = plyr_wrk.fl.vSpecular[3] = 1.0f;

    float fRange = debug_var.fRangeFlashlightStep;
    gra3dSetLightIntens(&plyr_wrk.fl, debug_var.fl_intens);
    plyr_wrk.fl.fFalloff = 1.0f; plyr_wrk.fl.fMaxRange = fRange; plyr_wrk.fl.fMinRange = fRange * 0.5f;
    g3dxVu0CopyVector(plyr_wrk.reflectionlight.vPosition, plyr_wrk.fl.vPosition);
}

typedef void (*LPFUNC_SETFLASHLIGHT)(int move_sw);
void PlyrFlashlight(int move_sw)
{
    LPFUNC_SETFLASHLIGHT apFunc[2] = { _SetFlashlightHand, _SetFlashlightStep };
    G3DASSERT((int)s_FlashlightType < NUM_PLAYERFLASHLIGHTTYPE, "s_FlashlightType < NUM_PLAYERFLASHLIGHTTYPE");
    apFunc[s_FlashlightType](move_sw);
}

void PlyrVibCheck(void)
{
    static u_short mvib_time0, mvib_time1;
    static u_char  mvib_degree;
    ENE_WRK *ewp = (ENE_WRK *)0;
    float dist = 0.0f;
    u_char chk = 0, no = 0;

    for (u_char i = 0; i < ENE_WRK_MAX; i++)
    {
        if ((ene_wrk[i].attr & 0x80) != 0)       { continue; }
        if (ene_wrk[i].status != ENE_STATUS_ACT) { continue; }
        if (ene_wrk[i].st.hp == 0)               { continue; }
        if ((ene_wrk[i].st.sta & 0x1000000) != 0){ continue; }
        if ((ene_wrk[i].st.sta & 0x8000) != 0 && ene_wrk[i].target_n != 1) { continue; }

        float d = GetDistV2(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mbox.pos);
        if (dist == 0.0f || d < dist) { dist = d; no = i; chk = 1; ewp = &ene_wrk[i]; }
    }

    if (chk != 0 && dist >= 1.0f && dist <= 4000.0f)
    {
        if (mvib_time1 != 0)
        {
            if ((ewp->attr & 0x80) != 0) { goto out; }
            mvib_time1--;
            if (mvib_time1 == 0x11) { SystemBankPlay(13, 1, 1, 0, (SND_3D_SET *)0, 0x3200, 0x1000); }
            VibrateRequest2(0, mvib_degree);
        }
        else if (mvib_time0 != 0) { mvib_time0--; }
        else
        {
            float d = (dist > 3000.0f) ? 3000.0f : ((dist < 300.0f) ? 300.0f : dist);
            d -= 300.0f;
            mvib_time0  = (u_short)(int)((d * 90.0f) / 2700.0f);
            mvib_time1  = 0x12;
            mvib_degree = (u_char)~(u_char)(int)((d * 128.0f) / 2700.0f);
            plyr_wrk.cmn_wrk.st.sp_down_fl = 1;
            if (ene_wrk[no].type == 2) { mvib_degree >>= 1; }
        }
    }

out:
    PlyrVibCtrl(0);
    PlyrVibCtrlBig(0, 0);
}

void PlyrVibCtrl(u_char time)
{
    if (time != 0 && plyr_wrk.vib_time_sm < time) { plyr_wrk.vib_time_sm = time; }
    if (plyr_wrk.vib_time_sm != 0) { VibrateRequest1(0, 1); plyr_wrk.vib_time_sm--; }
}

void PlyrVibCtrlBig(u_char pow, u_char time)
{
    static u_char mpow;
    if (MioPan_Forecasting() != 0) { return; }
    if (time != 0 && plyr_wrk.vib_time_bg < time) { plyr_wrk.vib_time_bg = time; mpow = pow; }
    if (plyr_wrk.vib_time_bg != 0) { VibrateRequest2(0, mpow); plyr_wrk.vib_time_bg--; }
}

void PlyrBattleCheck(void)
{
    plyr_wrk.cmn_wrk.st.sta &= ~0x60;
    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        if (IsActEnemy(i) != 0 && ene_wrk[i].type != 2)      { plyr_wrk.cmn_wrk.st.sta |= 0x20; }
        else if (IsActEnemy(i) != 0 && ene_wrk[i].type == 2) { plyr_wrk.cmn_wrk.st.sta |= 0x40; }
    }
}

void NearEneInfo(PLCMN_WRK *cmn)
{
    float dist[2] = { 0.0f, 99999.0f };
    u_char no = 0xff;
    for (u_char i = 0; i < ENE_WRK_MAX; i++)
    {
        if (ene_wrk[i].type < 2 && ene_wrk[i].status == ENE_STATUS_ACT &&
            ene_wrk[i].st.hp != 0 && (ene_wrk[i].st.sta & 0x1000000) == 0)
        {
            float d = GetDistV(cmn->mbox.pos, ene_wrk[i].mbox.pos);
            if (d < dist[1]) { dist[1] = d; no = i; }
            dist[0] = d;
        }
    }
    cmn->near_ene_dist_old = cmn->near_ene_dist;
    cmn->near_ene_no       = no;
    cmn->near_ene_dist     = dist[1];
}

static void playerSetSearchEne(int iEneWrkNo)
{
    float tv[4];
    plyr_wrk.cmn_wrk.st.sta |= 0x40000;
    g3dxVu0CopyVector(tv, plyr_wrk.cmn_wrk.mbox.pos);
    tv[1] += -709.0f;
    GetTrgtRot(tv, ene_wrk[iEneWrkNo].mpos.p0, plyr_wrk.cmn_wrk.mbox.rspd, 3);
    plyr_wrk.cmn_wrk.mbox.rspd[0] -= plyr_wrk.frot_x;
    RotLimitChk(&plyr_wrk.cmn_wrk.mbox.rspd[0]);
    plyr_wrk.cmn_wrk.mbox.rspd[1] -= plyr_wrk.cmn_wrk.mbox.rot[1];
    RotLimitChk(&plyr_wrk.cmn_wrk.mbox.rspd[1]);
    plyr_wrk.cmn_wrk.mbox.rspd[0] = (plyr_wrk.cmn_wrk.mbox.rspd[0] * 2.0f) / 100.0f;
    plyr_wrk.cmn_wrk.mbox.rspd[1] = (plyr_wrk.cmn_wrk.mbox.rspd[1] * 2.0f) / 100.0f;
    g3dxVu0CopyVector(plyr_wrk.cmn_wrk.mbox.trot, plyr_wrk.cmn_wrk.mbox.rot);
    plyr_wrk.cmn_wrk.mbox.trot[0] = plyr_wrk.frot_x;
    plyr_wrk.cmn_wrk.mbox.mloop   = 0.0f;
}

void ReqCamTraceNearEne(void *ew)
{
    float dist[2];
    u_char trgt = 0xff;
    if (ew != (void *)0) { trgt = ((ENE_WRK *)ew)->alg.idx; }
    else
    {
        dist[1] = 0.0f;
        for (u_char i = 0; i < ENE_WRK_MAX; i++)
        {
            if (ene_wrk[i].status != ENE_STATUS_ACT || ene_wrk[i].st.hp == 0 ||
                (ene_wrk[i].st.sta & 0x1000000) != 0 || ene_wrk[i].tr_rate == 0) { continue; }
            float d = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mbox.pos);
            if (d <= 5000.0f && (dist[1] == 0.0f || d < dist[1])) { dist[1] = d; trgt = i; }
        }
        if (trgt == 0xff)
        {
            dist[1] = 0.0f;
            for (u_char i = 0; i < ENE_WRK_MAX; i++)
            {
                if (ene_wrk[i].status != ENE_STATUS_ACT || ene_wrk[i].st.hp == 0) { continue; }
                float d = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mbox.pos);
                if (d <= 5000.0f && (dist[1] == 0.0f || d < dist[1])) { dist[1] = d; trgt = i; }
            }
        }
    }
    if (trgt == 0xff) { _ClearVector(plyr_wrk.cmn_wrk.mbox.rspd); return; }
    playerSetSearchEne(trgt);
}

void PlyrCamTurnChk(void) {}

void PlyrSPdownCtrl(PLCMN_WRK *cmn)
{
    float dist = 10000.0f;
    if (m_plyr_camera.filament.rt_ev_wrk.sptype == 1 && cmn == pl_sta[0]) { cmn->st.sta |= 0x400; }

    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        if (IsActEnemy(i) != 0 && (ene_wrk[i].attr & 0x20) == 0)
        {
            float d = GetDistV(cmn->mbox.pos, ene_wrk[i].mbox.pos);
            if (d <= dist) { dist = d; }
        }
    }
    if (debug_var.muteki != 0) { dist = 100000.0f; }

    if (dist > 1450.0f) { cmn->st.sta = (cmn->st.sta | 0x800) & ~0x400; }
    else
    {
        if (cmn->st.sp_down_fl != 0)
        {
            if (dist <= 900.0f)       { cmn->st.rspdmg += 500; }
            else if (dist <= 1250.0f) { cmn->st.rspdmg += 200; }
            else if (dist <= 1450.0f) { cmn->st.rspdmg += 20; }
            cmn->st.sp_down_fl = 0;
        }
        cmn->st.sta = (cmn->st.sta | 0x400) & ~0x800;
    }

    if (cmn->st.rspdmg != 0)
    {
        if (cmn->st.sp == 0) { cmn->st.rspdmg = 0; cmn->st.sta &= ~0x400; }
        else
        {
            u_short dmg = cmn->st.rspdmg; cmn->st.rspdmg = 0;
            u_short scaled = (u_short)(int)((float)dmg * 1.0999999f);
            cmn->st.sp = (scaled <= cmn->st.sp) ? (u_short)(cmn->st.sp - scaled) : 0;
        }
        cmn->st.sp_recover_time = 0;
    }

    if (cmn->st.rhspdmg != 0)
    {
        u_short sp = cmn->st.sp;
        if (sp == 0) { cmn->st.sta |= 0x100; }
        else
        {
            u_short dmg = cmn->st.rhspdmg; cmn->st.rhspdmg = 0;
            u_short scaled = (u_short)(int)((float)dmg * 1.0999999f);
            sp = (scaled <= sp) ? (u_short)(sp - scaled) : 0;
            cmn->st.sp = sp;
        }
        if (sp == 0 && cmn->st.rhspdmg != 0) { cmn->st.sta = (cmn->st.sta & ~0x400) | 0x100; }
        cmn->st.sp_recover_time = 0;
    }

    if (cmn->st.rhspdmg == 0 && cmn->st.rspdmg == 0) { cmn->st.sta &= ~0x400; }
    if (cmn->st.rhpdmg != 0) { cmn->st.sp_recover_time = 0; }

    if ((cmn->st.sta & 0xd00) == 0x800)
    {
        if (cmn->st.sp < cmn->st.spmax)
        {
            if (cmn->st.sp_recover_time < 90) { cmn->st.sp_recover_time++; }
            else
            {
                u_int n = cmn->st.sp + 45;
                cmn->st.sp = (u_short)(n > cmn->st.spmax ? cmn->st.spmax : n);
            }
        }
        else { cmn->st.sta &= ~0x800; }
    }
}

void PlyrHPdownCtrl(PLCMN_WRK *cmn)
{
    u_short down1 = 0, down2 = 0;
    if (cmn == pl_sta[1] && (u_char)(sis_wrk.cmn_wrk.mode - 1) > 3) { cmn->st.sta |= 0x200; }
    if (cmn->st.rhspdmg == 0 && cmn->st.rhpdmg == 0)
    {
        if ((cmn->st.sta & 0x200) == 0) { return; }
        cmn->st.hp += 100;
        if (cmn->st.hp >= cmn->st.hpmax) { cmn->st.hp = cmn->st.hpmax; cmn->st.sta &= ~0x200; }
        return;
    }
    if (cmn->st.rhspdmg != 0 && cmn->st.sp == 0 && cmn->st.rspdmg == 0) { down1 = cmn->st.rhspdmg; cmn->st.rhspdmg = 0; }
    down2 = cmn->st.rhpdmg;
    if (down2 != 0) { cmn->st.rhpdmg = 0; }
    if (cmn->st.rhspdmg == 0 && cmn->st.rhpdmg == 0) { cmn->st.sta &= ~0x100; }

    cmn->st.hp = (cmn->st.hp < (u_short)(down1 + down2)) ? 0 : (u_short)(cmn->st.hp - (u_short)(down1 + down2));
    if (cmn->st.hp != 0) { return; }

    if (cmn == pl_sta[1]) { ReqSisDead(2); cmn->st.sta &= ~0x100; return; }
    if (ItemUsePossible(7, 1) != 0)
    {
        SystemBankPlay(8, 1, 1, 0, (SND_3D_SET *)0, 0x3200, 0x1000);
        SystemBankPlay(10, 1, 1, 0, (SND_3D_SET *)0, 0x3200, 0x1000);
        cmn->st.hp = cmn->st.hpmax;
        plyr_wrk.cmn_wrk.st.sta &= ~0x100;
        ItemLost(7, 1);
        plyr_wrk.cmn_wrk.st.rhspdmg = 0;
        plyr_wrk.cmn_wrk.st.rspdmg  = 0;
        return;
    }
    ReqPlyrDead(1);
    cmn->st.sta &= ~0x100;
}

float CulcEP(float *v0, float *v1)
{
    float rv[4], dx = 0.0f, dy = 0.0f;
    GetTrgtRot(v0, v1, rv, 3);
    rv[1] -= plyr_wrk.cmn_wrk.mbox.rot[1]; RotLimitChk(&rv[1]); rv[1] = fabsf(rv[1]);
    if (rv[1] <= 2.356194f) { dy = (2.356194f - rv[1]) / 2.356194f; }
    rv[0] -= plyr_wrk.frot_x; RotLimitChk(&rv[0]);
    if (fabsf(rv[0]) <= 60.0f) { dx = (60.0f - fabsf(rv[0])) / 60.0f; }
    return dx * dy * 100.0f;
}

float CulcEP2(float *v0, float *v1)
{
    float rv[4];
    GetTrgtRot(v0, v1, rv, 2);
    rv[1] -= plyr_wrk.cmn_wrk.mbox.rot[1]; RotLimitChk(&rv[1]);
    return (fabsf(rv[1]) <= 2.356194f) ? (((2.356194f - fabsf(rv[1])) * 100.0f) / 2.356194f) : 0.0f;
}

float CulcEP3(float *v1)
{
    float rv[4], v0[4], degree = 0.0f;
    sceVu0CopyVector(v0, (plyr_wrk.cmn_wrk.mode == 6) ? gra3dGetCamera()->matCoord[3] : plyr_wrk.cmn_wrk.mbox.pos);
    GetTrgtRot(v0, v1, rv, 2);
    rv[1] -= plyr_wrk.cmn_wrk.mbox.rot[1]; RotLimitChk(&rv[1]); rv[1] = fabsf(rv[1]);
    if (rv[1] <= 2.356194f) { degree = (2.356194f - rv[1]) / 2.356194f; }
    float dist = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, v1);
    if (dist > 600.0f) { degree *= (dist < 5000.0f) ? (1.0f - ((dist - 600.0f) / 4400.0f)) : 0.0f; }
    return degree;
}

float GetEnePowerDegree(void)
{
    float sv[4], dist = 0.0f;
    float *origin = (plyr_wrk.cmn_wrk.mode == 6) ? gra3dGetCamera()->matCoord[3] : plyr_wrk.cmn_wrk.mbox.pos;
    for (u_char i = 0; i < ENE_WRK_MAX; i++)
    {
        if (ene_wrk[i].status == ENE_STATUS_ACT && ene_wrk[i].st.hp != 0 &&
            (ene_wrk[i].st.sta & 0x1000000) == 0 && (ene_wrk[i].attr & 0x80) == 0)
        {
            float d = GetDistV(origin, ene_wrk[i].mpos.p0);
            if (dist == 0.0f || d < dist) { g3dxVu0CopyVector(sv, ene_wrk[i].mpos.p0); dist = d; }
        }
    }
    if (dist >= 1.0f && dist <= 4000.0f)
    {
        return (plyr_wrk.cmn_wrk.mode == 6) ? CulcEP(origin, sv) : CulcEP2(origin, sv);
    }
    return 0.0f;
}

void FModeScreenEffect(void) {}

int PlyrDead(void)
{
    static int cnt;
    DISP_SQAR dsq;
    SQAR_DAT fade_bg = { 0, 0, 640, 448, 0, 0xff, 0xff, 0xff, 0 };
    float center[4];
    u_char eneno = plyr_wrk.cmn_wrk.atk_eneno;
    int ret = 0;

    switch (plyr_wrk.modedead)
    {
    case 1: case 3: plyr_wrk.modedead = 0x1e; cnt = 0; return 0;
    case 0x15: case 0x1f:
        GetCenterPoint(center, plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[eneno].mbox.pos);
        ReqPlyrApproachCameraCtrl(center, 600.0f, 700.0f);
        plyr_mdlBankPlay(2, 1, 1, 0, &plyr_wrk.s3d, 0x3200, 0x1000);
        plyr_wrk.modedead++; cnt = 0; return 0;
    case 0x14: case 0x1e: break;
    case 0x16: if (++cnt < 15) return 0; FadeOutReq(0xff, 0xff, 0xff, 30); cnt = 0; break;
    case 0x17: if (cnt + 1 < 30) { cnt++; return 0; } cnt = 0; break;
    case 0x18:
        if (++cnt < 30) return 0;
        plyr_wrk.cmn_wrk.st.hp = 0; plyr_wrk.cmn_wrk.st.sp = 0;
        EndPlyrApproachCameraCtrl(); FadeInReq(0xff, 0xff, 0xff, 30); SetPlyrAnime(0x40, 2);
        cnt = 0; plyr_wrk.modedead++; return 0;
    case 0x19: if (++cnt < 30) return 0; ret = 1; SetOpenCondSwitch(1); break;
    case 0x20: if (cnt + 1 < 20) { cnt++; return 0; } cnt = 0; break;
    case 0x21:
        CopySqrDToSqr(&dsq, &fade_bg); dsq.alpha = (u_char)((cnt << 7) / 30); DispSqrD(&dsq);
        if (cnt + 1 < 30) { cnt++; return 0; }
        cnt = 0; SetDrawFLG_PL_GameOver(); EndPlyrApproachCameraCtrl();
        ReqPlyrDeadCameraCtrl(plyr_wrk.cmn_wrk.mbox.pos, 200.0f, 500.0f, 1000.0f, plyr_wrk.cmn_wrk.mbox.rot);
        plyr_wrk.modedead++; return 0;
    case 0x22:
        CopySqrDToSqr(&dsq, &fade_bg); dsq.alpha = 0x80; DispSqrD(&dsq);
        if (++cnt < 30) return 0;
        plyr_wrk.cmn_wrk.st.hp = 0; plyr_wrk.cmn_wrk.st.sp = 0; SetPlyrAnime(0x40, 2);
        cnt = 0; plyr_wrk.modedead++; return 0;
    case 0x23:
        CopySqrDToSqr(&dsq, &fade_bg); dsq.alpha = (u_char)(((30 - cnt) * 0x80) / 30); DispSqrD(&dsq);
        if (cnt == 14) { plyr_mdlBankPlay(4, 1, 1, 0, &plyr_wrk.s3d, 0x3200, 0x1000); }
        if (cnt + 1 < 30) { cnt++; return 0; } cnt = 0; break;
    case 0x24: if (++cnt < 20) return 0; FadeOutReq(0, 0, 0, 30); cnt = 0; break;
    case 0x25: if (cnt + 1 < 50) { cnt++; return 0; } cnt = 0; EndPlyrApproachCameraCtrl(); /* fall through */
    case 10:   ret = 1; SetOpenCondSwitch(1); break;
    default:   return 0;
    }
    plyr_wrk.modedead++;
    return ret;
}

static int GetSoulListNo(int no) { return (no < 0xb5) ? (no * 3) : -1; }

int PhotoPointCulcEne2(ENE_WRK *ew, BONUS_SHOT_SCORE *bonus, SUBJECT_WRK *subjects,
                       HINT_PHOTO_REQ *hint_picture, int bWithLenz)
{
    STATUS_DAT *ews = &ew->st;
    int total = 0, ghost_list_no;
    hint_picture->no = -1;

    if (ew->type < 2)
    {
        float rate = 1.0f;
        float base_point = (float)ews->dmg * 10.0f;
        if ((u_char)ew->combo_counter < 3)
        {
            if (bonus->mComboNum < (short)(ew->combo_counter + 1)) { bonus->mComboNum = (short)(ew->combo_counter + 1); }
            rate = combo_point_mag[ew->combo_counter];
        }
        float sb_rate = ((u_char)ew->combo_sb_counter < 3) ? combo_sb_point_mag[ew->combo_sb_counter] : 1.0f;
        float point = base_point * rate * sb_rate;
        total = (int)point;

        if (ew->dist_c_e <= 20.0f)            { bonus->mScore[2] = (short)(bonus->mScore[2] + (int)(point * 0.2f)); }
        if (ew->dist_p_e[0] <= ew->dat->hit_rng){ bonus->mScore[1] = (short)(bonus->mScore[1] + (int)(point * 0.2f)); }
        if ((int)((u_int)ews->dmg - (u_int)ews->hp) < 11 && ews->hp < ews->dmg) { bonus->mScore[4] = (short)(bonus->mScore[4] + (int)(point * 0.1f)); }
        if ((ews->sta & 0x3000L) != 0)
        {
            bonus->mScore[0] = (short)(bonus->mScore[0] + (int)(point * 0.5f));
            if (bWithLenz != 0) { bonus->mScore[3] = (short)(bonus->mScore[3] + (int)(point * 0.3f)); }
        }
        ghost_list_no = GetSoulListNo(jene_dat[ew->dat_no].cmn.ghost_list_no);
        if (ghost_list_no < 0) { subjects->type = -1; }
        else
        {
            subjects->type  = 0x3b;
            subjects->no    = (u_short)GetSoulListNo(jene_dat[ew->dat_no].cmn.ghost_list_no);
            subjects->sp_no = (u_short)GetSoulListNo(jene_dat[ew->dat_no].cmn.ghost_list_no_sp);
        }
        if (ew->type == 0 && ew->dat->hint_pic != 0xff && ews->hp <= ews->dmg) { hint_picture->no = ew->dat->hint_pic; }
    }
    else if (ew->type == 2)
    {
        int iDist = (int)(ew->dist_p_e[0] / 500.0f); if (iDist > 9) { iDist = 9; }
        int iCenter = (int)(ew->dist_c_e / 10.0f);   if (iCenter > 10) { iCenter = 10; }
        float fCenter = (iCenter < 10) ? photo_center_ratio[iCenter] : photo_charge_ratio[0];
        total = (int)((float)ew->cmn_dat->point_base * photo_dist_ratio[iDist] * fCenter);

        ghost_list_no = GetSoulListNo(aene_dat[ew->dat_no].cmn.ghost_list_no);
        if (ghost_list_no < 0) { subjects->type = -1; }
        else
        {
            subjects->type  = 0x3b;
            subjects->no    = (u_short)GetSoulListNo(aene_dat[ew->dat_no].cmn.ghost_list_no);
            subjects->sp_no = (u_short)GetSoulListNo(aene_dat[ew->dat_no].cmn.ghost_list_no_sp);
        }
        if (ew->dat_no == 0 || ew->dat_no == 0x2f) { finder_off_lock_timer_cnt = 300; }
    }
    return total;
}

static void PlayerTakePictJob(int iDmg, int bWithLenz)
{
    PHOTO_WRK_DEF def;
    BONUS_SHOT_SCORE bonus;
    SUBJECT_WRK subjects[15];
    sceCdCLOCK rtc;
    int i, cnt = 0, iBaseScore = 0, iTotalScore = 0, iAutoEneCnt = 0, iRareEneNo = -1;
    int no_effect_mes_flg = 0, ane_curse_flg = 0, bHint3D = 0;

    memset(&bonus, 0, sizeof(bonus));
    def.hint_cnt = 0; def.msg_name = -1; def.msg_type = -1; def.unlock_ghost = 0;

    for (i = 0; i < ENE_WRK_MAX; i++)
    {
        ENE_WRK *ew = &ene_wrk[i];
        if ((ew->st.sta & 0x80L) == 0 || (ew->attr & 0x40) != 0) { continue; }
        if ((ew->attr & 0x4000) != 0)
        {
            memset(&bonus, 0, sizeof(bonus));
            no_effect_mes_flg = 1; def.hint_cnt = 0; iBaseScore = 0; cnt = 0;
            break;
        }
        iBaseScore += PhotoPointCulcEne2(ew, &bonus, &subjects[cnt], &def.hint_pict[def.hint_cnt], bWithLenz);
        cnt++;
        if (def.hint_pict[def.hint_cnt].no >= 0) { def.hint_cnt++; }
        if (ew->type == 2 && subjects[cnt - 1].type >= 0)
        {
            def.msg_name = subjects[cnt - 1].no;
            def.msg_type = 0x3b;
            iAutoEneCnt++;
        }
    }

    if (no_effect_mes_flg == 0)
    {
        int iBattleEneCnt = cnt - iAutoEneCnt;
        float base = (float)iBaseScore;
        if (iBattleEneCnt >= 3)      { bonus.mScore[6] = (short)(int)(base * 0.2f); }
        else if (iBattleEneCnt >= 2) { bonus.mScore[5] = (short)(int)(base * 0.3f); }
        if (iBusterCountThisTime >= 3)      { bonus.mScore[8] = (short)(int)(base * 0.3f); }
        else if (iBusterCountThisTime >= 2) { bonus.mScore[7] = (short)(int)(base * 0.4f); }

        iTotalScore = iBaseScore;
        for (i = 0; i < 9; i++) { iTotalScore += bonus.mScore[i]; }
        if (iTotalScore > 99999) { iTotalScore = 99999; }
        if (plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_SP) { bonus.mSP = 1; }

        MisSetScore(iTotalScore);
        PhotoWrkPreInit();

        if (cnt == 0)
        {
            MDAT_OBJ *sp = photo_datObjIsPhotoAble();
            if (sp != NULL)
            {
                if ((u_int)(sp->Visible - 4) < 2) { bHint3D = 1; FurnPhotoFlgUp(); }
                if (sp->PhotoAble != 0)
                {
                    def.hint_pict[def.hint_cnt].no = sp->PhotoAble; def.hint_cnt++;
                    if (photo_dat[sp->PhotoAble].f_unlock_ghost != 0) { def.unlock_ghost = 1; }
                    iTotalScore = photo_dat[sp->PhotoAble].Point;
                    subjects[0].type = -1; subjects[0].no = (u_short)sp->type;
                    if ((u_short)photo_dat[sp->PhotoAble].ghost_list_rel_no < 0xb0)
                    {
                        iRareEneNo = photo_dat[sp->PhotoAble].ghost_list_rel_no;
                        if (GetSoulListNo(iRareEneNo) >= 0)
                        {
                            subjects[0].no = (u_short)GetSoulListNo(iRareEneNo);
                            def.msg_name = subjects[0].no; subjects[0].type = 0x3b; def.msg_type = 0x3b;
                        }
                        else { def.msg_type = -1; }
                        def.pos[0] = sp->Pos[0]; def.pos[1] = sp->Pos[1]; def.pos[2] = sp->Pos[2]; def.pos[3] = 1.0f;
                    }
                    cnt++;
                }
            }
        }

        if (IsSisWrk() != 0)
        {
            float tx, ty, vw[4];
            if (FrameInsideChk(sis_wrk.cmn_wrk.headpos, &tx, &ty) != 0)
            {
                float d0 = GetDist((float)plyr_wrk.fp[0] - tx, (float)plyr_wrk.fp[1] - ty);
                if (d0 <= m_plyr_camera.camera_power_up.GetRadius())
                {
                    GetTrgtRot(plyr_wrk.cmn_wrk.mbox.pos, sis_wrk.cmn_wrk.mbox.pos, vw, 2);
                    float psrot = vw[1] - plyr_wrk.cmn_wrk.mbox.rot[1]; RotLimitChk(&psrot);
                    if (fabs((double)psrot) < 1.5707964f && d0 < 100000.0f)
                    {
                        if (plyr_wrk.ane_curse_lock == 0) { ane_curse_flg = (cnt == 0); }
                        subjects[cnt].type = 5; subjects[cnt].no = 0; cnt++;
                    }
                }
            }
        }
        if (cnt >= 16) { PRINT_ASSERT("PICTURE_SUBJECT IS TOO LARGE"); }
    }

    sceCdReadClock(&rtc);
    def.adr_no = GetSavePhotoNo();
    if (AddPhotoData(def.adr_no, iTotalScore, GetPlyrRoomID(), ingame_wrk.mChapterNo, rtc, subjects, cnt) != 0)
    {
        PlayData_MaxScoreUpdate(iTotalScore);
    }
    PlayData_ScoreCount(iTotalScore);
    PlayData_PhotoNumCount();

    for (i = 0; i < cnt; i++)
    {
        if (subjects[i].type == 0x3b)
        {
            GetSoulList(subjects[i].no / 3, iTotalScore);
            if (plyr_wrk.nowShutterChanceState == SHUTTER_CHANCE_SP) { GetSoulList(subjects[i].sp_no / 3, iTotalScore); }
        }
    }

    if (iBaseScore != 0) { m_plyr_camera.PhotoInfoDispNew(iDmg, iBaseScore, bonus); }
    m_plyr_camera.ReqNoiseUp();

    if (no_effect_mes_flg != 0)   { def.type = PHOTO_TYPE_INVALID; }
    else if (ane_curse_flg != 0)  { def.type = PHOTO_TYPE_MAYU_CURSE; }
    else if (iRareEneNo >= 0)     { def.type = PHOTO_TYPE_RARE; GetSoulList(iRareEneNo, iTotalScore); }
    else if (bHint3D != 0)        { def.type = PHOTO_TYPE_HINT3D; }
    else                          { def.type = PHOTO_TYPE_HINT; }

    PhotoWrkInit(&def);
    SetIngamePhoto(1);
}

int PhotoDmgChkSub2(ENE_WRK *ew, int bWithLenz, int *pbParticleFlg)
{
    STATUS_DAT *ews = &ew->st;
    SHUTTER_CHANCE_STATE SState;

    if ((ew->attr & 0x4000) != 0)
    {
        ews->dmg = 0; ews->dmg_type = 0; ews->sta |= 0x100000L;
        return 0;
    }

    float sub_func_dmg_rate;
    if (bWithLenz != 0)
    {
        *pbParticleFlg = 0;
        sub_func_dmg_rate = m_plyr_camera.eq_tray.GetDmgRate(plyr_wrk.nowShutterChanceState);
    }
    else { *pbParticleFlg = 1; sub_func_dmg_rate = 1.0f; }

    int bClear = SetEneMahiClear(ew);
    bClear |= SetEneSlowClear(ew);
    bClear |= SetEneSealClear(ew);
    bClear |= plyr_wrk.ene_tracer.Init();
    bClear |= SetEneViewClear(ew);
    IgEffectSubFuncPDeformClear(ew->alg.idx);

    if (sub_func_dmg_rate != 0.0f)
    {
        u_long sta = ews->sta;
        ews->sta &= ~0x100000L;
        if ((sta & 0x2000L) != 0)      { ews->dmg_type = (u_short)EneComboReq(ew, bWithLenz); SState = SHUTTER_CHANCE_SP; }
        else if ((sta & 0x1000L) != 0) { SState = SHUTTER_CHANCE_NORMAL; ews->dmg_type = ((u_char)ew->combo_counter < 3) ? (u_short)EneComboReq(ew, bWithLenz) : 2; }
        else                           { SState = SHUTTER_CHANCE_NONE; ews->dmg_type = (bWithLenz != 0 && m_plyr_camera.eq_tray.IsHitBackON() != 0) ? 2 : 0; }
        ews->sta |= 0x100000L;

        SHUTTER_CHANCE_STATE dmg_state = ((u_char)ew->combo_counter < 3 && ew->combo_counter > 0) ? SHUTTER_CHANCE_NONE : SState;
        ews->dmg = (u_short)(int)(m_plyr_camera.camera_power_up.GetDmgRate() *
                                  ew->spirit_gage.CalcDamageRate(dmg_state) *
                                  aDmgRateByDifficulty[ingame_wrk.mDifficulty] *
                                  (float)CCameraFilm::aFilmDamageTbl[m_plyr_camera.camera_film.mFilmType]);

        if (*key_now[8] != 0 && *key_now[10] == 1 && ews->hp != 0) { ews->dmg = ews->hp; }
        if (bClear != 0) { *pbParticleFlg = 0; }
        if (ews->dmg != 0 && bWithLenz != 0) { gbLenzShot = 1; m_plyr_camera.eq_tray.SetEffect(ew, SState); }
        ews->dmg = (u_short)(int)((float)ews->dmg * sub_func_dmg_rate);
    }
    else
    {
        SState = ((ews->sta & 0x2000L) != 0) ? SHUTTER_CHANCE_SP : (SHUTTER_CHANCE_STATE)((ews->sta & 0x1000L) != 0);
        ews->dmg = 0; gbLenzShot = 1; m_plyr_camera.eq_tray.SetEffect(ew, SState);
    }

    if (ews->dmg >= ews->hp)
    {
        plyr_wrk.cmn_wrk.st.sta |= 0x80L;
        PlayData_BusterNumCount();
        iBusterCountThisTime++;
        if (ew->dat_no == 0x28) { finder_off_lock_timer_cnt = 300; }
    }
    if ((ew->attr & 0x800) != 0) { ews->dmg = 0; }
    return ews->dmg;
}

int PhotoDmgChk2(int bWithLenz)
{
    ENE_DMG_PARTICLE_REQ req;
    u_short dmg = 0;
    int bParticleFlg;
    m_plyr_camera.eq_tray.SetEffectsPre();
    plyr_wrk.cmn_wrk.st.sta &= ~0x80L;

    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        ENE_WRK *ew = &ene_wrk[i];
        if ((ew->attr & 0x40) != 0 || (ew->st.sta & 0x80080L) != 0x80L || (ew->st.sta & 1L) != 0) { continue; }
        ew->st.sta |= 0x10000000000L;
        if (ew->type == 2) { ew->st.sta |= 0x1000000L; continue; }
        if ((ew->st.sta & 0x10L) == 0) { continue; }

        int dmg_one = PhotoDmgChkSub2(ew, bWithLenz, &bParticleFlg);
        if (dmg_one != 0)
        {
            int p = ew->spirit_gage.GetPercent();
            int spow = (p >= 91) ? 1050 : (p >= 71) ? 700 : (p >= 41) ? 450 : (p >= 21) ? 300 : (p >= 1) ? 200 : 0;
            spow /= 45;
            g3dxVu0CopyVector(req.StartPos, ew->mpos.p0);
            req.pEndPos = IgEffectParticleEndPosFinderGet();
            req.DistPE = ew->dist_p_e[0];
            req.ParticleNum = spow;
            if (bParticleFlg == 0) { req.SuctionFlg = 0; EneDmgParticleEffectReq(&req); }
            else
            {
                req.SuctionFlg = 1;
                if (EneDmgParticleEffectReq(&req) != 0) { m_plyr_camera.eq_tray.SetRemainParticle(spow); }
                else { m_plyr_camera.eq_tray.AbsorbImmediately(spow * 45); }
                int label = (ew->st.dmg_type < 4) ? (ew->st.dmg_type == 2) : 2;
                EneHitEffectReq(ew->alg.idx, ew->mpos.p0, label);
            }
            if ((u_char)ew->combo_counter < 3) { m_plyr_camera.eq_tray.AbsorbImmediately(340); }
        }
        m_plyr_camera.InCircleDrawLock(20);
        dmg = (u_short)(dmg + dmg_one);
    }
    return dmg;
}

static void SpiritGageCalc(void)
{
    int ret = 0, iMinPercent = m_plyr_camera.camera_film.GetFilmMinPercent();
    SHUTTER_CHANCE_STATE SState = ShutterChanceChk();
    for (int i = 0; i < ENE_WRK_MAX; i++)
    {
        ENE_WRK *ew = &ene_wrk[i];
        if (IsActEnemy(i) == 0) { continue; }
        float fMax = m_plyr_camera.camera_power_up.GetDistance();
        if (CPhotoCharger::IsReady(&m_plyr_camera.charger) != 0 && ew->dist_p_e[0] < fMax && (ew->st.sta & 0x80L) != 0)
        {
            float fDistRate = (ew->dist_p_e[0] > 800.0f) ? (1.0f - (ew->dist_p_e[0] - 800.0f) / (fMax - 800.0f)) : 1.0f;
            ret = 1;
            ew->spirit_gage.Work(fDistRate, 1.0f - ew->dist_c_e / m_plyr_camera.camera_power_up.GetRadius(),
                                 (float)ew->tr_rate / 128.0f, SState, iMinPercent);
            ew->st.sta |= 0x10L;
        }
        else { ew->spirit_gage.Work(0.0f, 0.0f, 0.0f, SHUTTER_CHANCE_NONE, 0); ew->st.sta &= ~0x10L; }
    }
    plyr_wrk.preShutterChanceState = plyr_wrk.nowShutterChanceState;
    if (ret) { plyr_wrk.nowShutterChanceState = SState; m_plyr_camera.eq_tray.RenzMarkOn(); }
    else     { plyr_wrk.nowShutterChanceState = SHUTTER_CHANCE_NONE; m_plyr_camera.eq_tray.RenzMarkOff(); }
    ShutterChanceChangeJob();
}

void EneFrameHitChk(void)
{
    for (u_char i = 0; i < ENE_WRK_MAX; i++)
    {
        ENE_WRK *ew = &ene_wrk[i];
        float tx, ty;
        if (ew->status != ENE_STATUS_ACT || ew->st.hp == 0 || (ew->st.sta & 0x1000000L) != 0) { continue; }
        float dpe = ew->dist_p_e[0];
        if (OutSightChk(ew->mpos.p0, gra3dGetCamera()->matCoord[3], plyr_wrk.cmn_wrk.mbox.rot[1],
                        2.0943949f, photo_rng_tbl[0]) != 0 || FrameInsideChk(ew->mpos.p0, &tx, &ty) == 0)
        {
            ew->in_finder_tm = 0; continue;
        }
        ew->st.sta |= 0x200L;
        if (ew->in_finder_tm != 0xffff) { ew->in_finder_tm++; }
        ew->fp[0] = (short)(int)tx; ew->fp[1] = (short)(int)ty;
        float dce = GetDist(tx - (float)plyr_wrk.fp[0], ty - (float)plyr_wrk.fp[1]);
        if (dce <= m_plyr_camera.camera_power_up.GetRadius()) { ew->dist_c_e = dce; ew->st.sta |= 0x400L; }
        if ((ew->st.sta & 0x80000L) == 0 && (ew->st.sta & 1L) == 0 && (ew->ppj.result[0] != 0 || dpe <= 300.0f)) { ew->st.sta |= 0x40L; }
        if (((ew->st.sta & 0x400L) != 0 || (dpe <= 510.0f && (ew->st.sta & 0x200L) != 0)) &&
            (ew->st.sta & 0x40L) != 0 && ew->tr_rate != 0) { ew->st.sta |= 0x80L; }
    }
}

static int PlyrPhotoChk2Sub(int bWithLenz)
{
    if (GetPlyrItemHaveNum(m_plyr_camera.camera_film.mFilmType) < 1)
    {
        SystemBankPlay(4, 1, 1, 0, NULL, 0x3200, 0x1000);
        return 0;
    }
    SHUTTER_CHANCE_STATE SPState = plyr_wrk.nowShutterChanceState;
    gbLenzShot = 0; iBusterCountThisTime = 0;

    PhotoFlyChk();
    int dmg = PhotoDmgChk2(bWithLenz);
    MioPan_RemakeCamNotifyShutter();
    PlayerTakePictJob(dmg, bWithLenz);
    printf("dmg = %d\n", dmg);

    if (m_plyr_camera.camera_film.mFilmType != 0) { ItemLost(m_plyr_camera.camera_film.mFilmType, 1); }

    if (bWithLenz != 0 && gbLenzShot != 0) { m_plyr_camera.eq_tray.Use2(); FinderBankPlay(4, 1, 1, 0, NULL, 0x3200, 0x1000); }
    else if ((plyr_wrk.cmn_wrk.st.sta & 0x20L) != 0) { FinderBankPlay((SPState == SHUTTER_CHANCE_NONE) ? 3 : 4, 1, 1, 0, NULL, 0x3200, 0x1000); }
    else { FinderBankPlay(2, 1, 1, 0, NULL, 0x3200, 0x1000); }

    plyr_wrk.no_photo_tm = 10;
    if (SPState != SHUTTER_CHANCE_NORMAL && SPState != SHUTTER_CHANCE_SP)
    {
        if (m_plyr_camera.eq_tray.IsChargeResetOK() == 0 && bWithLenz != 0) { return 1; }
        m_plyr_camera.ResetCharge();
        CNPlyrCamera::ReqZoomOut(&m_plyr_camera);
    }
    return 1;
}

int PlyrPhotoChk2(void)
{
    int ret = 0;
    if (plyr_wrk.cmn_wrk.st.cond == 1 || plyr_wrk.cmn_wrk.st.cond == 3) { return 0; }
    if (plyr_wrk.no_photo_tm != 0) { plyr_wrk.no_photo_tm--; return 0; }
    if (plyr_wrk.shutter_lock_cnt > 0) { return 0; }

    if (CPhotoCharger::IsReady(&m_plyr_camera.charger) == 0)
    {
        if ((*paddat[13] == 1 && *pushdat[13] > 7) || (*paddat[14] == 1 && *pushdat[14] > 7))
        {
            SystemBankPlay(4, 1, 1, 0, NULL, 0x3200, 0x1000);
            plyr_wrk.shutter_tm = 60;
        }
        return 0;
    }

    if ((*paddat[13] == 1 && *pushdat[13] > 7) || (*paddat[14] == 1 && *pushdat[14] > 7))
    {
        ret = PlyrPhotoChk2Sub(0);
        plyr_wrk.shutter_tm = 60;
    }
    else if (*paddat[16] == 1 && *pushdat[16] > 7)
    {
        if (m_plyr_camera.eq_tray.IsSetUp() != 0) { ret = PlyrPhotoChk2Sub(1); }
        else { SystemBankPlay(4, 1, 1, 0, NULL, 0x3200, 0x1000); }
    }
    return ret;
}

void PlyrFinderCtrl(void)
{
    FModeScreenEffect();
    plyr_wrk.ene_tracer.Work();
    EneFrameHitChk();
    SpiritGageCalc();
    m_plyr_camera.eq_tray.SetUp();
    int photo_ok = PlyrPhotoChk2();
    FinderDpadCtrl();
    FinderMouseFilmCtrl();
    PlyrCamTurnChk();
    PlyrFModeMoveCtrl();
    PlyrDWalkTmCtrl(&plyr_wrk.cmn_wrk);
    NearAllEneInfo(&plyr_wrk.cmn_wrk);

    if (finder_off_lock_timer_cnt != 0) { finder_off_lock_timer_cnt--; return; }

    if (*paddat[15] == 1 && *pushdat[15] > 7 && plyr_wrk.cmn_wrk.st.cond != 1 &&
        plyr_wrk.cmn_wrk.st.cond != 3 && plyr_wrk.finder_lock_cnt == 0 && photo_ok == 0)
    {
        plyr_wrk.no_photo_tm = 30;
        plyr_wrk.finder_tm   = 2;
    }
    if (*paddat[17] == 1) { m_plyr_camera.eq_tray.Rotate(); }
    if (plyr_wrk.finder_tm != 0)
    {
        if (plyr_wrk.finder_tm == 2)      { SetPlyrFinderEnd1(); }
        else if (plyr_wrk.finder_tm == 1) { SetPlyrFinderEnd2(); }
        plyr_wrk.finder_tm--;
    }
}

int ChkPhotoAble(void)
{
    int ret = 0;
    for (u_char i = 0; i < 5; i++) { plyr_wrk.fhp[i][3] = 0.0f; }
    if (plyr_wrk.cmn_wrk.mode == 6 && plyr_wrk.cmn_wrk.st.cond != 1)
    {
        for (u_char i = 0; i < ENE_WRK_MAX; i++) { if ((ene_wrk[i].st.sta & 0x80L) != 0) { return 1; } }
        if ((plyr_wrk.cmn_wrk.st.sta & 0x20L) != 0) { return 0; }
        ret = (photo_datObjIsRespondFilament() != 0);
        if (ret != 0) { plyr_wrk.fhp[0][3] = 1.0f; }
    }
    return ret;
}

int PlyrDamageCtrl(void)
{
    u_char pani_dmgin_tbl[3][2] = { { 0x32, 0x35 }, { 0x3c, 0x3e }, { 0x3d, 0x3f } };
    u_char pani_dmg_tbl[2] = { 0x33, 0x36 };
    u_char pani_out_tbl[2] = { 0x34, 0x37 };
    u_char pani_avo_tbl[2] = { 0x3a, 0x3b };
    ENE_WRK *ew = &ene_wrk[plyr_wrk.cmn_wrk.atk_eneno];
    int ret = 0;
    float tv[4];

    if (plyr_wrk.cmn_wrk.st.hp == 0)
    {
        plyr_wrk.cmn_wrk.st.dwalk_tm = 0;
        if (plyr_wrk.cmn_wrk.st.dmg_type != 4) { ew->atk_tm = 0; }
        if (plyr_wrk.cmn_wrk.mode == 9) { EndPlyrApproachCameraCtrl(); return 1; }
        if (plyr_wrk.cmn_wrk.mode != 4)
        {
            if (plyr_wrk.cmn_wrk.st.dmg_type == 3) { SetPlyrAnime(pani_out_tbl[plyr_wrk.cmn_wrk.atk_pos], 1); PlayerChangeMode(4); return 0; }
            if (plyr_wrk.cmn_wrk.st.dmg_type == 0 || plyr_wrk.cmn_wrk.st.dmg_type > 4) { return 0; }
            PlayerChangeMode(4); return 0;
        }
    }

    if (plyr_wrk.cmn_wrk.st.dmg_type != 4 && ew->status != ENE_STATUS_ACT)
    {
        PlayerChangeMode(0); EndPlyrApproachCameraCtrl();
        plyr_wrk.cmn_wrk.st.sta &= ~0x10000L; return 1;
    }

    switch (plyr_wrk.cmn_wrk.mode)
    {
    case 1:
        plyr_wrk.cmn_wrk.st.mvsta &= ~0x1800L;
        plyr_wrk.avoid_tm = 0; plyr_wrk.avoid_flg = 0;
        plyr_wrk.avoid_st = (u_short)(GetRandValI(6) + 15);
        plyr_wrk.avoid_sp = (u_short)(GetRandValI(10) + 5);
        if (GetPALMode() != 0)
        {
            plyr_wrk.avoid_st = (u_short)(int)((float)plyr_wrk.avoid_st / 1.2f);
            plyr_wrk.avoid_sp = (u_short)(int)((float)plyr_wrk.avoid_sp / 1.2f);
        }
        if (plyr_wrk.cmn_wrk.st.dmg_type != 4)
        {
            GetCenterPoint(tv, plyr_wrk.cmn_wrk.mbox.pos, ew->mbox.pos);
            if (ew->cmn_dat->mdl_no == 0x27)        { ReqPlyrDamageCameraCtrl(tv, 450.0f, 1100.0f, ew); }
            else if (plyr_wrk.cmn_wrk.atk_pos == 1) { ReqPlyrDamageCameraCtrl(tv, 320.0f, 800.0f, ew); }
            else                                    { ReqPlyrDamageCameraCtrl(tv, 450.0f, 700.0f, ew); }
        }
        PlayerChangeMode(2);
        /* fall through */
    case 2:
        if (plyr_wrk.cmn_wrk.st.dmg_type != 4 && (ew->attr & 0x2000) != 0)
        {
            SetOpenCondSwitch(0); ReqPlyrDead(3); ew->atk_tm = 0;
            if (plyr_wrk.cmn_wrk.st.dmg_type == 3) { ReqAnm(ew->ani_ctrl_p, 10, ew->cmn_dat->anm_no, 9); }
            return 1;
        }
        if (plyr_wrk.cmn_wrk.st.dmg_type == 3)
        {
            if (PlyrAvoidCheck() == 0) { return 0; }
            if (plyr_wrk.avoid_flg == 1 && m_plyr_camera.camera_power_up.mAdditionFlg.IsUp(1) && GetPlyrItemHaveNum(10) > 0)
            {
                if (CheckPlyrAnimeEnd(pani_dmgin_tbl[plyr_wrk.cmn_wrk.atk_rot][plyr_wrk.cmn_wrk.atk_pos]) == 0) { return 0; }
                ew->atk_tm = 0; plyr_wrk.cmn_wrk.st.sta |= 0x20000L; plyr_wrk.cmn_wrk.st.dwalk_tm = 0;
                SetPlyrAnime(pani_avo_tbl[plyr_wrk.cmn_wrk.atk_pos], 1);
                EndPlyrApproachCameraCtrl(); EffectCameraFlashReq(); PlayerChangeMode(4);
                plyr_wrk.cmn_wrk.st.sta |= 0x10000L;
                plyr_mdlBankPlay(1, 1, 1, 0, &plyr_wrk.s3d, 0x3200, 0x1000);
                FinderBankPlay(3, 1, 1, 0, NULL, 0x3200, 0x1000);
                plyr_wrk.cmn_wrk.st.dmg = 0; return 0;
            }
            if (CheckPlyrAnimeEnd(pani_dmgin_tbl[plyr_wrk.cmn_wrk.atk_rot][plyr_wrk.cmn_wrk.atk_pos]) == 0) { return 0; }
            plyr_wrk.cmn_wrk.st.sta |= 0x20000L;
            CallNega2(0, 0x2d, 0x1e); ReqPlyrHPSPdown(&plyr_wrk.cmn_wrk, plyr_wrk.cmn_wrk.st.dmg);
            PlayerChangeMode(3); SetPlyrAnime(pani_dmg_tbl[plyr_wrk.cmn_wrk.atk_pos], 1);
            FinderBankPlay(5, 1, 1, 0, NULL, 0x3200, 0x1000);
            plyr_mdlBankPlay(2, 1, 1, 0, &plyr_wrk.s3d, 0x3200, 0x1000);
            plyr_wrk.cmn_wrk.st.dmg = 0; return 0;
        }
        else if (plyr_wrk.cmn_wrk.st.dmg_type == 1 || plyr_wrk.cmn_wrk.st.dmg_type == 2 || plyr_wrk.cmn_wrk.st.dmg_type == 4)
        {
            CallNega2(0, 0xf, 0x1e); ReqPlyrHPSPdown(&plyr_wrk.cmn_wrk, plyr_wrk.cmn_wrk.st.dmg);
            PlyrVibCtrl(15); plyr_wrk.cmn_wrk.st.dmg = 0; PlayerChangeMode(4);
            FinderBankPlay(5, 1, 1, 0, NULL, 0x3200, 0x1000);
            plyr_mdlBankPlay(0, 1, 1, 0, &plyr_wrk.s3d, 0x3200, 0x1000);
        }
        return 0;
    case 3:
        if (plyr_wrk.cmn_wrk.st.dmg_type == 3)
        {
            ReqPlyrHPSPdown(&plyr_wrk.cmn_wrk, ew->dat->atk);
            u_char gacha = LeverGachaChk();
            if ((ew->st.sta & 0x8000L) != 0 && ew->atk_tm != 0)
            {
                if (gacha != 0 && ew->atk_tm > 22) { ew->atk_tm = (u_short)(ew->atk_tm - 3); }
                VibrateRequest1(0, 1);
            }
            if (ew->atk_tm >= 21) { CallDeform2(0, 0, ew->atk_tm, 7, 13); }
            if (ew->atk_tm != 0) { return 0; }
            SetPlyrAnime(pani_out_tbl[plyr_wrk.cmn_wrk.atk_pos], 1);
        }
        else if (plyr_wrk.cmn_wrk.st.dmg_type == 0 || plyr_wrk.cmn_wrk.st.dmg_type > 4) { return 0; }
        PlayerChangeMode(4);
        return 0;
    case 4:
        if (plyr_wrk.cmn_wrk.st.dmg_type == 2) { PlayerChangeMode(0); EndPlyrApproachCameraCtrl(); return 1; }
        if (plyr_wrk.cmn_wrk.st.dmg_type == 3)
        {
            u_char *pani_tbl = ((plyr_wrk.cmn_wrk.st.sta & 0x10000L) != 0) ? pani_avo_tbl : pani_out_tbl;
            if (CheckPlyrAnimeEnd(pani_tbl[plyr_wrk.cmn_wrk.atk_pos]) == 0) { return 0; }
        }
        else if (plyr_wrk.cmn_wrk.st.dmg_type == 1 || plyr_wrk.cmn_wrk.st.dmg_type == 4)
        {
            if ((u_char)(plyr_wrk.anime_no - 0x38) < 2 && (plyr_wrk.cmn_wrk.st.sta & 0x2000L) == 0) { return 0; }
        }
        else { return 0; }
        ret = 1; PlayerChangeMode(0); EndPlyrApproachCameraCtrl();
        return ret;
    default: break;
    }
    return ret;
}

void PlyrDWalkTmCtrl(PLCMN_WRK *cmn) { if (cmn->st.dwalk_tm != 0) { cmn->st.dwalk_tm--; } }

void NearAllEneInfo(PLCMN_WRK *cmn)
{
    float dist[2] = { 0.0f, 99999.0f };
    u_char near_no = 0xff;
    for (u_char i = 0; i < ENE_WRK_MAX; i++)
    {
        if (ene_wrk[i].status == ENE_STATUS_ACT && ene_wrk[i].st.hp != 0 && (ene_wrk[i].st.sta & 0x1000000) == 0)
        {
            float d = GetDistV(cmn->mbox.pos, ene_wrk[i].mbox.pos);
            if (d < dist[1]) { near_no = i; dist[1] = d; }
            dist[0] = d;
        }
    }
    cmn->near_ene_dist_old = cmn->near_ene_dist;
    cmn->near_ene_no       = near_no;
    cmn->near_ene_dist     = dist[1];
}

static void PlyrSpotLightLookAt(void)
{
    float mtx[4][4], offset[4];
    LOOK_AT_PARAM param;
    if (plyr_wrk.spot_rot[0] == 0.0f && plyr_wrk.spot_rot[1] == 0.0f) { return; }
    plyr_mdlGetMATRIX(mtx, 7);
    sceVu0ScaleVector(offset, mtx[0], 300.0f);
    sceVu0AddVector(param.pos, offset, mtx[3]);
    param.eye_spd = 0.4f; param.head_spd = 0.02f; param.chest_spd = 0.005f;
    PlyrNeckRegisterTarget(&param, LTP_MIO_SPOT_LIGHT);
}

static void PlyrKaidanLookAt(void)
{
    float mtx[4][4], offset[4];
    LOOK_AT_PARAM param = { {0}, 0.4f, 0.05f, 0.005f };
    plyr_mdlGetMATRIX(mtx, 0);

    if ((u_char)(plyr_wrk.anime_no - 0x10) < 2 || plyr_wrk.anime_no == 0x14 || plyr_wrk.anime_no == 0x15)
    {
        sceVu0ScaleVector(offset, mtx[1], 30.0f); sceVu0AddVector(param.pos, mtx[3], offset);
        sceVu0ScaleVector(offset, mtx[2], 20.0f); sceVu0AddVector(param.pos, param.pos, offset);
        PlyrNeckRegisterTarget(&param, LTP_MIO_KAIDAN); look_at_pre_kaidan_flg = 1; return;
    }
    if ((u_char)(plyr_wrk.anime_no - 0x12) < 2 || plyr_wrk.anime_no == 0x16 || plyr_wrk.anime_no == 0x17)
    {
        sceVu0ScaleVector(offset, mtx[2], 10.0f); sceVu0AddVector(param.pos, mtx[3], offset);
        PlyrNeckRegisterTarget(&param, LTP_MIO_KAIDAN); look_at_pre_kaidan_flg = 1; return;
    }
    if (look_at_pre_kaidan_flg == 0) { return; }
    sceVu0ScaleVector(offset, mtx[2], 40.0f); plyr_mdlGetMATRIX(mtx, 2);
    sceVu0AddVector(param.pos, mtx[3], offset);
    PlyrNeckRegisterTarget(&param, LTP_MIO_KAIDAN); look_at_pre_kaidan_flg = 0;
}

int CheckPlayerNeckSW(u_char anime_no) { return (anime_no > 0x3b || anime_no < 0x32) ? 1 : 0; }

void CEneTracer::Work(void)
{
    float tv[4], DiffVec[4], DiffVecUnit[4];
    if (mTraceEne == ENE_TRACER_NONE || IsActEnemy(mTraceEne) == 0) { Init(); return; }
    if (mWaitCnt != 0)
    {
        mWaitCnt--;
        plyr_wrk.cmn_wrk.st.sta |= 0x40000;
        sceVu0CopyVector(tv, plyr_wrk.cmn_wrk.mbox.pos); tv[1] += -709.0f;
        GetTrgtRot(tv, ene_wrk[(int)mTraceEne].mpos.p0, DiffVec, 3);
        DiffVec[0] -= plyr_wrk.frot_x; RotLimitChk(&DiffVec[0]);
        DiffVec[1] -= plyr_wrk.cmn_wrk.mbox.rot[1]; RotLimitChk(&DiffVec[1]);
        if (GetLenUnitFromVec(DiffVecUnit, DiffVec) < 0.1f) { sceVu0CopyVector(plyr_wrk.cmn_wrk.mbox.rspd, DiffVec); }
        else { sceVu0ScaleVector(plyr_wrk.cmn_wrk.mbox.rspd, DiffVecUnit, 0.1f); }
        sceVu0CopyVector(plyr_wrk.cmn_wrk.mbox.trot, plyr_wrk.cmn_wrk.mbox.rot);
        plyr_wrk.cmn_wrk.mbox.trot[0] = plyr_wrk.frot_x; plyr_wrk.cmn_wrk.mbox.mloop = 0.0f;
        return;
    }
    IgEffectEffectEndParticleReq(ene_wrk[(int)mTraceEne].mpos.p1, 3);
    _ClearVector(plyr_wrk.cmn_wrk.mbox.rspd);
    mTraceEne = ENE_TRACER_NONE; mTraceEneAdd = 0;
}

void PlyrDebug(void) {}
void ClrEneSta(void) { for (u_int i = 0; i < ENE_WRK_MAX; i++) { ene_wrk[i].st.sta &= ~0xed4; } }

void InitPlayer(void)
{
    memset(&plyr_wrk, 0, sizeof(PLYR_WRK));
    finder_off_lock_timer_cnt = 0;
    switch (ingame_wrk.mDifficulty)
    {
    case 0: plyr_wrk.cmn_wrk.st.hpmax = 20000; break;
    case 1: plyr_wrk.cmn_wrk.st.hpmax = 10000; break;
    case 2: plyr_wrk.cmn_wrk.st.hpmax =  7000; break;
    case 3: plyr_wrk.cmn_wrk.st.hpmax =  4000; break;
    default: plyr_wrk.cmn_wrk.st.hpmax = 10000; break;
    }
    plyr_wrk.cmn_wrk.st.hp = plyr_wrk.cmn_wrk.st.hpmax;
    plyr_wrk.hit_rad = 150.0f; plyr_wrk.spd[2] = 10.5f; plyr_wrk.ane_curse_lock = 1;
    plyr_wrk.fl_pow = 1.0f; plyr_wrk.maplight_scale = 0.55f;
    look_at_pre_kaidan_flg = 0;
    plyr_wrk.fl = g_NullLight; plyr_wrk.fl2 = g_NullLight;
    plyr_wrk.fl.vDirection[2] = 1.0f; plyr_wrk.fl.Type = G3DLIGHT_SPOT;
    plyr_wrk.reflectionlight = g_NullLight; plyr_wrk.reflectionlight.Type = G3DLIGHT_POINT;
    plyr_wrk.ene_tracer.Init();
    s_FlashlightType = PFT_HAND;
}

void ReleasePlayer(void)
{
    SndBufFadeStop(mio_deadly_player.play_id, 1);
    mio_deadly_player.play_id = CSND_BUF_PLAY_NO_ID;
}

void PlayerMainCmn(int flight_sw)
{
    PlyrDebug();
    plyr_wrk.s3d.pos = &plyr_wrk.cmn_wrk.mbox.pos;
    if (plyr_wrk.move_lock_cnt == 0)
    {
        PlyrBattleCheck(); PlyrRoomCheck(); PlyrCondCheck(); PlyrVibCheck();
        ClrEneSta(); PlyrSPdownCtrl(pl_sta[0]); PlyrHPdownCtrl(pl_sta[0]); MovePlyrStairs();
        if ((u_char)(plyr_wrk.cmn_wrk.mode - 1) > 3)
        {
            if (plyr_wrk.cmn_wrk.st.invisible_timer-- == 0) { plyr_wrk.cmn_wrk.st.invisible_timer = 0; }
        }
        PlyrAttractSisMain(); PlyrMepachiCtrl(); CalcGirlCoord(0); PlyrAcsAlphaCtrl();
        ANI_CTRL *ani_ctrl = plyr_mdlGetANI_CTRL();
        if (ani_ctrl != 0) { acsClothCtrl(ani_ctrl, ani_ctrl->mpk_p, ani_ctrl->mdl_no, 0); }
        if (flight_sw == 1) { PlyrFlashlight(1); }
    }
}

void PlyrNormalCtrl(void)
{
    if (plyr_wrk.move_lock_cnt != 0) { return; }
    switch (plyr_wrk.cmn_wrk.mode)
    {
    case 0: PlyrNModeCtrl(); break;
    case 5: PlyrFinderIn(); break;
    case 6: PlyrFinderCtrl(); break;
    case 7: PlyrFinderEnd(); break;
    case 9: return;
    default:
        if (plyr_wrk.cmn_wrk.mode == 2)
        {
            PRINT_WARNING("PMODE IS ILLEGAL %d", plyr_wrk.cmn_wrk.mode);
            plyr_wrk.cmn_wrk.mode = 0; PlyrNModeCtrl();
        }
        break;
    }
    PlyrFlashlight(1);
}

static u_char PlyrStickMoveOperate(void)
{
    switch (MioPan_InputGetStickMoveScheme())
    {
    case MIOPAN_MOVE_SCHEME_CAMERA: return 0;
    case MIOPAN_MOVE_SCHEME_TANK:   return 1;
    default:                        return opt_wrk.move_operate;
    }
}

static u_char PlyrDpadMoveOperate(void)
{
    switch (MioPan_InputGetDpadMoveScheme())
    {
    case MIOPAN_MOVE_SCHEME_CAMERA: return 0;
    case MIOPAN_MOVE_SCHEME_TANK:   return 1;
    default:                        return (opt_wrk.move_operate == 1) ? 1 : 0xff;
    }
}

static u_char plyr_move_operate_now;

u_char PlyrFinderAnaReplace(void)
{
    switch (MioPan_InputGetFinderAimStick())
    {
    case MIOPAN_FINDER_AIM_LEFT:  return 0;
    case MIOPAN_FINDER_AIM_RIGHT: return 1;
    default:                      return opt_wrk.ana_replace;
    }
}

static void PlyrMoveChkFirstPerson(MOVE_BOX *mb, float *tv, float rot)
{
    static float heading;
    MIOPAN_POSED(heading);
    float fr[4];

    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1800) != 0) { mb->rspd[1] = 0.0f; mb->mloop = 0.0f; }
    plyr_wrk.cmn_wrk.st.mvsta &= ~0x1e00;
    cam_cng_tm = 0;

    if (plyr_move_operate_now == 1 && rot != 10.0f)
    {
        float s = sinf(rot), c = cosf(rot);
        if (s > 0.38268343f)       { mb->rot[1] += 0.069813162f * MioPan_ForecastShare(); }
        else if (s < -0.38268343f) { mb->rot[1] -= 0.069813162f * MioPan_ForecastShare(); }
        RotLimitChk(&mb->rot[1]);
        rot = (c > 0.38268343f) ? 0.0f : ((c < -0.38268343f) ? 3.1415925f : 10.0f);
    }

    u_char no_move = PlyrMoveStaChk(rot);
    GetMoveSpeed(tv);
    if (rot != 10.0f)      { heading = rot; }
    else if (no_move != 0) { heading = 0.0f; }

    fr[0] = 0.0f; fr[1] = mb->rot[1] + heading; fr[2] = 0.0f; fr[3] = 0.0f;
    RotLimitChk(&fr[1]);
    RotFvector(fr, tv);
}

static void PlyrMoveChkRemakeExplore(MOVE_BOX *mb, float *tv, float rot)
{
    float fr[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1800) != 0) { mb->rspd[1] = 0.0f; mb->mloop = 0.0f; }
    plyr_wrk.cmn_wrk.st.mvsta &= ~0x1a00;
    cam_cng_tm = 0;

    u_char no_move = PlyrMoveStaChk(rot);
    GetMoveSpeed(tv);
    if (rot == 10.0f || no_move != 0)
    {
        RotFvector(mb->rot, tv);
        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;
        return;
    }

    fr[1] = rot + plyr_wrk.prot;
    RotLimitChk(&fr[1]);
    float diff = fr[1] - mb->rot[1];
    RotLimitChk(&diff);
    float step = ((GetPALMode() != 0) ? 0.36f : 0.30f) * MioPan_ForecastShare();

    RotFvector(fr, tv);
    if (fabsf(diff) > step)
    {
        mb->rot[1] += (diff >= 0.0f) ? step : -step;
        RotLimitChk(&mb->rot[1]);
        plyr_wrk.cmn_wrk.st.mvsta |= 0x400;
    }
    else
    {
        mb->rot[1] = fr[1];
        plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;
    }
}

static void PlyrMoveChkRemakeBackPedal(MOVE_BOX *mb, float *tv, float rot)
{
    float fr[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1800) != 0) { mb->rspd[1] = 0.0f; mb->mloop = 0.0f; }
    plyr_wrk.cmn_wrk.st.mvsta &= ~0x1e00;
    cam_cng_tm = 0;

    float diff = plyr_wrk.prot - mb->rot[1];
    RotLimitChk(&diff);
    float step = ((GetPALMode() != 0) ? 0.30f : 0.25f) * MioPan_ForecastShare();
    if (fabsf(diff) > step)
    {
        mb->rot[1] += (diff >= 0.0f) ? step : -step;
        RotLimitChk(&mb->rot[1]);
    }
    else { mb->rot[1] = plyr_wrk.prot; }

    u_char no_move = PlyrMoveStaChk(rot);
    GetMoveSpeed(tv);
    if (rot == 10.0f || no_move != 0) { RotFvector(mb->rot, tv); return; }

    fr[1] = plyr_wrk.prot + rot;
    RotLimitChk(&fr[1]);
    RotFvector(fr, tv);
}

static void PlyrNModeMove(void)
{
    float tv[4];
    plyr_wrk.prot = GetTrgtRotY(gra3dGetCamera()->matCoord[3], plyr_wrk.cmn_wrk.mbox.pos);
    _ClearVector(tv);
    PlyrDWalkTmCtrl(&plyr_wrk.cmn_wrk);

    if (FirstPersonViewActive() != 0)
    {
        FirstPersonLookCtrl();
        plyr_wrk.prot = plyr_wrk.cmn_wrk.mbox.rot[1];
    }
    else if (MioPan_RemakeCamViewActive() != 0)
    {
        plyr_wrk.prot = MioPan_RemakeCamGetYaw();
        cam_cng_tm    = 0;
        plyr_wrk.cmn_wrk.st.mvsta &= ~0x200;
    }
    else if (ThirdPersonViewActive() != 0)
    {
        ThirdPersonLookCtrl();
        plyr_wrk.prot = ThirdPersonGetYaw();
        cam_cng_tm    = 0;
        plyr_wrk.cmn_wrk.st.mvsta &= ~0x200;
    }

    const float rot = PlyrMovePad();
    if (FirstPersonViewActive() != 0)        { PlyrMoveChkFirstPerson(&plyr_wrk.cmn_wrk.mbox, tv, rot); }
    else if (MioPan_RemakeCamViewActive() != 0)
    {
        if (MioPan_RemakeCamShouldBackPedal() != 0) { PlyrMoveChkRemakeBackPedal(&plyr_wrk.cmn_wrk.mbox, tv, rot); }
        else                                        { PlyrMoveChkRemakeExplore(&plyr_wrk.cmn_wrk.mbox, tv, rot); }
    }
    else if (plyr_move_operate_now == 1 && ThirdPersonViewActive() == 0) { PlyrMoveChkV(&plyr_wrk.cmn_wrk.mbox, tv, rot); }
    else { PlyrMoveChk(&plyr_wrk.cmn_wrk.mbox, tv, rot); }

    PlyrPosSet(&plyr_wrk.cmn_wrk.mbox, tv);
}

void PlyrNModeCtrl(void)
{
    PlyrNModeMove();
    PlyrNAnimeCtrl();
    NearAllEneInfo(&plyr_wrk.cmn_wrk);
    PlyrSpotLightLookAt();
    PlyrKaidanLookAt();

    if (plyr_wrk.finder_lock_cnt == 0 && plyr_wrk.cmn_wrk.mode == 0 &&
        GetPlyrItemHaveNum(10) != 0 && *paddat[6] == 1 && *pushdat[6] > 7)
    {
        printf("finder in\n");
        SetPlyrFinderIn();
    }
}

void PlyrFModeMoveCtrl(void)
{
    float tv[4];
    plyr_wrk.cmn_wrk.st.mvsta &= ~0xf;
    if (plyr_wrk.cmn_wrk.st.cond != 1 && plyr_wrk.cmn_wrk.st.cond != 3)
    {
        _ClearVector(tv);
        PlyrMovePadFind(&plyr_wrk.cmn_wrk.mbox, tv);
        PlyrPosSet(&plyr_wrk.cmn_wrk.mbox, tv);
    }
}

void PlyrForecastMove(int steered)
{
    if (steered <= 0)
    {
        if (steered == 0) { PlyrMotionMovement(); }
        else              { PlyrFlashlight(0); }
        return;
    }
    if (plyr_wrk.move_lock_cnt != 0 || plyr_wrk.cmn_wrk.mode == 9) { return; }
    PlyrFlashlight(1);
    switch (plyr_wrk.cmn_wrk.mode)
    {
    case 0: PlyrNModeMove(); break;
    case 5: case 7: PlyrMotionMovement(); break;
    case 6: PlyrFModeMoveCtrl(); break;
    default: break;
    }
    PlyrFlashlight(1);
}

float PlyrMovePad(void) { return GetMovePad(0); }

void PlyrMoveChk(MOVE_BOX *mb, float *tv, float rot)
{
    static u_char ds[5];
    static float  rs[2];
    static float  keep_rot;
    static u_char no_rot_cng2;
    MIOPAN_POSED(ds); MIOPAN_POSED(rs); MIOPAN_POSED(keep_rot); MIOPAN_POSED(no_rot_cng2);

    float fr[4] = { 0 };
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1800) != 0)
    {
        ANI_CTRL *ani_ctrl = plyr_mdlGetANI_CTRL();
        if (ani_ctrl == 0 || motCheckInterp(ani_ctrl) != 0) { return; }
        mb->rot[1] += mb->rspd[1]; RotLimitChk(&mb->rot[1]); RotFvector(mb->rot, tv);
        if (mb->mloop > 1.0f) { mb->mloop -= 1.0f; return; }
        mb->rspd[1] = 0.0f; plyr_wrk.cmn_wrk.st.mvsta &= ~0x1800; return;
    }

    u_char no_move = PlyrMoveStaChk(rot);
    GetMoveSpeed(tv);
    PadInfoTmpSave(ds, pad[0].an_dir[0], rs, rot);
    float rcng = keep_rot - rs[0]; RotLimitChk(&rcng); rcng = fabsf(rcng);

    if (rot == 10.0f)
    {
        cam_cng_tm = 0; plyr_wrk.cmn_wrk.st.mvsta &= ~0x200; no_rot_cng2 = 0;
    }
    if (rot != 10.0f && cam_cng_tm != 0)
    {
        if (cam_cng_tm == (GetPALMode() != 0 ? 16 : 20)) { keep_rot = rs[0]; }
        mb->rspd[1] = 0.0f; RotFvector(mb->rot, tv); cam_cng_tm--;
        if (rcng < 1.5707961f) { if (cam_cng_tm == 0) { plyr_wrk.cmn_wrk.st.mvsta |= 0x200; } return; }
        cam_cng_tm = 0; plyr_wrk.cmn_wrk.st.mvsta &= ~0x200; return;
    }
    if (rot != 10.0f && (plyr_wrk.cmn_wrk.st.mvsta & 0x200) != 0 && rcng <= 0.34906581f)
    {
        no_rot_cng2 = 1; RotFvector(mb->rot, tv); return;
    }
    cam_cng_tm = 0;
    if (rot != 10.0f && ((rs[1] == rot && (plyr_wrk.cmn_wrk.st.mvsta & 0x400) == 0) || no_move != 0))
    {
        RotFvector(mb->rot, tv); return;
    }
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0xf) == 0) { RotFvector(mb->rot, tv); }
    plyr_wrk.cmn_wrk.st.mvsta &= ~0x200;
    if (rot == 10.0f) { return; }

    fr[1] = rot + plyr_wrk.prot; RotLimitChk(&fr[1]);
    rot = fr[1] - mb->rot[1]; RotLimitChk(&rot);
    float step = (GetPALMode() != 0) ? 0.33510315f : 0.27925265f;
    rcng = (rot <= 0.0f) ? (rot = fabsf(rot), -step) : step;

    if (rot > 2.356194f && no_rot_cng2 == 0)
    {
        CngPlyrRotRapid(mb, fr[1]);
        plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta & ~0x400) | (((plyr_wrk.cmn_wrk.st.mvsta & 1) == 0) ? 0x800 : 0x1000);
        RotLimitChk(&mb->rot[1]); RotFvector(mb->rot, tv); return;
    }
    RotFvector(fr, tv);
    if (rot > step) { mb->rot[1] += rcng; RotLimitChk(&mb->rot[1]); plyr_wrk.cmn_wrk.st.mvsta |= 0x400; return; }
    mb->rot[1] = fr[1]; plyr_wrk.cmn_wrk.st.mvsta &= ~0x400;
}

void PlyrMoveChkV(MOVE_BOX *mb, float *tv, float mrot)
{
    u_char dir = 0xff;
    float step = 0.069813162f;
    _ClearVector(tv);
    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1800) != 0)
    {
        ANI_CTRL *ani_ctrl = plyr_mdlGetANI_CTRL();
        if (ani_ctrl == 0 || motCheckInterp(ani_ctrl) != 0) { return; }
        mb->rot[1] += mb->rspd[1]; RotLimitChk(&mb->rot[1]); RotFvector(mb->rot, tv);
        if (mb->mloop > 1.0f) { mb->mloop -= 1.0f; return; }
        mb->rspd[1] = 0.0f; plyr_wrk.cmn_wrk.st.mvsta &= ~0x1800; return;
    }
    PlyrMoveStaChk(mrot);
    if (mrot != 10.0f)
    {
        dir = ConvertRot2Dir(mrot, 1);
        switch (dir)
        {
        case 1: case 2: case 3: mb->rot[1] += step; RotLimitChk(&mb->rot[1]); break;
        case 5: case 6: case 7: mb->rot[1] -= step; RotLimitChk(&mb->rot[1]); break;
        case 4:
            CngPlyrRotRapid(mb, mb->rot[1] + 3.1415925f);
            plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta & ~0x400) | (((plyr_wrk.cmn_wrk.st.mvsta & 1) == 0) ? 0x800 : 0x1000);
            RotLimitChk(&mb->rot[1]); RotFvector(mb->rot, tv); break;
        default: break;
        }
    }
    if (dir < 2 || dir == 7 || (plyr_wrk.cmn_wrk.st.mvsta & 1) != 0 || (plyr_wrk.cmn_wrk.st.mvsta & 8) != 0)
    {
        GetMoveSpeed(tv); RotFvector(mb->rot, tv);
    }
}

void PlyrMovePadFind(MOVE_BOX *mb, float *tv)
{
    static const u_char anime_tbl[4] = { 2, 3, 4, 5 };
    u_char anime_no = plyr_wrk.anime_no;
    if (plyr_wrk.finder_tm != 0) { return; }
    float rot = GetMovePad(1);
    if (rot == 10.0f) { anime_no = 0; }
    else
    {
        u_int ftype = GetPlyrFtype() & 0xff; if (ftype == 4) { ftype = 0; }
        plyr_wrk.cmn_wrk.st.mvsta |= 4;
        plyr_wrk.spd[2] = (GetPALMode() != 0) ? (10.5f * 1.2f) : 10.5f;
        tv[0] = plyr_wrk.spd[2] * sinf(rot); tv[2] = plyr_wrk.spd[2] * cosf(rot);
        RotFvector(mb->rot, tv);
        if (anime_tbl[0] != plyr_wrk.anime_no && anime_tbl[1] != plyr_wrk.anime_no &&
            anime_tbl[2] != plyr_wrk.anime_no && anime_tbl[3] != plyr_wrk.anime_no) { anime_no = anime_tbl[ftype]; }
    }
    if (plyr_wrk.anime_no != anime_no) { SetPlyrAnime(anime_no, 10); }
}

float GetMovePad(u_char id)
{
    float rot = 10.0f;
    if (id == 0)
    {
        const u_char stick_op = PlyrStickMoveOperate();
        const u_char dpad_op = PlyrDpadMoveOperate();
        if (dpad_op != 0xff)
        {
            u_int dir = 0xff;
            if (*paddat[9] != 0) { dir = 4; }
            else if ((dpad_op == 1) ? (*paddat[8] == 1) : (*paddat[8] != 0)) { dir = 0; }
            if (*paddat[11] != 0) { dir = (dir == 0xff) ? 2 : (dir + 2) / 2; }
            else if (*paddat[10] != 0) { dir = (dir == 0xff) ? 6 : (((dir == 0) ? 8 : dir) + 6) / 2; }
            if (dir != 0xff) { rot = (float)dir * 0.78539813f - 3.1415925f; plyr_move_operate_now = dpad_op; }
        }
        if (pad[0].id == 'y' && pad[0].an_dir[0] != 0xff) { plyr_move_operate_now = stick_op; return pad[0].an_rot[0]; }
        if (rot == 10.0f && (dpad_op == 0xff || dpad_op == stick_op)) { plyr_move_operate_now = stick_op; }
        return rot;
    }
    const u_char ana_replace = PlyrFinderAnaReplace();
    if (ana_replace == 1) { if (pad[0].an_dir[0] != 0xff) { return pad[0].an_rot[0]; } }
    else                  { if (pad[0].an_dir[1] != 0xff) { return pad[0].an_rot[1]; } }
    return rot;
}

u_char PlyrMoveStaChk(float pad_chk)
{
    u_long mv = 0;
    u_char no_move = 0;
    if (((plyr_wrk.cmn_wrk.st.mvsta & 0xf) == 0 && *paddat[4] == 1) ||
        ((plyr_wrk.cmn_wrk.st.mvsta & 0xf) != 0 && *paddat[4] != 0))
    {
        mv = 1;
        if (pad_chk == 10.0f) { no_move = 1; }
    }
    else if (pad_chk != 10.0f && PlyrLeverInputChk() != 0) { mv = 2; }

    if (plyr_wrk.cmn_wrk.st.dwalk_tm != 0) { mv = (mv == 0) ? 0x100 : 0x108; }
    plyr_wrk.cmn_wrk.st.mvsta = (plyr_wrk.cmn_wrk.st.mvsta & ~0x10f) | mv;
    return no_move;
}

u_int PlyrLeverInputChk(void)
{
    u_int ret = (*paddat[9] != 0 || *paddat[8] != 0 || *paddat[10] != 0 || *paddat[11] != 0) ? 1 : 0;
    if (pad[0].id == 'y')
    {
        u_char dx = ((pad[0].analog[2] & 0x80) == 0) ? (u_char)(0x7f - pad[0].analog[2]) : (u_char)(pad[0].analog[2] + 0x80);
        u_char dy = ((pad[0].analog[3] & 0x80) == 0) ? (u_char)(0x7f - pad[0].analog[3]) : (u_char)(pad[0].analog[3] + 0x80);
        u_int len = (u_int)GetDist((float)dx, (float)dy) & 0xff;
        if (len > 0x31) { ret = 1; }
        if (len > 0x7e) { ret = 2; }
    }
    return ret;
}

void GetMoveSpeed(float *tv)
{
    if (plyr_wrk.cmn_wrk.mode == 2) { return; }
    tv[0] = plyr_wrk.spd[0];
    tv[2] = (plyr_wrk.cmn_wrk.mode != 8 && debug_var.hi_spd != 0) ? (plyr_wrk.spd[2] * 4.0f) : plyr_wrk.spd[2];
}

void PlyrPosSet(MOVE_BOX *mb, float *tv)
{
    g3dxVu0CopyVector(mb->bpos, mb->pos);
    g3dxVu0CopyVector(mb->bmv, mb->mv);
    g3dxVu0CopyVector(mb->mv, tv);
    sceVu0AddVector(mb->pos, mb->pos, tv);
    MapHitCheck(plyr_wrk.cmn_wrk.mbox.pos, plyr_wrk.cmn_wrk.mbox.pos,
                plyr_wrk.cmn_wrk.mbox.bpos, plyr_wrk.hit_rad, plyr_wrk.cmn_wrk.floor);
    PlyrHeightCtrl(tv);
}

void PlyrHeightCtrl(float *tv)
{
    int area_no = MhCtlGetRoomNo(plyr_wrk.cmn_wrk.floor, plyr_wrk.cmn_wrk.mbox.pos);
    if (area_no >= 0 && GetPlyrAreaNo() != area_no) { SetPlyrAreaNo(area_no); }
    MhCtlGetMapHeight(tv, plyr_wrk.cmn_wrk.mbox.pos, plyr_wrk.cmn_wrk.pr_info.area_no, 1);
    plyr_wrk.cmn_wrk.mbox.pos[1] = tv[1];
    u_int room_id = GetRoomLabel(GetPlyrAreaNo(), plyr_wrk.cmn_wrk.floor, plyr_wrk.cmn_wrk.mbox.pos);
    if (room_id != 0xffffffff && room_id != plyr_wrk.cmn_wrk.pr_info.room_id)
    {
        plyr_wrk.cmn_wrk.pr_info.room_old = plyr_wrk.cmn_wrk.pr_info.room_id;
        SetPlyrRoomID(room_id);
    }
}

void PadInfoTmpSave(u_char *dir_save, u_char dir_now, float *rot_save, float rot_now)
{
    if (MioPan_StepFrame() == 0 && MioPan_Forecasting() == 0) { return; }
    for (u_int i = 4; i != 0; i--) { dir_save[i] = dir_save[i - 1]; }
    for (u_int i = 1; i != 0; i--) { rot_save[i] = rot_save[i - 1]; }
    dir_save[0] = dir_now;
    rot_save[0] = rot_now;
}

void CngPlyrRotRapid(MOVE_BOX *mb, float rot0)
{
    float diff = rot0 - mb->rot[1];
    switch (GetPlyrFtype())
    {
    case 0: case 3: case 4: if (diff < 0.0f) { diff += 6.283185f; } break;
    case 1: case 2:         if (diff > 0.0f) { diff -= 6.283185f; } break;
    default: break;
    }
    float frames = (GetPALMode() != 0) ? 10.833334f : 13.0f;
    mb->mloop = frames;
    mb->rspd[1] = diff / frames;
}

void PlyrNAnimeCtrl(void)
{
    static const u_int psta_chk_tbl[10] = { 0x1000, 0x40, 0x80, 0x10, 0x20, 1, 1, 2, 4, 8 };
    static const u_char pmani_no_tbl[10][4] = {
        { 0x41, 0x42, 0x42, 0x41 }, { 0x14, 0x15, 0x14, 0x15 },
        { 0x16, 0x17, 0x16, 0x17 }, { 0x10, 0x11, 0x10, 0x11 },
        { 0x12, 0x13, 0x12, 0x13 }, { 0x06, 0x07, 0x08, 0x09 },
        { 0x0c, 0x0d, 0x0e, 0x0f }, { 0x02, 0x03, 0x04, 0x05 },
        { 0x02, 0x03, 0x04, 0x05 }, { 0x0a, 0x0b, 0x0a, 0x0b }
    };
    u_int anime_no = 0, idx = 0;
    if (plyr_wrk.cmn_wrk.mode == 9) { return; }

    if ((plyr_wrk.cmn_wrk.st.mvsta & 0x10ff) != 0)
    {
        if ((plyr_wrk.cmn_wrk.st.mvsta & 0x1000) == 0)
        {
            for (idx = 1; idx < 10; idx++) { if ((plyr_wrk.cmn_wrk.st.mvsta & psta_chk_tbl[idx]) != 0) { break; } }
        }
        if (PlyrOutsideCheck() != 0 && idx < 10 && psta_chk_tbl[idx] == 1) { idx++; }
        if (idx < 10 && (pmani_no_tbl[idx][0] == plyr_wrk.anime_no || pmani_no_tbl[idx][1] == plyr_wrk.anime_no ||
                         pmani_no_tbl[idx][2] == plyr_wrk.anime_no || pmani_no_tbl[idx][3] == plyr_wrk.anime_no))
        {
            anime_no = plyr_wrk.anime_no;
        }
        else
        {
            u_int ftype = GetPlyrFtype() & 0xff; if (ftype == 4) { ftype = 0; }
            anime_no = (idx < 10) ? pmani_no_tbl[idx][ftype] : plyr_wrk.anime_no;
        }
    }
    if (anime_no == 0 && GetSynchroModeFlg() == 0) { anime_no = ((u_short)(plyr_wrk.cmn_wrk.st.hp - 1) < 1200); }
    if (plyr_wrk.anime_no != anime_no) { SetPlyrAnime((u_char)anime_no, 10); }
}

void PlyrMotionMovement(void)
{
    float tv[4];
    _ClearVector(tv);
    PlyrMoveChk(&plyr_wrk.cmn_wrk.mbox, tv, 10.0f);
    PlyrPosSet(&plyr_wrk.cmn_wrk.mbox, tv);
    PlyrFlashlight(0);
}

int PlayerGameOver(void)
{
    return (plyr_wrk.move_lock_cnt == 0 && plyr_wrk.cmn_wrk.mode == 9) ? PlyrDead() : 0;
}

int CEneTracer::Init(void)
{
    char cPrev = mTraceEne;
    mWaitCnt = 0; mTraceEne = ENE_TRACER_NONE; mTraceEneAdd = 0;
    _ClearVector(plyr_wrk.cmn_wrk.mbox.rspd);
    plyr_wrk.cmn_wrk.st.sta &= ~0x40000;
    return cPrev != ENE_TRACER_NONE;
}

void CEneTracer::Req(int iEneNo, int iFrame)
{
    if (mWaitCnt == 0) { mWaitCnt = (short)iFrame; }
    mTraceEne = (char)iEneNo; mTraceEneAdd = 0;
}

void GetCenterPoint(float *center, float *t1, float *t2)
{
    center[0] = (t1[0] + t2[0]) * 0.5f;
    center[1] = (t1[1] + t2[1]) * 0.5f;
    center[2] = (t1[2] + t2[2]) * 0.5f;
    center[3] = 1.0f;
}

MIOPAN_POSED(plyr_wrk);
MIOPAN_POSED(debug_var);
MIOPAN_POSED(cam_cng_tm);
MIOPAN_POSED(plyr_move_operate_now);