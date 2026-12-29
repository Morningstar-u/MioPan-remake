// FILE: ingame/camera/map_camera.c

#include "map_camera.h"

#include "event_camera.h"
#include "finder_camera.h"
#include "first_person_camera.h"
#include "third_person_camera.h"

#include "../../common/utility.h"
#include "../../common/variable.h"
#include "../../graphics/effect/effect.h"
#include "../../graphics/effect/effect_sub.h"
#include "../../graphics/graph3d/g3ddbg.h"
#include "../../graphics/graph3d/gra3d.h"
#include "../../graphics/graph3d/g3dxVu0.h"
#include "../../main/gphase.h"
#include "../../ingame/enemy/enemy.h"
#include "../../ingame/enemy/fene_entry.h"
#include "../../ingame/event/prg/ev_macro.h"
#include "../../ingame/map/MapLoad.h"
#include "../../ingame/map/RegDat.h"
#include "../../ingame/map/map_rectangle.h"
#include "../../ingame/photo/freq_camera.h"
#include "../../ingame/photo/m_plyr_camera.h"
#include "../../ingame/plyr/player.h"
#include "../../ingame/plyr/unit_ctl.h"
#include "../../miopan/gameplay/miopan_remake_camera.h"
#include "../../miopan/io/miopan_input.h"
#include "../../miopan/io/miopan_touch_controls.h"
#include "../../miopan/os/miopan_forecast.h"
#include "../../miopan/os/miopan_redraw.h"
#include "../../miopan/rendering/miopan_scenery.h"
#include "../../system/eeiop/cddat.h"
#include "../../system/eeiop/snd_util.h"
#include "../../system/os/system.h"
#include "../../system/pad/pad.h"

#include <libvu0.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>

#define PLST_BATTLE              0x20
#define PLMODE_FINDER_IN         5
#define PLMODE_FINDER            6
#define PLMODE_FINDER_OUT        7
#define PLMODE_DOOR              8
#define APPROACH_MOVE_FRAME_NTSC 20.0f
#define APPROACH_MOVE_FRAME_PAL  16.666666f

typedef struct
{
    int EventCamFlg;
    int SpecialCamFlg;
    int RoomNo;
    const float (*pFinCamTarget)[3];
    void *pRectStat;
    int CamDataType;
    int BattleCamAccept;
    int RectCamLastTime;
    int CamTarget;
} MAP_CAMERA_CTRL;

typedef struct
{
    float Power[2];
    int   Counter;
    int   AllTime;
    short RequestFlg;
    short LoopNum;
} QUAKE_CAMERA_CTRL;

typedef struct
{
    int   mode;
    int   crossfade;
    float cnt;
    int   flow;
    float offy;
    float dist;
    float offy2;
    float ipos[4];
    float pmv[4];
    float npos[4];
    float imv[4];
    float inpos[4];
    float trot[4];
    float NeckInitVector[4];
    float PosInitVector[4];
    ENE_WRK *pEneWrk;
} APPROACH_CAMERA;

u_short fior_tm;
u_short ori_fior_tm;

static MAP_CAMERA_CTRL   map_camera_ctrl;
static APPROACH_CAMERA   app_camera;
static QUAKE_CAMERA_CTRL QuakeCameraCtrl;

static GRA3DCAMERA s_remake_game_camera;
static int         s_remake_game_camera_held;
static int         s_remake_touch_init;
static int         s_remake_prev_mode;

static void MapCamNormalCameraCtrl(int RectCamFlg);
static void MapCamSpCameraCtrl(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position);
static void MapCamSpCameraDiagonal(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position);
static void MapCamSpCameraParallel(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position);
static void MapCamGetPerpendicularNode(float *Node, float *Line0, float *Line1, float *Point);
static void MapCamRectangleCameraCtrl(PLCMN_WRK *pPlayerCmnWrk, int DataType, int RectCamFlg);
static void MapCamSetFovRoll(void);
static void MapCamTypeFix(void);
static void MapCamTypePositionFollow(int init);
static void MapCamTypeTargetFollow(int init);
static void MapCamTypePositionTargetFollow(int init);
static void MapCamTypeTargetFollowYFix(int init);
static void MapCamTypePositionFollowYFix(int init);
static void FinderInOverRapCtrl(void);
static int  MapCamCalcFollowPointWithMargin(float *NextPos, const float *TargetPos,
                                            const float *NowPos, float margin);
static void MapCamUpdateRoomNo(MAP_CAMERA_CTRL *pMcCtrl);
static void PlyrApproachCameraCtrl(int RectCamFlg);
static int  PlyrShoulderCameraTypeGet(int ModelNo);
static void PlyrShoulderCameraPositionGet(float *Position, int Type);
static void PlyrShoulderCameraSet(float *Position, float *Target);
static void QuakeCameraInit(void);
static int  QuakeCameraMain(void);

static void RemakeCameraRestore(void)
{
    if (s_remake_game_camera_held != 0)
    {
        *gra3dGetCamera() = s_remake_game_camera;
        s_remake_game_camera_held = 0;
    }
}

static void RemakeCameraYield(void)
{
    if (s_remake_game_camera_held != 0)
    {
        gra3dcamSetRoll(0.0f);
        s_remake_game_camera_held = 0;
    }
    MioPan_RemakeCamYield();
    s_remake_prev_mode = (int)plyr_wrk.cmn_wrk.mode;
}

static int RemakeFindBestGhost(float out_pos[3], float *out_dist_m, float scale)
{
    float best_d = 99999.0f;
    int   best_i = -1;
    int   i;

    for (i = 0; i < ENE_WRK_MAX; i++)
    {
        if (ene_wrk[i].status != ENE_STATUS_ACT)  { continue; }
        if (ene_wrk[i].st.hp == 0)                { continue; }
        if ((ene_wrk[i].st.sta & 0x1000000) != 0) { continue; }
        if (ene_wrk[i].tr_rate == 0)              { continue; }
        if ((ene_wrk[i].attr & 0x80) != 0)        { continue; }

        float d = GetDistV(plyr_wrk.cmn_wrk.mbox.pos, ene_wrk[i].mpos.p0);
        if (d < best_d)
        {
            best_d = d;
            best_i = i;
        }
    }

    if (best_i >= 0)
    {
        out_pos[0]  = ene_wrk[best_i].mpos.p0[0];
        out_pos[1]  = ene_wrk[best_i].mpos.p0[1];
        out_pos[2]  = ene_wrk[best_i].mpos.p0[2];
        *out_dist_m = best_d / scale;
        return 1;
    }
    return 0;
}

static void RemakeCameraCtrl(int may_take, const MAP_CAMERA_CTRL *pMcCtrl, int walks_under_event)
{
    MioPan_RemakeCamConfig cfg;
    MioPan_RemakeCamInput  in;
    MioPan_RemakeCamOutput out;
    MioPan_TouchState      touch;
    float mouse_yaw = 0.0f, mouse_pitch = 0.0f;
    float stick_lx = 0.0f, stick_ly = 0.0f, stick_rx = 0.0f, stick_ry = 0.0f;
    int   has_mouse = 0, want_classic = 0;
    const float deg_to_rad = 3.14159265358979323846f / 180.0f;
    const int   pal  = (GetPALMode() != 0);
    const int   mode = (int)plyr_wrk.cmn_wrk.mode;

    if (s_remake_touch_init == 0)
    {
        MioPan_TouchInit();
        s_remake_touch_init = 1;
    }

    MioPan_RemakeCamGetConfig(&cfg);
    if (MioPan_RemakeCamEnabled() == 0 || FirstPersonEnabled() != 0 ||
        GetSynchroModeFlg() != 0 || may_take == 0)
    {
        RemakeCameraYield();
        return;
    }

    MioPan_SceneryGather();
    s_remake_game_camera = *gra3dGetCamera();
    s_remake_game_camera_held = 1;

    memset(&touch, 0, sizeof(touch));
    if (MioPan_Forecasting() == 0) { MioPan_TouchConsumeFrame(&touch); }

    MioPan_InputRequestWalkLook();
    has_mouse = (MioPan_InputMouseLook(&mouse_yaw, &mouse_pitch) != 0);

    if (pad[0].id == 0x79)
    {
        stick_rx = ((float)pad[0].analog[0] - 128.0f) / 127.0f;
        stick_ry = -((float)pad[0].analog[1] - 128.0f) / 127.0f;
        if (opt_wrk.view_vertical == 1) { stick_ry = -stick_ry; }
        stick_lx = ((float)pad[0].analog[2] - 128.0f) / 127.0f;
        stick_ly = -((float)pad[0].analog[3] - 128.0f) / 127.0f;
    }

    if (cfg.hybrid_mode != MIOPAN_REMAKE_HYBRID_FREE)
    {
        if (cfg.preserve_special_cam != 0 && pMcCtrl->CamDataType == 9) { want_classic = 1; }
        if (cfg.preserve_battle_cam  != 0 && pMcCtrl->CamDataType == 8) { want_classic = 1; }
        if (MioPan_RemakeCamIsClassicScare(pMcCtrl->RoomNo, pMcCtrl->CamDataType, pMcCtrl->pRectStat) != 0)
        {
            want_classic = 1;
        }
        if (pMcCtrl->EventCamFlg != 0 && walks_under_event == 0 && EventCameraGetDoor() == -1)
        {
            want_classic = 1;
        }
    }

    memset(&in, 0, sizeof(in));
    const float scale = (cfg.world_units_per_metre > 1.0f) ? cfg.world_units_per_metre : 475.0f;
    in.dt                    = pal ? (1.0f / 50.0f) : (1.0f / 60.0f);
    in.tick_rate_hz          = pal ? 25.0f : 30.0f;
    in.player_pos[0]         = plyr_wrk.cmn_wrk.mbox.pos[0];
    in.player_pos[1]         = plyr_wrk.cmn_wrk.mbox.pos[1];
    in.player_pos[2]         = plyr_wrk.cmn_wrk.mbox.pos[2];
    in.player_prev_pos[0]    = plyr_wrk.cmn_wrk.mbox.bpos[0];
    in.player_prev_pos[1]    = plyr_wrk.cmn_wrk.mbox.bpos[1];
    in.player_prev_pos[2]    = plyr_wrk.cmn_wrk.mbox.bpos[2];
    in.has_prev_pos          = 1;
    in.player_mv[0]          = plyr_wrk.cmn_wrk.mbox.mv[0];
    in.player_mv[1]          = plyr_wrk.cmn_wrk.mbox.mv[1];
    in.player_mv[2]          = plyr_wrk.cmn_wrk.mbox.mv[2];
    in.player_bmv[0]         = plyr_wrk.cmn_wrk.mbox.bmv[0];
    in.player_bmv[1]         = plyr_wrk.cmn_wrk.mbox.bmv[1];
    in.player_bmv[2]         = plyr_wrk.cmn_wrk.mbox.bmv[2];
    in.player_yaw_rad        = plyr_wrk.cmn_wrk.mbox.rot[1];
    in.move_stick_x          = (fabsf(touch.move_x) > fabsf(stick_lx)) ? touch.move_x : stick_lx;
    in.move_stick_y          = (fabsf(touch.move_y) > fabsf(stick_ly)) ? touch.move_y : stick_ly;
    in.lateral_input         = in.move_stick_x;
    in.look_delta_yaw_rad    = touch.look_delta_yaw + (has_mouse ? mouse_yaw : 0.0f);
    in.look_delta_pitch_rad  = touch.look_delta_pitch + (has_mouse ? mouse_pitch : 0.0f);
    in.stick_look_x          = stick_rx;
    in.stick_look_y          = stick_ry;
    in.is_manual_touch_or_mouse = (touch.look_finger_down != 0 || has_mouse) ? 1 : 0;
    in.is_sprinting          = ((plyr_wrk.cmn_wrk.st.mvsta & 0x1) != 0);
    in.is_damaged_walk       = ((plyr_wrk.cmn_wrk.st.mvsta & 0x108) != 0);
    in.is_low_hp             = ((unsigned short)(plyr_wrk.cmn_wrk.st.hp - 1) < 1200);
    in.is_stairs_up          = ((plyr_wrk.cmn_wrk.st.mvsta & 0x50) != 0 ||
                                (plyr_wrk.anime_no >= 0x10 && plyr_wrk.anime_no <= 0x11) ||
                                (plyr_wrk.anime_no >= 0x14 && plyr_wrk.anime_no <= 0x15));
    in.is_stairs_down        = ((plyr_wrk.cmn_wrk.st.mvsta & 0xa0) != 0 ||
                                (plyr_wrk.anime_no >= 0x12 && plyr_wrk.anime_no <= 0x13) ||
                                (plyr_wrk.anime_no >= 0x16 && plyr_wrk.anime_no <= 0x17));
    in.is_dodging            = ((plyr_wrk.cmn_wrk.st.sta & 0x10000L) != 0 ||
                                plyr_wrk.anime_no == 0x3a || plyr_wrk.anime_no == 0x3b);
    in.is_hit_flinch         = ((unsigned char)(mode - 1) < 4);
    in.hit_dmg_type          = (int)plyr_wrk.cmn_wrk.st.dmg_type;
    in.is_poisoned           = (plyr_wrk.cmn_wrk.st.cond == 2);
    in.is_in_battle          = ((plyr_wrk.cmn_wrk.st.sta & PLST_BATTLE) != 0);
    in.is_obscura_mode       = (mode == PLMODE_FINDER);
    in.is_obscura_raising    = (mode == PLMODE_FINDER_IN);
    in.is_obscura_lowering   = (mode == PLMODE_FINDER_OUT ||
                                (s_remake_prev_mode == PLMODE_FINDER && mode != PLMODE_FINDER));
    in.is_door_mode          = (mode == PLMODE_DOOR);
    in.use_scenery_cast      = 1;
    in.obscura_fov_scale     = m_plyr_camera.GetFOVRate();
    in.reset_requested       = ((pad[0].one & 0x0400) != 0);
    in.forecast_share        = MioPan_ForecastShare();
    in.is_forecasting        = MioPan_Forecasting();
    in.has_active_ghost      = RemakeFindBestGhost(in.ghost_world_pos, &in.nearest_ghost_dist_m, scale);

    in.has_ps2_cam        = 1;
    in.want_ps2_classic   = want_classic;
    in.force_snap_classic = (cfg.hybrid_mode == MIOPAN_REMAKE_HYBRID_INSTANT || cfg.force_classic_now != 0);
    in.ps2_eye[0]         = s_remake_game_camera.matCoord[3][0];
    in.ps2_eye[1]         = s_remake_game_camera.matCoord[3][1];
    in.ps2_eye[2]         = s_remake_game_camera.matCoord[3][2];
    in.ps2_target[0]      = s_remake_game_camera.vTarget[0];
    in.ps2_target[1]      = s_remake_game_camera.vTarget[1];
    in.ps2_target[2]      = s_remake_game_camera.vTarget[2];
    in.ps2_roll_rad       = gra3dcamGetRoll();
    in.ps2_fov_deg        = gra3dcamGetFov() / deg_to_rad;

    MioPan_RemakeCamUpdate(&in, &out);
    MioPan_RemakeCamSetViewActive(1);

    {
        const float freq_y = GetFreqCamera();
        float eye[4]    = {out.eye[0],    out.eye[1]    + freq_y, out.eye[2],    1.0f};
        float target[4] = {out.target[0], out.target[1] + freq_y, out.target[2], 1.0f};
        gra3dcamSetPosition(eye);
        gra3dcamSetTarget(target, 1);
        gra3dcamSetRoll(out.roll_rad);
        gra3dcamSetFov(out.fov_deg * deg_to_rad);
        gra3dApplyCamera(NULL, 0); /* bFixup = 0 keeps roll tilt alive */
    }

    s_remake_prev_mode = mode;
}
static int PlayerWalksUnderEventCamera(void)
{
    const int need = 6;
    static int free_frames;
    static int passed_over;
    MIOPAN_POSED(free_frames);
    MIOPAN_POSED(passed_over);

    const int request = EventCameraGetRequestNo();

    if (GPhaseIsActive(GID_STORY_NORMAL) != 0 && plyr_wrk.move_lock_cnt == 0)
    {
        free_frames += free_frames < need ? 1 : 0;
    }
    else if (GPhaseIsActive(GID_EVENTMSG_DISP) != 0 || plyr_wrk.move_lock_cnt != 0)
    {
        free_frames = 0;
    }

    if (map_camera_ctrl.EventCamFlg == 0) { passed_over = 0; }
    else if (free_frames >= need)         { passed_over = request; }

    return passed_over == request;
}

void CameraMain(void)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    int RectCamFlg = pMcCtrl->RectCamLastTime;
    pMcCtrl->RectCamLastTime = 0;

    if (pMcCtrl->pFinCamTarget != 0)
    {
        gra3dcamSetTarget((float *)*pMcCtrl->pFinCamTarget, 1);
        gra3dApplyCamera(0, 1);
        FirstPersonCameraYield();
        ThirdPersonCameraYield();
        RemakeCameraYield();
    }
    else
    {
        if (plyr_wrk.cmn_wrk.mode == PLMODE_FINDER_IN)
        {
            FinderInCameraCtrl();
        }
        else if (plyr_wrk.cmn_wrk.mode == PLMODE_FINDER)
        {
            FinderModeCameraCtrl();
            FirstPersonFinderCtrl();
            ThirdPersonCameraYield();
            RemakeCameraYield();
        }
        else
        {
            FirstPersonCameraRestore();
            ThirdPersonCameraRestore();
            RemakeCameraRestore();

            if (app_camera.mode != MAP_CAM_MODE_NORMAL)
            {
                PlyrApproachCameraCtrl(RectCamFlg);
            }
            else
            {
                MapCamNormalCameraCtrl(RectCamFlg);
            }

            {
                const int walks    = PlayerWalksUnderEventCamera();
                const int may_take = app_camera.mode == MAP_CAM_MODE_NORMAL &&
                                     pMcCtrl->CamTarget == 0 &&
                                     (pMcCtrl->EventCamFlg == 0 || walks != 0 ||
                                      EventCameraGetDoor() != -1);

                if (MioPan_RemakeCamEnabled() != 0 && FirstPersonEnabled() == 0)
                {
                    ThirdPersonCameraYield();
                    RemakeCameraCtrl(app_camera.mode == MAP_CAM_MODE_NORMAL &&
                                     pMcCtrl->CamTarget == 0,
                                     pMcCtrl, walks);
                }
                else
                {
                    RemakeCameraYield();
                    FirstPersonCameraCtrl(may_take);
                    ThirdPersonCameraCtrl(may_take != 0 &&
                                          (pMcCtrl->EventCamFlg == 0 ||
                                           plyr_wrk.cmn_wrk.mode != PLMODE_DOOR));
                }
            }
        }
    }

    if (MioPan_Forecasting() != 0) { return; }
    if (QuakeCameraCtrl.RequestFlg != 0) { QuakeCameraMain(); }
    FinderInOverRapCtrl();
}

void CameraMainInit(void)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    pMcCtrl->EventCamFlg     = 0;
    pMcCtrl->SpecialCamFlg   = 0;
    pMcCtrl->RoomNo          = -1;
    pMcCtrl->pFinCamTarget   = 0;
    pMcCtrl->pRectStat       = 0;
    pMcCtrl->CamDataType     = -1;
    pMcCtrl->BattleCamAccept = 0;
    pMcCtrl->RectCamLastTime = 0;
    pMcCtrl->CamTarget       = 0;
    memset(&app_camera, 0, sizeof(APPROACH_CAMERA));
    QuakeCameraInit();
}

void MapCamSetEventCameraFlg(int Flg)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    if (Flg != 0) { pMcCtrl->EventCamFlg = 1; }
    else
    {
        pMcCtrl->EventCamFlg = 0;
        EventCameraInitCtrlReq();
    }
}

int MapCamGetEventCameraFlg(void) { return map_camera_ctrl.EventCamFlg; }

static void MapCamNormalCameraCtrl(int RectCamFlg)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    MDAT_CAM_SP *pCamSp;
    MB_OUT_RECT *pRect;
    PLCMN_WRK *pPlayerCmnWrk;
    int GetCamDataType;

    if (pMcCtrl->EventCamFlg != 0)
    {
        if (EventCameraMain() != 0) { pMcCtrl->EventCamFlg = 0; }
        return;
    }

    GetCamDataType = -1;
    pPlayerCmnWrk = (pMcCtrl->CamTarget == 0) ? &plyr_wrk.cmn_wrk : &sis_wrk.cmn_wrk;

    if ((plyr_wrk.cmn_wrk.st.sta & PLST_BATTLE) != 0)
    {
        if (MrecCheckHitRect(pPlayerCmnWrk->floor, pPlayerCmnWrk->mbox.pos, 8) != 0)
        {
            if (pMcCtrl->BattleCamAccept != 0) { GetCamDataType = 8; }
        }
        else { pMcCtrl->BattleCamAccept = 1; }
    }
    else { pMcCtrl->BattleCamAccept = 0; }

    if (GetCamDataType == -1)
    {
        if (pMcCtrl->CamDataType != -1 &&
            MrecCheckOnSameCamRect(pMcCtrl->pRectStat, pPlayerCmnWrk->floor,
                                   pPlayerCmnWrk->mbox.pos, pMcCtrl->CamDataType) != 0)
        {
            GetCamDataType = pMcCtrl->CamDataType;
        }
        else
        {
            if (MioPan_Forecasting() == 0) { fene_entry.CamChangeFlg(1); }
            GetCamDataType = MrecCheckHitRect(pPlayerCmnWrk->floor, pPlayerCmnWrk->mbox.pos, 9) ? 9 : 1;
        }
    }

    if (GetCamDataType == 9)
    {
        if (pMcCtrl->SpecialCamFlg == 0) { MapCamUpdateRoomNo(pMcCtrl); }
        pMcCtrl->SpecialCamFlg = 1;
        pCamSp = MrecGetCameraSpInfo(&pRect, pMcCtrl->pRectStat,
                                     pPlayerCmnWrk->floor, pPlayerCmnWrk->mbox.pos);
        if (pCamSp == 0 || pRect == 0)
        {
            G3DWARNING(pRect, "");
            G3DWARNING(pCamSp, "");
            return;
        }
        MapCamSpCameraCtrl(pCamSp, pRect, pPlayerCmnWrk->mbox.pos);
        pMcCtrl->pRectStat = pCamSp;
    }
    else
    {
        if (pMcCtrl->SpecialCamFlg == 1) { MapCamUpdateRoomNo(pMcCtrl); }
        pMcCtrl->SpecialCamFlg = 0;
        MapCamRectangleCameraCtrl(pPlayerCmnWrk, GetCamDataType, RectCamFlg);
        pMcCtrl->pRectStat = MrecGetCameraInfo();
    }

    pMcCtrl->CamDataType = GetCamDataType;
}

static void MapCamSpCameraCtrl(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position)
{
    if (pCamSp != 0 && pRect != 0)
    {
        MapCamUpdateRoomNo(&map_camera_ctrl);
        if (pCamSp->type == 0) { MapCamSpCameraParallel(pCamSp, pRect, Position); }
        else                   { MapCamSpCameraDiagonal(pCamSp, pRect, Position); }
    }
}

static void MapCamSpCameraDiagonal(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    float CamPosition[4], CamTarget[4], Node0[4], Node1[4];
    float Point0[4], Point1[4], Point2[4], Point3[4];
    float Length02, Length13, Influence0, Influence1, Influence2, Influence3;
    if (pCamSp == 0 || pRect == 0) { return; }

    Point0[0] = pRect->vec[0][0]; Point0[1] = 0.0f; Point0[2] = pRect->vec[0][2]; Point0[3] = 1.0f;
    Point1[0] = pRect->vec[1][0]; Point1[1] = 0.0f; Point1[2] = pRect->vec[1][2]; Point1[3] = 1.0f;
    Point2[0] = pRect->vec[2][0]; Point2[1] = 0.0f; Point2[2] = pRect->vec[2][2]; Point2[3] = 1.0f;
    Point3[0] = pRect->vec[3][0]; Point3[1] = 0.0f; Point3[2] = pRect->vec[3][2]; Point3[3] = 1.0f;

    MapCamGetPerpendicularNode(Node0, Point0, Point2, Position);
    MapCamGetPerpendicularNode(Node1, Point1, Point3, Position);

    Length02 = GetDistV(Point0, Point2);
    if (Length02 != 0.0f) { float l = GetDistV(Point0, Node0); Influence0 = (Length02 - l) / Length02; Influence2 = l / Length02; }
    else                  { Influence0 = 1.0f; Influence2 = 0.0f; }

    Length13 = GetDistV(Point1, Point3);
    if (Length13 != 0.0f) { float l = GetDistV(Point1, Node1); Influence1 = (Length13 - l) / Length13; Influence3 = l / Length13; }
    else                  { Influence1 = 1.0f; Influence3 = 0.0f; }

    if (Influence0 < 0.0f) Influence0 = 0.0f; else if (Influence0 > 1.0f) Influence0 = 1.0f;
    if (Influence1 < 0.0f) Influence1 = 0.0f; else if (Influence1 > 1.0f) Influence1 = 1.0f;
    if (Influence2 < 0.0f) Influence2 = 0.0f; else if (Influence2 > 1.0f) Influence2 = 1.0f;
    if (Influence3 < 0.0f) Influence3 = 0.0f; else if (Influence3 > 1.0f) Influence3 = 1.0f;

    CamPosition[0] = (pCamSp->st[0].Cam_Pos_X * Influence0 + pCamSp->st[1].Cam_Pos_X * Influence1 + pCamSp->st[2].Cam_Pos_X * Influence2 + pCamSp->st[3].Cam_Pos_X * Influence3) * 0.5f;
    CamPosition[1] = (pCamSp->st[0].Cam_Pos_Y * Influence0 + pCamSp->st[1].Cam_Pos_Y * Influence1 + pCamSp->st[2].Cam_Pos_Y * Influence2 + pCamSp->st[3].Cam_Pos_Y * Influence3) * 0.5f;
    CamPosition[2] = (pCamSp->st[0].Cam_Pos_Z * Influence0 + pCamSp->st[1].Cam_Pos_Z * Influence1 + pCamSp->st[2].Cam_Pos_Z * Influence2 + pCamSp->st[3].Cam_Pos_Z * Influence3) * 0.5f;
    MapCamGra3dcamSetPositionAddOffset(CamPosition, pMcCtrl->RoomNo);

    CamTarget[0] = (pCamSp->st[0].View_Pos_X * Influence0 + pCamSp->st[1].View_Pos_X * Influence1 + pCamSp->st[2].View_Pos_X * Influence2 + pCamSp->st[3].View_Pos_X * Influence3) * 0.5f;
    CamTarget[1] = (pCamSp->st[0].View_Pos_Y * Influence0 + pCamSp->st[1].View_Pos_Y * Influence1 + pCamSp->st[2].View_Pos_Y * Influence2 + pCamSp->st[3].View_Pos_Y * Influence3) * 0.5f;
    CamTarget[2] = (pCamSp->st[0].View_Pos_Z * Influence0 + pCamSp->st[1].View_Pos_Z * Influence1 + pCamSp->st[2].View_Pos_Z * Influence2 + pCamSp->st[3].View_Pos_Z * Influence3) * 0.5f;
    MapCamGra3dcamSetTargetAddOffset(CamTarget, pMcCtrl->RoomNo);

    gra3dcamSetRoll((pCamSp->st[0].RotZ * Influence0 + pCamSp->st[1].RotZ * Influence1 + pCamSp->st[2].RotZ * Influence2 + pCamSp->st[3].RotZ * Influence3) * 0.5f);
    gra3dcamSetFov((pCamSp->st[0].Proj * Influence0 + pCamSp->st[1].Proj * Influence1 + pCamSp->st[2].Proj * Influence2 + pCamSp->st[3].Proj * Influence3) * 0.5f);
    gra3dApplyCamera(0, 0);
}

static void MapCamSpCameraParallel(MDAT_CAM_SP *pCamSp, MB_OUT_RECT *pRect, float *Position)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    float CamPosition[4], CamTarget[4], Node0[4], Node1[4];
    float Point0[4], Point1[4], Point2[4], Point3[4];
    float Length01, Length12, Influence01, Influence23, Influence03, Influence12;
    float Influence0, Influence1, Influence2, Influence3;
    G3DASSERT(pCamSp, ""); G3DASSERT(pRect, "");

    Point0[0] = pRect->vec[0][0]; Point0[1] = 0.0f; Point0[2] = pRect->vec[0][2]; Point0[3] = 1.0f;
    Point1[0] = pRect->vec[1][0]; Point1[1] = 0.0f; Point1[2] = pRect->vec[1][2]; Point1[3] = 1.0f;
    Point2[0] = pRect->vec[2][0]; Point2[1] = 0.0f; Point2[2] = pRect->vec[2][2]; Point2[3] = 1.0f;
    Point3[0] = pRect->vec[3][0]; Point3[1] = 0.0f; Point3[2] = pRect->vec[3][2]; Point3[3] = 1.0f;

    MapCamGetPerpendicularNode(Node0, Point0, Point1, Position);
    MapCamGetPerpendicularNode(Node1, Point1, Point2, Position);

    Length01 = GetDistV(Point0, Point1);
    if (Length01 != 0.0f) { float l = GetDistV(Point0, Node0); Influence03 = (Length01 - l) / Length01; Influence12 = l / Length01; }
    else                  { Influence03 = 1.0f; Influence12 = 0.0f; }

    Length12 = GetDistV(Point1, Point2);
    if (Length12 != 0.0f) { float l = GetDistV(Point1, Node1); Influence01 = (Length12 - l) / Length12; Influence23 = l / Length12; }
    else                  { Influence01 = 1.0f; Influence23 = 0.0f; }

    Influence0 = Influence01 * Influence03; Influence1 = Influence01 * Influence12;
    Influence2 = Influence23 * Influence12; Influence3 = Influence23 * Influence03;

    CamPosition[0] = pCamSp->st[0].Cam_Pos_X * Influence0 + pCamSp->st[1].Cam_Pos_X * Influence1 + pCamSp->st[2].Cam_Pos_X * Influence2 + pCamSp->st[3].Cam_Pos_X * Influence3;
    CamPosition[1] = pCamSp->st[0].Cam_Pos_Y * Influence0 + pCamSp->st[1].Cam_Pos_Y * Influence1 + pCamSp->st[2].Cam_Pos_Y * Influence2 + pCamSp->st[3].Cam_Pos_Y * Influence3;
    CamPosition[2] = pCamSp->st[0].Cam_Pos_Z * Influence0 + pCamSp->st[1].Cam_Pos_Z * Influence1 + pCamSp->st[2].Cam_Pos_Z * Influence2 + pCamSp->st[3].Cam_Pos_Z * Influence3;
    MapCamGra3dcamSetPositionAddOffset(CamPosition, pMcCtrl->RoomNo);

    CamTarget[0] = pCamSp->st[0].View_Pos_X * Influence0 + pCamSp->st[1].View_Pos_X * Influence1 + pCamSp->st[2].View_Pos_X * Influence2 + pCamSp->st[3].View_Pos_X * Influence3;
    CamTarget[1] = pCamSp->st[0].View_Pos_Y * Influence0 + pCamSp->st[1].View_Pos_Y * Influence1 + pCamSp->st[2].View_Pos_Y * Influence2 + pCamSp->st[3].View_Pos_Y * Influence3;
    CamTarget[2] = pCamSp->st[0].View_Pos_Z * Influence0 + pCamSp->st[1].View_Pos_Z * Influence1 + pCamSp->st[2].View_Pos_Z * Influence2 + pCamSp->st[3].View_Pos_Z * Influence3;
    MapCamGra3dcamSetTargetAddOffset(CamTarget, pMcCtrl->RoomNo);

    gra3dcamSetRoll(pCamSp->st[0].RotZ * Influence0 + pCamSp->st[1].RotZ * Influence1 + pCamSp->st[2].RotZ * Influence2 + pCamSp->st[3].RotZ * Influence3);
    gra3dcamSetFov(pCamSp->st[0].Proj * Influence0 + pCamSp->st[1].Proj * Influence1 + pCamSp->st[2].Proj * Influence2 + pCamSp->st[3].Proj * Influence3);
    gra3dApplyCamera(0, 0);
}

static void MapCamGetPerpendicularNode(float *Node, float *Line0, float *Line1, float *Point)
{
    float dx = Line1[0] - Line0[0];
    float dz = Line1[2] - Line0[2];
    if (dx != 0.0f || dz != 0.0f)
    {
        float denom = dx * dx + dz * dz;
        float dot   = (Point[0] - Line0[0]) * dx + (Point[2] - Line0[2]) * dz;
        Node[0] = (dx * dot) / denom + Line0[0];
        Node[1] = 0.0f;
        Node[2] = (dz * dot) / denom + Line0[2];
        Node[3] = 1.0f;
    }
    else
    {
        Node[0] = Point[0]; Node[1] = 0.0f; Node[2] = Point[2]; Node[3] = 1.0f;
    }
}
static void MapCamRectangleCameraCtrl(PLCMN_WRK *pPlayerCmnWrk, int DataType, int RectCamFlg)
{
    MAP_CAMERA_CTRL *pMcCtrl = &map_camera_ctrl;
    int type, ret, NoCamera = 0, InitFlg = 0;

    pMcCtrl->RectCamLastTime = 1;
    ret = MrecSetCameraInfo(pPlayerCmnWrk->floor, pPlayerCmnWrk->mbox.pos, DataType);
    if (ret == 1) { MapCamUpdateRoomNo(pMcCtrl); }
    if (ret != 0 || RectCamFlg == 0) { InitFlg = 1; }

    type = MrecGetCameraType();
    switch (type)
    {
    case 0: case 4: MapCamTypeFix(); break;
    case 1: case 5: MapCamTypePositionFollow(InitFlg); break;
    case 2: case 6: MapCamTypeTargetFollow(InitFlg); break;
    case 3: case 7: MapCamTypePositionTargetFollow(InitFlg); break;
    case 8:         MapCamTypePositionFollowYFix(InitFlg); break;
    case 9:         MapCamTypeTargetFollowYFix(InitFlg); break;
    default:        NoCamera = 1; break;
    }

    if (NoCamera == 0) { MapCamSetFovRoll(); }
    gra3dApplyCamera(0, 0);
}

static void MapCamSetFovRoll(void)
{
    float Roll, Fov;
    if (MrecGetCameraRotZ(&Roll) != 0) { gra3dcamSetRoll(Roll); }
    if ((Fov = MrecGetCameraPrj()) > 0.0f) { gra3dcamSetFov(Fov); }
}

static void MapCamTypeFix(void)
{
    float Position[4], Target[4];
    if (MrecGetCameraPos(Position) == 1)     { MapCamGra3dcamSetPositionAddOffset(Position, map_camera_ctrl.RoomNo); }
    if (MrecGetCameraInterest(Target) == 1)  { MapCamGra3dcamSetTargetAddOffset(Target, map_camera_ctrl.RoomNo); }
}

static void MapCamFollowPos(int init, int fix_y)
{
    float Position[4], Offset[4];
    memset(Offset, 0, sizeof(Offset));
    if (MapCamGetObjPosition(Position, 0) != 0) { return; }
    float (&NowPosition)[4] = gra3dcamGetPosition();
    if (init == 0)
    {
        float margin = MrecGetCameraAsobi();
        if (margin >= 0.0f)
        {
            MrecGetCameraPos(Offset);
            sceVu0AddVector(Position, Position, Offset);
            if (fix_y) { Position[1] = NowPosition[1]; }
            MapCamGra3dcamSetPositionMargin(Position, NowPosition, margin);
        }
    }
    else
    {
        MrecGetCameraPos(Offset);
        sceVu0AddVector(Position, Position, Offset);
        Position[3] = 1.0f;
        gra3dcamSetPosition(Position);
    }
}

static void MapCamFollowTarget(int init, int fix_y)
{
    float Target[4], Offset[4];
    memset(Offset, 0, sizeof(Offset));
    if (MapCamGetObjPosition(Target, 0) != 0) { return; }
    float (&NowTarget)[4] = gra3dcamGetTarget();
    if (init == 0)
    {
        float margin = MrecGetCameraAsobi();
        if (margin >= 0.0f)
        {
            MrecGetCameraInterest(Offset);
            sceVu0AddVector(Target, Target, Offset);
            if (fix_y) { Target[1] = NowTarget[1]; }
            MapCamGra3dcamSetTargetMargin(Target, NowTarget, margin);
        }
    }
    else
    {
        MrecGetCameraInterest(Offset);
        sceVu0AddVector(Target, Target, Offset);
        Target[3] = 1.0f;
        gra3dcamSetTarget(Target, 1);
    }
}

static void MapCamTypePositionFollow(int init)
{
    float Target[4];
    MapCamFollowPos(init, 0);
    if (MrecGetCameraInterest(Target) == 1) { MapCamGra3dcamSetTargetAddOffset(Target, map_camera_ctrl.RoomNo); }
}

static void MapCamTypeTargetFollow(int init)
{
    float Position[4];
    if (MrecGetCameraPos(Position) == 1) { MapCamGra3dcamSetPositionAddOffset(Position, map_camera_ctrl.RoomNo); }
    MapCamFollowTarget(init, 0);
}

static void MapCamTypePositionTargetFollow(int init)
{
    MapCamFollowPos(init, 0);
    MapCamFollowTarget(init, 0);
}

static void MapCamTypeTargetFollowYFix(int init)
{
    float Position[4];
    if (MrecGetCameraPos(Position) == 1) { MapCamGra3dcamSetPositionAddOffset(Position, map_camera_ctrl.RoomNo); }
    MapCamFollowTarget(init, 1);
}

static void MapCamTypePositionFollowYFix(int init)
{
    float Target[4];
    MapCamFollowPos(init, 1);
    if (MrecGetCameraInterest(Target) == 1) { MapCamGra3dcamSetTargetAddOffset(Target, map_camera_ctrl.RoomNo); }
}

int MapCamGetObjPosition(float *pos, int obj_id)
{
    (void)obj_id;
    MOVE_BOX *pMoveBox = (map_camera_ctrl.CamTarget == 0) ? &plyr_wrk.cmn_wrk.mbox : &sis_wrk.cmn_wrk.mbox;
    g3dxVu0CopyVector(pos, pMoveBox->pos);
    return 0;
}

void ReqFinderInOverRap(u_short time) { ori_fior_tm = time; fior_tm = time; }

static void FinderInOverRapCtrl(void)
{
    if (fior_tm != 0)
    {
        fior_tm--;
        SetEffects_OVERLAP(1, ori_fior_tm);
    }
}

void MapCamGra3dcamSetPositionAddOffset(const float *Vector, int RoomNo)
{
    float CamPos[4], RoomCenter[4];
    (void)RoomNo;
    MapLoadGetOffsetVector(RoomCenter, GetPlyrAreaNo());
    sceVu0AddVector(CamPos, RoomCenter, (float *)Vector);
    CamPos[3] = 1.0f;
    gra3dcamSetPosition(CamPos);
}

void MapCamGra3dcamSetTargetAddOffset(const float *Vector, int RoomNo)
{
    float CamTarget[4], RoomCenter[4];
    (void)RoomNo;
    MapLoadGetOffsetVector(RoomCenter, GetPlyrAreaNo());
    sceVu0AddVector(CamTarget, RoomCenter, (float *)Vector);
    CamTarget[3] = 1.0f;
    gra3dcamSetTarget(CamTarget, 1);
}

void MapCamGra3dcamSetPositionMargin(const float *Position, const float *NowPosition, float margin)
{
    float DirVec[4];
    if (MapCamCalcFollowPointWithMargin(DirVec, Position, NowPosition, margin) != 0) { gra3dcamSetPosition(DirVec); }
    else { gra3dcamSetPosition(gra3dcamGetPosition()); }
}

void MapCamGra3dcamSetTargetMargin(const float *Target, const float *NowTarget, float margin)
{
    float DirVec[4];
    if (MapCamCalcFollowPointWithMargin(DirVec, Target, NowTarget, margin) != 0) { gra3dcamSetTarget(DirVec, 1); }
    else { gra3dcamSetTarget(gra3dcamGetTarget(), 1); }
}

static int MapCamCalcFollowPointWithMargin(float *NextPos, const float *TargetPos, const float *NowPos, float margin)
{
    float length = Get2PLength(NowPos, TargetPos);
    if (margin < length && length != 0.0f)
    {
        sceVu0SubVector(NextPos, (float *)TargetPos, (float *)NowPos);
        sceVu0ScaleVector(NextPos, NextPos, (length - margin) / length);
        sceVu0AddVector(NextPos, NextPos, (float *)NowPos);
        NextPos[3] = 1.0f;
        return 1;
    }
    return 0;
}

static void MapCamUpdateRoomNo(MAP_CAMERA_CTRL *pMcCtrl) { pMcCtrl->RoomNo = GetPlyrAreaNo(); }
void MapCamTargetChange(int no) { map_camera_ctrl.CamTarget = no; }

void MapCamSetFinCamera(const float (&rvPosition)[3], const float (*pvTarget)[3])
{
    map_camera_ctrl.pFinCamTarget = pvTarget;
    gra3dcamSetPosition((float *)rvPosition);
    gra3dcamSetTarget((float *)*pvTarget, 1);
    gra3dApplyCamera(0, 1);
}

void MapCamCutFinCamera(void) { map_camera_ctrl.pFinCamTarget = 0; }

void ReqPlyrApproachCameraCtrl(float *ipos, float offy, float dist)
{
    app_camera.mode = MAP_CAM_MODE_APPROACH; app_camera.flow = APPROACH_CAMERA_FLOW_INIT;
    app_camera.offy = offy; app_camera.dist = dist;
    g3dxVu0CopyVector(app_camera.ipos, ipos); app_camera.pEneWrk = 0;
}

void ReqPlyrDamageCameraCtrl(float *ipos, float offy, float dist, ENE_WRK *pEneWrk)
{
    app_camera.mode = MAP_CAM_MODE_APPROACH; app_camera.flow = APPROACH_CAMERA_FLOW_INIT;
    app_camera.offy = offy; app_camera.dist = dist;
    g3dxVu0CopyVector(app_camera.ipos, ipos); app_camera.cnt = 0.0f; app_camera.pEneWrk = pEneWrk;
    g3dxVu0CopyVector(app_camera.NeckInitVector, pEneWrk->mpos.p0);
    PlyrShoulderCameraPositionGet(app_camera.PosInitVector, PlyrShoulderCameraTypeGet(pEneWrk->dat->cmn.mdl_no));
}

void ReqPlyrDeadCameraCtrl(float *ipos, float offy, float offy2, float dist, float *trot)
{
    app_camera.mode = MAP_CAM_MODE_APPROACH; app_camera.flow = APPROACH_CAMERA_FLOW_DEAD_INIT;
    app_camera.offy = offy; app_camera.offy2 = offy2; app_camera.dist = dist;
    g3dxVu0CopyVector(app_camera.ipos, ipos); g3dxVu0CopyVector(app_camera.trot, trot);
}

void ReqPlyrTalkCameraCtrl(float offy, float dist)
{
    float ipos[4];
    GetCenterPoint(ipos, plyr_wrk.cmn_wrk.headpos, sis_wrk.cmn_wrk.headpos);
    app_camera.mode = MAP_CAM_MODE_APPROACH; app_camera.flow = APPROACH_CAMERA_FLOW_TALK_INIT;
    app_camera.offy = offy; app_camera.dist = dist; g3dxVu0CopyVector(app_camera.ipos, ipos);
}

void EndPlyrApproachCameraCtrl(void) { app_camera.mode = MAP_CAM_MODE_NORMAL; }

static void PlyrApproachCameraCtrl(int RectCamFlg)
{
    APPROACH_CAMERA *apcm = &app_camera;
    float ptv[4], itv[4], tw[4], tr[4];

    switch (apcm->flow)
    {
    case APPROACH_CAMERA_FLOW_INIT:
        MapCamNormalCameraCtrl(RectCamFlg);
        g3dxVu0CopyVector(apcm->npos, gra3dGetCamera()->matCoord[3]);
        g3dxVu0CopyVector(apcm->inpos, gra3dGetCamera()->vTarget);
        g3dxVu0CopyVector(itv, apcm->ipos); itv[1] = apcm->ipos[1] - apcm->offy;
        GetTrgtRot(apcm->ipos, apcm->npos, tr, 3);
        _SetVector(tw, 0.0f, 0.0f, apcm->dist, 0.0f); RotFvector(tr, tw); sceVu0AddVector(ptv, itv, tw);
        apcm->cnt = (GetPALMode() != 0) ? APPROACH_MOVE_FRAME_PAL : APPROACH_MOVE_FRAME_NTSC;
        sceVu0SubVector(apcm->imv, itv, apcm->inpos); sceVu0DivVector(apcm->imv, apcm->imv, apcm->cnt);
        sceVu0SubVector(apcm->pmv, ptv, apcm->npos);  sceVu0DivVector(apcm->pmv, apcm->pmv, apcm->cnt);
        ApproachCameraCrossFadeSW(1); apcm->flow = APPROACH_CAMERA_FLOW_MOVE;
        break;
    case APPROACH_CAMERA_FLOW_MOVE:
        if (apcm->cnt > 0.0f) { sceVu0AddVector(apcm->npos, apcm->npos, apcm->pmv); sceVu0AddVector(apcm->inpos, apcm->inpos, apcm->imv); apcm->cnt -= 1.0f; }
        else if (apcm->pEneWrk != 0) { apcm->flow = APPROACH_CAMERA_FLOW_SHOULDER; apcm->cnt = 0.0f; ApproachCameraCrossFadeSW(1); }
        else { apcm->flow = APPROACH_CAMERA_FLOW_KEEP; }
        SetEffects_OVERLAP(1, 20); gra3dcamSetPosition(apcm->npos); gra3dcamSetTarget(apcm->inpos, 1); gra3dApplyCamera(0, 1);
        break;
    case APPROACH_CAMERA_FLOW_KEEP:
        SetEffects_OVERLAP(1, 20); gra3dcamSetPosition(apcm->npos); gra3dcamSetTarget(apcm->inpos, 1); gra3dApplyCamera(0, 1);
        break;
    case APPROACH_CAMERA_FLOW_SHOULDER:
        if (apcm->cnt < 1.0f)
        {
            g3dxVu0CopyVector(apcm->NeckInitVector, apcm->pEneWrk->mpos.p0);
            PlyrShoulderCameraPositionGet(apcm->PosInitVector, PlyrShoulderCameraTypeGet(apcm->pEneWrk->dat->cmn.mdl_no));
        }
        if (apcm->cnt < 10.0f) { SetEffects_OVERLAP(1, 10); }
        PlyrShoulderCameraSet(apcm->PosInitVector, apcm->NeckInitVector);
        apcm->cnt += 1.0f;
        if (apcm->cnt > 40.0f) { SetEffects_OVERLAP(1, 0); apcm->flow = APPROACH_CAMERA_FLOW_KEEP; apcm->cnt = 0.0f; }
        break;
    case APPROACH_CAMERA_FLOW_TALK_INIT:
        g3dxVu0CopyVector(apcm->npos, gra3dGetCamera()->matCoord[3]);
        g3dxVu0CopyVector(apcm->inpos, gra3dGetCamera()->vTarget);
        g3dxVu0CopyVector(itv, apcm->ipos); itv[1] = apcm->ipos[1] - apcm->offy;
        GetTrgtRotFromPlyr(apcm->npos, tr, 3);
        _SetVector(tw, 0.0f, 0.0f, apcm->dist, 0.0f); RotFvector(tr, tw); sceVu0AddVector(ptv, itv, tw);
        g3dxVu0CopyVector(apcm->npos, ptv); g3dxVu0CopyVector(apcm->inpos, itv);
        apcm->flow = APPROACH_CAMERA_FLOW_TALK_KEEP;
        break;
    case APPROACH_CAMERA_FLOW_TALK_KEEP:
        SetEffects_OVERLAP(1, 16); gra3dcamSetPosition(apcm->npos); gra3dcamSetTarget(apcm->inpos, 1); gra3dApplyCamera(0, 1);
        break;
    case APPROACH_CAMERA_FLOW_DEAD_INIT:
        g3dxVu0CopyVector(apcm->npos, gra3dGetCamera()->matCoord[3]);
        g3dxVu0CopyVector(apcm->inpos, gra3dGetCamera()->vTarget);
        _SetVector(tw, 0.0f, -apcm->offy, 425.0f, 0.0f); RotFvector(apcm->trot, tw); sceVu0AddVector(itv, apcm->ipos, tw);
        _SetVector(tw, 0.0f, 0.0f, apcm->dist, 0.0f); GetTrgtRot(apcm->inpos, apcm->npos, tr, 2); RotFvector(tr, tw); sceVu0AddVector(ptv, itv, tw);
        ptv[1] = apcm->ipos[1] - apcm->offy2;
        gra3dcamSetPosition(ptv); gra3dcamSetTarget(itv, 1); gra3dApplyCamera(0, 1);
        apcm->flow = APPROACH_CAMERA_FLOW_DEAD_KEEP;
        break;
    default: break;
    }
}

void ApproachCameraCrossFadeSW(int sw) { app_camera.crossfade = sw; }
int  GetApproachCameraCrossFade(void)  { return app_camera.crossfade; }

static int PlyrShoulderCameraTypeGet(int ModelNo)
{
    if (ModelNo >= 21 && ModelNo < 23) { return PLYR_SHOULDER_CAMERA_TYPE_TWINS; }
    if (ModelNo >= 27 && ModelNo < 30) { return PLYR_SHOULDER_CAMERA_TYPE_ONIKODOMO; }
    return PLYR_SHOULDER_CAMERA_TYPE_DEFAULT;
}

static void PlyrShoulderCameraPositionGet(float *Position, int Type)
{
    static const float Offset[3][4] = {
        { -19.999998f, -675.000000f,  57.499996f, 1.0f },
        { -14.139647f, -754.186707f,  92.515381f, 1.0f },
        { -56.993893f, -807.208252f, 110.294434f, 1.0f }
    };
    float TmpMat[4][4];
    sceVu0UnitMatrix(TmpMat);
    sceVu0RotMatrix(TmpMat, TmpMat, plyr_wrk.cmn_wrk.mbox.rot);
    sceVu0TransMatrix(TmpMat, TmpMat, plyr_wrk.cmn_wrk.mbox.pos);
    sceVu0ApplyMatrix(Position, TmpMat, (float *)Offset[Type]);
}

static void PlyrShoulderCameraSet(float *Position, float *Target)
{
    gra3dcamSetPosition(Position); gra3dcamSetTarget(Target, 1);
    gra3dcamSetRoll(0.0f); gra3dcamSetFov(0.78539807f); gra3dApplyCamera(0, 1);
}

static void QuakeCameraInit(void)
{
    QuakeCameraCtrl.RequestFlg = 0; QuakeCameraCtrl.Counter = 0;
    QuakeCameraCtrl.AllTime = 0; QuakeCameraCtrl.LoopNum = 0;
}

void QuakeCameraStop(void) { QuakeCameraCtrl.RequestFlg = 0; }
int  QuakeCameraGetReq(void) { return QuakeCameraCtrl.RequestFlg; }

void QuakeCameraReq(float Power, u_int Time, u_int LoopNum)
{
    QuakeCameraCtrl.Power[0] = Power;
    QuakeCameraCtrl.Power[1] = Power * 1.62f;
    QuakeCameraCtrl.Counter = Time;
    QuakeCameraCtrl.AllTime = Time;
    QuakeCameraCtrl.LoopNum = (short)LoopNum;
    QuakeCameraCtrl.RequestFlg = 1;
    snd_utilAutoBDPlay(JISIN_BD, JISIN_HXD, 0, 0, 0x3200, 0x1000, 0, 0);
}

static int QuakeCameraMain(void)
{
    GRA3DCAMERA *pCam = gra3dGetCamera();
    float (&rCamPos)[4] = gra3dcamGetPosition();
    float TmpMat[4][4], Val[2][4], CameraXd[4], CameraYd[4], CameraZd[4], CameraPosition[4], CameraTarget[4];
    int i;

    if (QuakeCameraCtrl.RequestFlg == 0) { return 0; }
    if (QuakeCameraCtrl.Counter >= QuakeCameraCtrl.AllTime) { QuakeCameraCtrl.Counter--; return 0; }
    if (--QuakeCameraCtrl.Counter <= 0)
    {
        if (QuakeCameraCtrl.LoopNum == 0) { QuakeCameraCtrl.RequestFlg = 0; QuakeCameraStop(); return 0; }
        QuakeCameraCtrl.LoopNum--;
        QuakeCameraCtrl.Counter = (int)(600.0f + (300.0f - 600.0f) * ((float)MioPan_Rand() / MIOPAN_RAND_MAXF));
        return 0;
    }
    if ((QuakeCameraCtrl.Counter & 1) != 0) { VibrateRequest2(0, 0xa0); }

    sceVu0SubVector(CameraZd, pCam->vTarget, rCamPos);
    CameraYd[0] = 0.0f; CameraYd[1] = -1.0f; CameraYd[2] = 0.0f; CameraYd[3] = 0.0f;
    sceVu0UnitMatrix(TmpMat);
    sceVu0RotMatrixZ(TmpMat, TmpMat, -gra3dcamGetRoll());
    sceVu0ApplyMatrix(CameraYd, TmpMat, CameraYd);
    sceVu0OuterProduct(CameraXd, CameraZd, CameraYd);

    for (i = 0; i < 2; i++)
    {
        float dat = QuakeCameraCtrl.Power[i];
        float V0 = -dat + (2.0f * dat) * ((float)MioPan_Rand() / MIOPAN_RAND_MAXF);
        float V1 = -dat + (2.0f * dat) * ((float)MioPan_Rand() / MIOPAN_RAND_MAXF);
        float V2 = -dat + (2.0f * dat) * ((float)MioPan_Rand() / MIOPAN_RAND_MAXF);
        if (QuakeCameraCtrl.Counter < 15)
        {
            float s = (float)QuakeCameraCtrl.Counter / 15.0f;
            V0 *= s; V1 *= s; V2 *= s;
        }
        Val[i][0] = CameraXd[0] * V0 + CameraYd[0] * V1 + CameraZd[0] * V2;
        Val[i][1] = CameraXd[1] * V0 + CameraYd[1] * V1 + CameraZd[1] * V2;
        Val[i][2] = CameraXd[2] * V0 + CameraYd[2] * V1 + CameraZd[2] * V2;
        Val[i][3] = 0.0f;
    }

    sceVu0AddVector(CameraPosition, rCamPos, Val[0]);
    sceVu0AddVector(CameraTarget, pCam->vTarget, Val[1]);
    gra3dcamSetPosition(CameraPosition);
    gra3dcamSetTarget(CameraTarget, 1);
    gra3dApplyCamera(0, 0);
    return 1;
}

MIOPAN_POSED(app_camera);
MIOPAN_POSED(map_camera_ctrl);
MIOPAN_POSED(s_remake_game_camera);
MIOPAN_POSED(s_remake_game_camera_held);
MIOPAN_POSED(s_remake_prev_mode);
