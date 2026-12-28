// FILE: /home/zero_rom/zero2np/src/ingame/photo/n_plyr_camera.c
//
// The player camera's per-frame work and its draw.
//
// m_plyr_camera.o owns the object; this file is everything it does.  Three
// separable things live here:
//
//   * The lifecycle -- SetUp() loads the two finder texture paks once, Init()
//     resets every sub-object, FinderIn()/FinderOut() run as the viewfinder
//     comes up and down, and Release() drops the shutter-chance voice.
//   * Main().  One pass over every widget in the finder, then the spirit-gauge
//     block: the drain noise's volume and pitch are computed from the tracked
//     ghost's gauge and the gauge's own alpha is faded between three levels
//     depending on whether a ghost is there and the shutter is charged.
//   * Draw().  Two completely different frames -- outside finder mode only the
//     filament and the HP bar are drawn, at fixed screen positions; inside it
//     the whole overlay is drawn against the finder's drifting centre.
//
// Reconstructed from the Feb 6 2004 prototype (SLES_523.84), n_plyr_camera.o.
// Trailing /* NNN */ comments are the original source line numbers.

#include "n_plyr_camera.h"

#include <math.h>                               /* sqrtf                       */
#include <stdio.h>                              /* printf                      */
#include <string.h>                             /* memset                      */

#include "../../common/utility2.h"              /* GetAlignUp / PRINT_ASSERT   */
#include "../../common/variable.h"              /* plyr_wrk                    */
#include "../../graphics/effect/effect.h"       /* SetEffects_FOCUS            */
#include "../../graphics/graph2d/g2d_draw.h"    /* DISP_SPRT / CopySprDToSpr   */
#include "../../graphics/graph2d/tim2.h"        /* PK2SendVram                 */
#include "../../graphics/graph3d/gra3d.h"       /* gra3dcam* / gra3dApplyCamera */
#include "../../ingame/item/prg/item.h"         /* GetPlyrItemHaveNum          */
#include "../../miopan/gameplay/miopan_remake_camera.h" /* PORT: TAHAP 12      */
#include "../../miopan/io/miopan_touch_controls.h"      /* PORT: TAHAP 12      */
#include "../../miopan/rendering/miopan_renderer.h" /* the viewfinder surround */
#include "../../system/eeiop/cddat.h"           /* GetFileSize / CD_FILE_DAT   */
#include "../../system/os/eecdvd.h"             /* LoadReq                     */
#include "../../system/os/system.h"             /* GetLanguage / TEX_2D_ADDR   */
#include "../../system/pad/pad.h"               /* paddat                      */
#include "../event/prg/ev_macro.h"              /* GetSynchroModeFlg           */
#include "../plyr/player.h"                     /* PlayerModeIsFinder          */
#include "finder.h"                             /* FinderBankPlay              */
#include "finder_dpad.h"                        /* PORT: FinderDpadDraw        */
#include "freq_camera.h"                        /* GetFreqCamera               */
#include "n_finder_dat.h"                       /* n_finder_dat                */
/* The GS register words the overlay draws with.  Same pair finder.c uses:
 * ZBUF with the mask bit set writes no depth, ALPHA 0x44 is source-over. */
#define NPC_ZBUF_MASK       0x000000010a000118ULL
#define NPC_ALPHA_BLEND     0x44

/* TEST with the alpha test on: keeps the border pieces from writing their own
 * transparent texels over what is behind them. */
#define NPC_TEST_ATE        0x0000000000030003ULL

/* The finder is centred on the 640x448 screen; GetFinderMovePos() returns the
 * drift away from here. */
#define NPC_CENTER_X        320.0f
#define NPC_CENTER_Y        224.0f

/* The two finder texture paks share the 2D texture region. */
#define PL_FNDR_ADDR        TEX_2D_ADDR                     /* 0x018ad000 */
#define PL_FNDR_BUF_END     0x019368c0

/* Both paks are localised: the file table lays the five language variants out
 * consecutively from the base id, so GetLanguage() is the index. */
#define PK_N_FINDER         N_FINDER_PK2                    /* 9  */
#define PK_N_LIFE           N_LIFE_PK2                      /* 14 */

/* n_finder_dat[] indices this file draws. */
#define FD_KAKIWARI_TOP     0
#define FD_KAKIWARI_NUM     6
#define FD_FINDER_FRAME     9
#define FD_SPIRIT_GAGE_BASE 0x22
#define FD_CAPTURE_CIRCLE   0x39

/* Sound-buffer volume runs 0..0x3fff; pitch is 12.4 fixed (0x1000 = unity). */
#define SND_VOL_MAX         0x3fff
#define SND_PITCH_UNITY     0x1000

/* The paks are loaded once for the life of the process. */
static int mIsSetup;                                        /* sbss 3f4e9c */

/* PORT: TAHAP 12 remake camera & split-screen touch integration state. */
static int   s_remake_touch_init;
static int   s_remake_pos_valid;
static float s_remake_prev_pos[3];
static float s_remake_move_dx;
static float s_remake_move_dz;

#ifdef __cplusplus
extern "C" {
#endif

void MioPan_RemakeGetTouchMoveXZ(float *out_dx, float *out_dz)
{
    if (out_dx != nullptr)
    {
        *out_dx = s_remake_move_dx;
    }
    if (out_dz != nullptr)
    {
        *out_dz = s_remake_move_dz;
    }
}

#ifdef __cplusplus
}
#endif
static void RemakeCameraStep(int draw_locked, float obscura_fov_scale)
{
    MioPan_RemakeCamConfig cfg;
    MioPan_TouchState      touch;
    MioPan_RemakeCamInput  in;
    MioPan_RemakeCamOutput out;
    const float            dt = (GetPALMode() != 0) ? (1.0f / 50.0f) : (1.0f / 60.0f);
    const int              in_finder = (PlayerModeIsFinder() != 0) ? 1 : 0;
    const int              synchro   = (GetSynchroModeFlg() != 0) ? 1 : 0;
    const int              active_mode =
        (plyr_wrk.cmn_wrk.mode == 0 || plyr_wrk.cmn_wrk.mode == 5 ||
         plyr_wrk.cmn_wrk.mode == 6 || plyr_wrk.cmn_wrk.mode == 7);

    if (s_remake_touch_init == 0)
    {
        MioPan_TouchInit();
        s_remake_touch_init = 1;
    }

    MioPan_TouchConsumeFrame(&touch);
    MioPan_RemakeCamGetConfig(&cfg);

    s_remake_move_dx = 0.0f;
    s_remake_move_dz = 0.0f;

    if (cfg.enabled == 0 || cfg.bypass_fixed_cuts == 0 ||
        draw_locked != 0 || synchro != 0 || !active_mode)
    {
        s_remake_pos_valid = 0;
        return;
    }

    const float scale = (cfg.world_units_per_metre > 1.0f)
                            ? cfg.world_units_per_metre
                            : 475.0f;

    float speed_mps = 0.0f;
    if (s_remake_pos_valid != 0 && dt > 0.0f)
    {
        const float dx = plyr_wrk.cmn_wrk.mbox.pos[0] - s_remake_prev_pos[0];
        const float dz = plyr_wrk.cmn_wrk.mbox.pos[2] - s_remake_prev_pos[2];
        const float step_m = sqrtf(dx * dx + dz * dz) / scale;
        if (step_m < 3.0f)
        {
            speed_mps = step_m / dt;
        }
    }
    s_remake_prev_pos[0] = plyr_wrk.cmn_wrk.mbox.pos[0];
    s_remake_prev_pos[1] = plyr_wrk.cmn_wrk.mbox.pos[1];
    s_remake_prev_pos[2] = plyr_wrk.cmn_wrk.mbox.pos[2];
    s_remake_pos_valid   = 1;

    const ANI_CTRL *ani_ctrl = plyr_mdlGetANI_CTRL();
    const int play_no = (ani_ctrl != nullptr)
                            ? (int)ani_ctrl->anm.playnum
                            : (int)plyr_wrk.anime_no;
    const int is_sprinting = ((play_no >= 6 && play_no <= 9) ||
                              (play_no >= 12 && play_no <= 15)) ? 1 : 0;

    const float nearest_ghost_units = GetNearestDistFromPlyrToEnemy();
    const int   has_active_ghost    = (nearest_ghost_units < 99990.0f) ? 1 : 0;
    memset(&in, 0, sizeof(in));
    in.dt                   = dt;
    in.player_pos[0]        = plyr_wrk.cmn_wrk.mbox.pos[0];
    in.player_pos[1]        = plyr_wrk.cmn_wrk.mbox.pos[1];
    in.player_pos[2]        = plyr_wrk.cmn_wrk.mbox.pos[2];
    in.player_speed_mps     = speed_mps;
    in.look_delta_yaw_rad   = touch.look_delta_yaw;
    in.look_delta_pitch_rad = touch.look_delta_pitch;
    in.is_sprinting         = is_sprinting;
    in.is_crouching         = 0;
    in.is_obscura_mode      = in_finder;
    in.has_active_ghost     = has_active_ghost;
    in.nearest_ghost_dist_m = has_active_ghost ? (nearest_ghost_units / scale) : 0.0f;
    in.use_scenery_cast     = 1;
    in.lateral_input        = touch.move_x;
    in.aspect_ratio         = 0.0f; /* fallback ke cfg.aspect_ratio (MioPan_RemakeCamSetAspect) */
    in.obscura_fov_scale    = obscura_fov_scale;

    MioPan_RemakeCamUpdate(&in, &out);
    MioPan_RemakeCamComputeMoveXZ(touch.move_x, touch.move_y,
                                  &s_remake_move_dx, &s_remake_move_dz);

    /* Apply to gra3d camera while keeping FreqCamera() vertical recoil intact. */
    {
        const float freq_y     = GetFreqCamera();
        const float deg_to_rad = 3.14159265358979323846f / 180.0f;
        float eye[4]    = { out.eye[0],    out.eye[1]    + freq_y, out.eye[2],    1.0f };
        float target[4] = { out.target[0], out.target[1] + freq_y, out.target[2], 1.0f };

        gra3dcamSetPosition(eye);
        gra3dcamSetTarget(target, 1);
        gra3dcamSetFov(out.fov_deg * deg_to_rad);
        gra3dApplyCamera(nullptr, 1);
    }
}
/* --------------------------------------------------------------------------
 *  The finder frame
 * ------------------------------------------------------------------------ */

/* 描き割り -- the painted flat.  Six pieces that mask everything outside the
 * viewfinder aperture, drawn before the frame itself so the frame's edge sits
 * on top of them. */
void CFinderBase::DrawKakiwari(int off_x, int off_y, int iAlpha)
{                                                                       /* 56 */
    DISP_SPRT ds;
    int       i;

    for (i = 0; i < FD_KAKIWARI_NUM; i++)                               /* 58 */
    {
        CopySprDToSpr(&ds, &n_finder_dat[FD_KAKIWARI_TOP + i]);         /* 59 */
        ds.alphar = NPC_ALPHA_BLEND;                                    /* 60 */
        ds.alpha  = (u_char)iAlpha;                                     /* 61 */
        ds.test   = NPC_TEST_ATE;                                       /* 62 */
        ds.zbuf   = NPC_ZBUF_MASK;                                      /* 63 */
        ds.x     += (float)off_x;                                       /* 64 */
        ds.y     += (float)off_y;
        DispSprD(&ds);                                                  /* 65 */
    }                                                                   /* 66 */
}

void CFinderBase::Draw(int off_x, int off_y, int iAlpha)
{
    DISP_SPRT ds;

    DrawKakiwari(off_x, off_y, iAlpha);                                 /* 40 */

    CopySprDToSpr(&ds, &n_finder_dat[FD_FINDER_FRAME]);                 /* 46 */
    ds.zbuf   = NPC_ZBUF_MASK;                                          /* 47 */
    ds.alphar = NPC_ALPHA_BLEND;                                        /* 48 */
    ds.alpha  = (u_char)iAlpha;                                         /* 49 */
    ds.x     += (float)off_x;                                           /* 50 */
    ds.y     += (float)off_y;
    DispSprD(&ds);                                                      /* 51 */
}

/* --------------------------------------------------------------------------
 *  Lifecycle
 * ------------------------------------------------------------------------ */

void CNPlyrCamera::Release(void)
{                                                                       /* 69 */
    sp.Release();                                                       /* 70 */
}
void CNPlyrCamera::SetUp(void)
{                                                                       /* 74 */
    int adrs;

    if (mIsSetup != 0)                                                  /* 77 */
    {
        return;
    }

    mIsSetup = 1;                                                       /* 78 */

    MioPan_RemakeCamInit();
    MioPan_TouchInit();
    s_remake_touch_init = 1;
    s_remake_pos_valid  = 0;

    finder_buf = (void *)PL_FNDR_ADDR;                                  /* 80 */
    LoadReq(PK_N_FINDER + GetLanguage(), (uintptr_t)finder_buf);        /* 81 */
    pl_life_buf = (void *)GetAlignUp(                                   /* 82 */
        (u_int)(uintptr_t)finder_buf
            + GetFileSize(PK_N_FINDER + GetLanguage()), 6);             /* 84 */

    LoadReq(PK_N_LIFE + GetLanguage(), (uintptr_t)pl_life_buf);         /* 85 */
    adrs = (int)GetAlignUp(                                             /* 86 */
        (u_int)(uintptr_t)pl_life_buf
            + GetFileSize(PK_N_LIFE + GetLanguage()), 6);               /* 89 */

    if (PL_FNDR_BUF_END < adrs)                                         /* 90 */
    {
        printf("PL_FNDR_ADDR + PL_FNDR_SIZE + PL_LIFE_SIZE = 0x%x\n",
               PL_FNDR_BUF_END);                                        /* 91 */
        PRINT_ASSERT("Finder PK Is Over Size 0x%x", adrs);              /* 92 */
        return;
    }

    printf("Finder Pk2 End Adrs[0x%x] buffer End Adrs[0x%x]\n",
           adrs, PL_FNDR_BUF_END);                                      /* 94 */
}
/* --------------------------------------------------------------------------
 *  The spirit gauge's backing plate
 * ------------------------------------------------------------------------ */
void CNPlyrCamera::DrawSpiritGageBase(int off_x, int off_y, int iAlpha,
                                      float fMasterScale)
{                                                                       /* 111 */
    DISP_SPRT ds;
    float     fx  = (float)off_x;
    float     fy  = (float)off_y;
    float     fcx = (float)(off_x + 319);
    float     fcy = (float)(off_y + 225);

    CopySprDToSpr(&ds, &n_finder_dat[FD_SPIRIT_GAGE_BASE + 0]);         /* 115 */
    ds.zbuf   = NPC_ZBUF_MASK;                                          /* 116 */
    ds.alphar = NPC_ALPHA_BLEND;                                        /* 117 */
    ds.alpha  = (u_char)iAlpha;                                         /* 118 */
    ds.x     += fx;                                                     /* 119 */
    ds.y     += fy;
    ds.tex1   = 0x161;                                                  /* 120 */
    ds.csx    = fcx;                                                    /* 121 */
    ds.csy    = fcy;
    ds.scw    = fMasterScale;
    ds.sch    = fMasterScale;
    DispSprD(&ds);                                                      /* 123 */

    CopySprDToSpr(&ds, &n_finder_dat[FD_SPIRIT_GAGE_BASE + 1]);         /* 125 */
    ds.zbuf   = NPC_ZBUF_MASK;                                          /* 126 */
    ds.alphar = NPC_ALPHA_BLEND;                                        /* 127 */
    ds.alpha  = (u_char)iAlpha;                                         /* 128 */
    ds.x     += fx;                                                     /* 129 */
    ds.y     += fy;
    ds.tex1   = 0x161;                                                  /* 130 */
    ds.csx    = fcx;                                                    /* 131 */
    ds.csy    = fcy;
    ds.scw    = fMasterScale;
    ds.sch    = fMasterScale;
    DispSprD(&ds);                                                      /* 133 */

    CopySprDToSpr(&ds, &n_finder_dat[FD_SPIRIT_GAGE_BASE + 2]);         /* 135 */
    ds.zbuf   = NPC_ZBUF_MASK;                                          /* 136 */
    ds.alphar = NPC_ALPHA_BLEND;                                        /* 137 */
    ds.alpha  = (u_char)iAlpha;                                         /* 138 */
    ds.x     += fx;                                                     /* 139 */
    ds.y     += fy;
    ds.tex1   = 0x161;                                                  /* 140 */
    ds.crx    = fcx;                                                    /* 141 */
    ds.cry    = fcy;
    ds.rot    = 270.0f;
    ds.csx    = fcx;                                                    /* 143 */
    ds.csy    = fcy;
    ds.scw    = fMasterScale;
    ds.sch    = fMasterScale;
    DispSprD(&ds);                                                      /* 145 */

    CopySprDToSpr(&ds, &n_finder_dat[FD_SPIRIT_GAGE_BASE + 3]);         /* 147 */
    ds.zbuf   = NPC_ZBUF_MASK;                                          /* 148 */
    ds.alphar = NPC_ALPHA_BLEND;                                        /* 149 */
    ds.alpha  = (u_char)iAlpha;                                         /* 150 */
    ds.x     += fx;                                                     /* 151 */
    ds.y     += fy;
    ds.tex1   = 0x161;                                                  /* 152 */
    ds.crx    = fcx;                                                    /* 153 */
    ds.cry    = fcy;
    ds.rot    = 270.0f;
    ds.csx    = fcx;                                                    /* 155 */
    ds.csy    = fcy;
    ds.scw    = fMasterScale;
    ds.sch    = fMasterScale;
    DispSprD(&ds);                                                      /* 157 */
}
/* --------------------------------------------------------------------------
 *  Entering and leaving the viewfinder
 * ------------------------------------------------------------------------ */

void CNPlyrCamera::FinderIn(void)
{
    mCntFinder = 0;                                                     /* 165 */
    eq_tray.Reset();
    mSpiritGageScale.SetMax();
    mBonusShot.Init();                                                  /* 167 */
    mMasterAlpha.SetAddVal(0x10);
    hp.FadeIn();
    center_circle.Init();                                               /* 170 */
    mNoSpiritGageTimer = 0;                                             /* 171 */
}

void CNPlyrCamera::FinderOut(void)
{                                                                       /* 174 */
    mMasterAlpha.SetAddVal(-0x10);
    eq_tray.End();                                                      /* 176 */
    hp.FadeOut();
}

void CNPlyrCamera::DrawLock(void)
{
    mDrawLockCnt = (char)(mDrawLockCnt + 1);                            /* 182 */
}

void CNPlyrCamera::DrawUnlock(void)
{
    mDrawLockCnt = (char)(mDrawLockCnt - 1);                            /* 187 */
}

void CNPlyrCamera::InCircleDrawLock(int iCnt)
{
    mInWaiter.Wait((short)iCnt);
    mInAlpha.SetMin();
}

/* --------------------------------------------------------------------------
 *  Reset
 * ------------------------------------------------------------------------ */
void CNPlyrCamera::Init(void)
{
    mDrawLockCnt = 0;
    filament.Init();                                                    /* 199 */
    hp.Init();
    sp.Init();                                                          /* 201 */
    center_cross.Init();
    mInAlpha.SetMax();
    mMasterAlpha.SetMin();
    ene_life.FrameLenSet(0.0f);                                         /* 206 */
    film_no.Init();                                                     /* 207 */
    charger.Reset(camera_film.GetFilmChargeSpd());                      /* 209 */
    mSpiritGageAlpha.Set(0);
    mpSpiritGage = (CSpiritGage *)0;
    search_mark.Init();                                                 /* 212 */
    mInWaiter.Reset();
    mDmgDisp.Init();                                                    /* 214 */
    ReqNoiseReset();                                                    /* 216 */
    eq_tray.Init();                                                     /* 217 */
    mFcs.Init();
    mZoomRate = 1.0f;                                                   /* 220 */
    mFOV.Set(1.0f);
    mFOVTimer.Reset();
    mBonusShot.Init();                                                  /* 223 */

    MioPan_RemakeCamReset(plyr_wrk.cmn_wrk.mbox.rot[1]);
    if (s_remake_touch_init != 0)
    {
        MioPan_TouchReset();
    }
    s_remake_pos_valid = 0;
}
/* --------------------------------------------------------------------------
 *  Lens zoom
 * ------------------------------------------------------------------------ */
void CNPlyrCamera::ReqZoomIn(void)
{
    mFOV.Fade2(0.8f, 4.5f);                                             /* 227 */
    mFOVTimer.Reset();
}

void CNPlyrCamera::ReqZoomOut(void)
{
    mFOVTimer.Wait(60);
}

void CNPlyrCamera::ZoomWork(void)
{
    /* Bit 3 of the fitted-parts set is the zoom lens. */
    if (camera_power_up.mCamPartsSetFlg.IsUp(3) != 0)
    {
        /* PORT DEVIATION: read the current row's own L2/R2 slots (21/22)
         * rather than the ROM's over-index into the next preset row. */
        if (*paddat[22] != 0)               /* R2; ROM: paddat[0x30] */  /* 241 */
        {
            mZoomRate += 0.02f;                                         /* 242 */
            if (1.2f < mZoomRate)                                       /* 243 */
            {
                mZoomRate = 1.2f;                                       /* 244 */
            }
        }
        else if (*paddat[21] != 0)          /* L2; ROM: paddat[0x2f] */  /* 246 */
        {
            mZoomRate -= 0.02f;                                         /* 247 */
            if (mZoomRate < 0.8f)                                       /* 248 */
            {
                mZoomRate = 0.8f;                                       /* 249 */
            }
        }
    }
    else
    {
        mZoomRate = 1.0f;                                               /* 253 */
    }
}

float CNPlyrCamera::GetFOVRate(void)
{
    return mZoomRate * mFOV.Get();
}

/* --------------------------------------------------------------------------
 *  Shutter charge and the drain noise
 * ------------------------------------------------------------------------ */

void CNPlyrCamera::ResetCharge(void)
{
    charger.Reset(camera_film.GetFilmChargeSpd());                      /* 258 */
}

void CNPlyrCamera::ReqNoiseUp(void)
{                                                                       /* 265 */
    mNoSpiritGageTimer = 70;                                            /* 266 */
    mSpiritNoise.PitchFade(0x3800, 6);
    mSpiritNoise.Fade(0, 11);
}

void CNPlyrCamera::ReqNoiseReset(void)
{                                                                       /* 272 */
}
/* --------------------------------------------------------------------------
 *  Per-frame work
 * ------------------------------------------------------------------------ */
void CNPlyrCamera::Main(void)
{                                                                       /* 280 */
    int fcs;
    int iPitch;

    mMasterAlpha.Work();                                                /* 282 */
    mInAlpha.Work();                                                    /* 283 */
    hp.Work();                                                          /* 285 */
    filament.Work();                                                    /* 286 */
    search_mark.Work();                                                 /* 287 */

    if (mFOVTimer.Work() != 0)                                          /* 289 */
    {
        mFOV.Fade(1.0f, 15.0f);                                         /* 290 */
    }
    mFOV.Work();                                                        /* 292 */

    /* State 3 is "mSpeed < 0", i.e. the field is still narrowing. */
    if (mFOV.GetState() == 3)
    {
        mFcs.SetMax();
    }
    else
    {
        mFcs.SetAddVal(-42);
    }
    mFcs.Work();                                                        /* 298 */

    if (PlayerModeIsFinder() != 0)                                      /* 302 */
    {
        fcs = ((float)mCntFinder <= 20.0f)
                  ? 0x80 - (mCntFinder * 0x80) / 20
                  : 0;                                                  /* 303 */

        if (fcs != 0)                                                   /* 305 */
        {
            SetEffects_FOCUS(1, fcs);                                   /* 306 */
        }
        else
        {
            SetEffects_FOCUS(1, mFcs.Get());                            /* 308 */
        }

        if (charger.IsReady() != 0)                                     /* 310 */
        {
            film_no.BlinkOn();                                          /* 311 */
        }
        else
        {
            film_no.Init();                                             /* 313 */
        }

        mBonusShot.Work();                                              /* 317 */
        mDmgDisp.Work();                                                /* 318 */
        charger.Work(1);                                                /* 319 */
        ene_life.Work();                                                /* 320 */
        center_circle.Work();                                           /* 321 */
        center_cross.Work();                                            /* 322 */
        eq_tray.Work();                                                 /* 323 */
        film_no.Work();                                                 /* 324 */
        ZoomWork();                                                     /* 325 */
        sp.Work(camera_power_up.mCamPartsSetFlg.IsUp(2));
        if (mInWaiter.Work() != 0)                                      /* 328 */
        {
            mInAlpha.SetAddVal(0x10);
        }

        if (mNoSpiritGageTimer != 0)                                    /* 331 */
        {
            mNoSpiritGageTimer = (char)(mNoSpiritGageTimer - 1);        /* 333 */

            if (charger.IsReady() == 0)                                 /* 336 */
            {
                mSpiritGageAlpha.Set(0);
            }
        }
        else if (mpSpiritGage == (CSpiritGage *)0
                 || charger.IsReady() == 0)                             /* 341 */
        {
            mSpiritGageAlpha.Fade2(0, 4);
            mSpiritNoise.Stop(10);
            mSpiritGageScale.SetMax();
        }
        else
        {
            int iVol = SND_VOL_MAX
                       * (mpSpiritGage->GetPercent() * 70 / 100 + 30) / 100;
                                                                        /* 344 */
            iPitch = mpSpiritGage->GetPercent() * 40 + SND_PITCH_UNITY; /* 350 */

            if (mpSpiritGage->GetPercent() == 0)                        /* 351 */
            {
                mSpiritNoise.Stop(10);
                mSpiritGageAlpha.Fade2(0x28, 4);
            }
            else
            {
                if (mSpiritNoise.IsPlaying() == 0)
                {
                    mSpiritNoise.Play(15, 1, 1, 10, (SND_3D_SET *)0,
                                      iVol, iPitch);
                }
                else
                {
                    mSpiritNoise.Fade(iVol, 10);
                    mSpiritNoise.PitchFade(iPitch, 0);
                }

                mSpiritGageAlpha.Fade2(0x50, 4);
            }

            mSpiritGageScale.SetAddVal(-0x10);
        }

        mSpiritGageAlpha.Work();                                        /* 372 */
        mSpiritGageScale.Work();                                        /* 373 */

        if ((float)mCntFinder <= 20.0f)                                 /* 375 */
        {
            mCntFinder = (short)(mCntFinder + 1);                       /* 376 */
        }
    }
    else
    {
        charger.Work(0);                                                /* 379 */
        mSpiritNoise.Stop(10);
    }

    RemakeCameraStep(mDrawLockCnt != 0, GetFOVRate());
}
/* --------------------------------------------------------------------------
 *  Draw helpers
 * ------------------------------------------------------------------------ */

void CNPlyrCamera::CaptureCircleDraw(int fndr_mx, int fndr_my, int iAlpha)
{                                                                       /* 388 */
    DISP_SPRT ds;

    CopySprDToSpr(&ds, &n_finder_dat[FD_CAPTURE_CIRCLE]);               /* 393 */
    ds.r     = 0x80;                                                    /* 394 */
    ds.g     = 0x80;
    ds.b     = 0x80;
    ds.alpha = (u_char)iAlpha;                                          /* 395 */
    ds.x    += (float)fndr_mx;                                          /* 396 */
    ds.y    += (float)fndr_my;
    DispSprD(&ds);                                                      /* 397 */
}

void CNPlyrCamera::PhotoInfoDisp(int iDamage, int iScore, PHOTO_BONUS_SHOT bonus)
{                                                                       /* 401 */
    mDmgDisp.Req(iDamage, iScore, 60);                                  /* 402 */

    (void)bonus;
}

void CNPlyrCamera::PhotoInfoDispNew(int iDamage, int iScore,
                                    BONUS_SHOT_SCORE bonus)
{
    ene_life.SetDamage(iDamage);                                        /* 407 */
    mBonusShot.Req(iScore, bonus, 2);                                   /* 408 */
}

void CNPlyrCamera::GetFinderMovePos(float *fx, float *fy)
{                                                                       /* 498 */
    float fp[2];

    GetPlayerFinderPos(&fp[0], &fp[1]);                                 /* 500 */
    *fx = (float)(short)(int)(fp[0] - NPC_CENTER_X);                    /* 501 */
    *fy = (float)(short)(int)(fp[1] - NPC_CENTER_Y);                    /* 502 */
}
void CNPlyrCamera::Draw(void)
{
    float fx;
    float fy;
    int   fndr_mx;
    int   fndr_my;
    int   iAlpha;
    int   iSpiritGageAlpha;
    float iSpiritGageScale;
    static char aFilmTypeNo[5] = { 7, 14, 61, 90, 0 };   /* sdata 3f3568 */

    if (mDrawLockCnt != 0)                                              /* 412 */
    {
        return;
    }

    GetFinderMovePos(&fx, &fy);                                         /* 418 */
    fndr_mx = (int)fx;                                                  /* 419 */
    fndr_my = (int)(fy - GetFreqCamera() * 0.25f);                      /* 420 */

    if (PlayerModeIsFinder() != 0)                                      /* 423 */
    {
        iAlpha           = mMasterAlpha.Get() * mInAlpha.Get()
                           / mInAlpha.GetMax();
        iSpiritGageAlpha = mSpiritGageAlpha.Get() * iAlpha
                           / mMasterAlpha.GetMax();
        iSpiritGageScale = ((float)(mSpiritGageScale.Get() * 20
                                    / mSpiritGageScale.GetMax()) / 100.0f
                            + 1.0f)
                           * camera_power_up.GetRadiusRate();           /* 434 */

        if (mSpiritGageScale.Get() == mSpiritGageScale.GetMax())
        {
            iSpiritGageAlpha = 0;
        }

        PK2SendVram((uintptr_t)finder_buf, -1, -1, 0);                  /* 441 */

        /* PORT ADDITION -- defocus, darken and cast toward crimson everything
         * outside the ROM's own 640x448 frame in wide windows. */
        MioPan_RendererDrawFinderMask(mMasterAlpha.Get());

        eq_tray.RenzMarkDraw(fndr_mx, fndr_my, iAlpha);                 /* 443 */
        finder_base.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());         /* 444 */
        film_no.Draw(GetPlyrItemHaveNum(camera_film.mFilmType),
                     aFilmTypeNo[camera_film.mFilmType],
                     fndr_mx, fndr_my, mMasterAlpha.Get());

        /* PORT: the healing item the d-pad uses, under the film readout. */
        FinderDpadDraw(fndr_mx, fndr_my, mMasterAlpha.Get());
        if (camera_power_up.mCamPartsSetFlg.IsUp(0) != 0)
        {
            ene_life.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());        /* 451 */
        }

        if (camera_power_up.mAdditionFlg.IsUp(0) != 0)
        {
            sp.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());              /* 455 */
        }

        eq_tray.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());             /* 457 */
        CaptureCircleDraw(fndr_mx, fndr_my, iAlpha);                    /* 459 */
        center_circle.Draw(fndr_mx, fndr_my, iAlpha,
                           camera_power_up.GetRadiusRate());            /* 460 */
        center_cross.Draw(fndr_mx, fndr_my, iAlpha);                    /* 461 */
        charger.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());             /* 462 */
        search_mark.Draw(fndr_mx, fndr_my, mMasterAlpha.Get(),
                         camera_power_up.GetRadiusRate());              /* 463 */

        DrawSpiritGageBase(fndr_mx, fndr_my, iSpiritGageAlpha,
                           iSpiritGageScale);                           /* 466 */
        if (mpSpiritGage != (CSpiritGage *)0)                           /* 467 */
        {
            mpSpiritGage->Draw(fndr_mx, fndr_my, iSpiritGageAlpha,
                               iSpiritGageScale);                       /* 469 */
        }

        /* The needle and the HP bar come out of the other pak. */
        PK2SendVram((uintptr_t)pl_life_buf, -1, -1, 0);                 /* 472 */
        filament.Draw(fndr_mx, fndr_my, mMasterAlpha.Get(), 0);         /* 473 */
        hp.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());                  /* 474 */
        mBonusShot.Draw(fndr_mx, fndr_my);                              /* 475 */
    }
    else
    {
        PK2SendVram((uintptr_t)pl_life_buf, -1, -1, 0);                 /* 477 */
        filament.Draw(0x130, 0x1a2, 0x80, 1);                           /* 481 */
        hp.Draw(0x15, 0x1b, 0x80);                                      /* 482 */
    }                                                                   /* 486 */
}

void CNPlyrCamera::FrameReset(void)
{                                                                       /* 489 */
    center_circle.FrameReset();                                         /* 490 */
    filament.FrameReset();                                              /* 491 */
}
