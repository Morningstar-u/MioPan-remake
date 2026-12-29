// FILE: /home/zero_rom/zero2np/src/ingame/photo/n_plyr_camera.c
// Remake camera stepping moved exclusively to CameraMain() in map_camera.c.

#include "n_plyr_camera.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "../../common/utility2.h"
#include "../../common/variable.h"
#include "../../graphics/effect/effect.h"
#include "../../graphics/graph2d/g2d_draw.h"
#include "../../graphics/graph2d/tim2.h"
#include "../../graphics/graph3d/gra3d.h"
#include "../../ingame/item/prg/item.h"
#include "../../miopan/gameplay/miopan_remake_camera.h"
#include "../../miopan/io/miopan_touch_controls.h"
#include "../../miopan/rendering/miopan_renderer.h"
#include "../../system/eeiop/cddat.h"
#include "../../system/os/eecdvd.h"
#include "../../system/os/system.h"
#include "../../system/pad/pad.h"
#include "../event/prg/ev_macro.h"
#include "../plyr/player.h"
#include "finder.h"
#include "finder_dpad.h"
#include "freq_camera.h"
#include "n_finder_dat.h"

#define NPC_ZBUF_MASK       0x000000010a000118ULL
#define NPC_ALPHA_BLEND     0x44
#define NPC_TEST_ATE        0x0000000000030003ULL
#define NPC_CENTER_X        320.0f
#define NPC_CENTER_Y        224.0f
#define PL_FNDR_ADDR        TEX_2D_ADDR
#define PL_FNDR_BUF_END     0x019368c0
#define PK_N_FINDER         N_FINDER_PK2
#define PK_N_LIFE           N_LIFE_PK2
#define FD_KAKIWARI_TOP     0
#define FD_KAKIWARI_NUM     6
#define FD_FINDER_FRAME     9
#define FD_SPIRIT_GAGE_BASE 0x22
#define FD_CAPTURE_CIRCLE   0x39
#define SND_VOL_MAX         0x3fff
#define SND_PITCH_UNITY     0x1000

static int mIsSetup;
static int s_remake_touch_init;

#ifdef __cplusplus
extern "C" {
#endif

/* Link compatibility stub; movement is driven directly by player.c now. */
void MioPan_RemakeGetTouchMoveXZ(float *out_dx, float *out_dz)
{
    if (out_dx != nullptr) { *out_dx = 0.0f; }
    if (out_dz != nullptr) { *out_dz = 0.0f; }
}

#ifdef __cplusplus
}
#endif

void CFinderBase::DrawKakiwari(int off_x, int off_y, int iAlpha)
{
    DISP_SPRT ds;
    int       i;

    for (i = 0; i < FD_KAKIWARI_NUM; i++)
    {
        CopySprDToSpr(&ds, &n_finder_dat[FD_KAKIWARI_TOP + i]);
        ds.alphar = NPC_ALPHA_BLEND;
        ds.alpha  = (u_char)iAlpha;
        ds.test   = NPC_TEST_ATE;
        ds.zbuf   = NPC_ZBUF_MASK;
        ds.x     += (float)off_x;
        ds.y     += (float)off_y;
        DispSprD(&ds);
    }
}

void CFinderBase::Draw(int off_x, int off_y, int iAlpha)
{
    DISP_SPRT ds;

    DrawKakiwari(off_x, off_y, iAlpha);

    CopySprDToSpr(&ds, &n_finder_dat[FD_FINDER_FRAME]);
    ds.zbuf   = NPC_ZBUF_MASK;
    ds.alphar = NPC_ALPHA_BLEND;
    ds.alpha  = (u_char)iAlpha;
    ds.x     += (float)off_x;
    ds.y     += (float)off_y;
    DispSprD(&ds);
}

void CNPlyrCamera::Release(void)
{
    sp.Release();
}

void CNPlyrCamera::SetUp(void)
{
    int adrs;

    if (mIsSetup != 0)
    {
        return;
    }

    mIsSetup = 1;

    MioPan_RemakeCamInit();
    MioPan_TouchInit();
    s_remake_touch_init = 1;

    finder_buf = (void *)PL_FNDR_ADDR;
    LoadReq(PK_N_FINDER + GetLanguage(), (uintptr_t)finder_buf);
    pl_life_buf = (void *)GetAlignUp(
        (u_int)(uintptr_t)finder_buf + GetFileSize(PK_N_FINDER + GetLanguage()), 6);

    LoadReq(PK_N_LIFE + GetLanguage(), (uintptr_t)pl_life_buf);
    adrs = (int)GetAlignUp(
        (u_int)(uintptr_t)pl_life_buf + GetFileSize(PK_N_LIFE + GetLanguage()), 6);

    if (PL_FNDR_BUF_END < adrs)
    {
        printf("PL_FNDR_ADDR + PL_FNDR_SIZE + PL_LIFE_SIZE = 0x%x\n", PL_FNDR_BUF_END);
        PRINT_ASSERT("Finder PK Is Over Size 0x%x", adrs);
        return;
    }

    printf("Finder Pk2 End Adrs[0x%x] buffer End Adrs[0x%x]\n", adrs, PL_FNDR_BUF_END);
}

void CNPlyrCamera::DrawSpiritGageBase(int off_x, int off_y, int iAlpha, float fMasterScale)
{
    DISP_SPRT ds;
    float     fx  = (float)off_x;
    float     fy  = (float)off_y;
    float     fcx = (float)(off_x + 319);
    float     fcy = (float)(off_y + 225);

    for (int i = 0; i < 4; i++)
    {
        CopySprDToSpr(&ds, &n_finder_dat[FD_SPIRIT_GAGE_BASE + i]);
        ds.zbuf   = NPC_ZBUF_MASK;
        ds.alphar = NPC_ALPHA_BLEND;
        ds.alpha  = (u_char)iAlpha;
        ds.x     += fx;
        ds.y     += fy;
        ds.tex1   = 0x161;
        if (i >= 2)
        {
            ds.crx = fcx;
            ds.cry = fcy;
            ds.rot = 270.0f;
        }
        ds.csx = fcx;
        ds.csy = fcy;
        ds.scw = fMasterScale;
        ds.sch = fMasterScale;
        DispSprD(&ds);
    }
}

void CNPlyrCamera::FinderIn(void)
{
    mCntFinder = 0;
    eq_tray.Reset();
    mSpiritGageScale.SetMax();
    mBonusShot.Init();
    mMasterAlpha.SetAddVal(0x10);
    hp.FadeIn();
    center_circle.Init();
    mNoSpiritGageTimer = 0;
}

void CNPlyrCamera::FinderOut(void)
{
    mMasterAlpha.SetAddVal(-0x10);
    eq_tray.End();
    hp.FadeOut();
}

void CNPlyrCamera::DrawLock(void)               { mDrawLockCnt = (char)(mDrawLockCnt + 1); }
void CNPlyrCamera::DrawUnlock(void)             { mDrawLockCnt = (char)(mDrawLockCnt - 1); }
void CNPlyrCamera::InCircleDrawLock(int iCnt)   { mInWaiter.Wait((short)iCnt); mInAlpha.SetMin(); }

void CNPlyrCamera::Init(void)
{
    mDrawLockCnt = 0;
    filament.Init();
    hp.Init();
    sp.Init();
    center_cross.Init();
    mInAlpha.SetMax();
    mMasterAlpha.SetMin();
    ene_life.FrameLenSet(0.0f);
    film_no.Init();
    charger.Reset(camera_film.GetFilmChargeSpd());
    mSpiritGageAlpha.Set(0);
    mpSpiritGage = (CSpiritGage *)0;
    search_mark.Init();
    mInWaiter.Reset();
    mDmgDisp.Init();
    ReqNoiseReset();
    eq_tray.Init();
    mFcs.Init();
    mZoomRate = 1.0f;
    mFOV.Set(1.0f);
    mFOVTimer.Reset();
    mBonusShot.Init();

    MioPan_RemakeCamReset(plyr_wrk.cmn_wrk.mbox.rot[1]);
    if (s_remake_touch_init != 0)
    {
        MioPan_TouchReset();
    }
}

void CNPlyrCamera::ReqZoomIn(void)  { mFOV.Fade2(0.8f, 4.5f); mFOVTimer.Reset(); }
void CNPlyrCamera::ReqZoomOut(void) { mFOVTimer.Wait(60); }

void CNPlyrCamera::ZoomWork(void)
{
    if (camera_power_up.mCamPartsSetFlg.IsUp(3) != 0)
    {
        if (*paddat[22] != 0)
        {
            mZoomRate += 0.02f;
            if (1.2f < mZoomRate) { mZoomRate = 1.2f; }
        }
        else if (*paddat[21] != 0)
        {
            mZoomRate -= 0.02f;
            if (mZoomRate < 0.8f) { mZoomRate = 0.8f; }
        }
    }
    else
    {
        mZoomRate = 1.0f;
    }
}

float CNPlyrCamera::GetFOVRate(void)   { return mZoomRate * mFOV.Get(); }
void  CNPlyrCamera::ResetCharge(void)  { charger.Reset(camera_film.GetFilmChargeSpd()); }

void CNPlyrCamera::ReqNoiseUp(void)
{
    mNoSpiritGageTimer = 70;
    mSpiritNoise.PitchFade(0x3800, 6);
    mSpiritNoise.Fade(0, 11);
}

void CNPlyrCamera::ReqNoiseReset(void) {}

void CNPlyrCamera::Main(void)
{
    int fcs;
    int iPitch;

    mMasterAlpha.Work();
    mInAlpha.Work();
    hp.Work();
    filament.Work();
    search_mark.Work();

    if (mFOVTimer.Work() != 0)
    {
        mFOV.Fade(1.0f, 15.0f);
    }
    mFOV.Work();

    if (mFOV.GetState() == 3) { mFcs.SetMax(); }
    else                      { mFcs.SetAddVal(-42); }
    mFcs.Work();

    if (PlayerModeIsFinder() != 0)
    {
        fcs = ((float)mCntFinder <= 20.0f) ? (0x80 - (mCntFinder * 0x80) / 20) : 0;
        SetEffects_FOCUS(1, (fcs != 0) ? fcs : mFcs.Get());

        if (charger.IsReady() != 0) { film_no.BlinkOn(); }
        else                        { film_no.Init(); }

        mBonusShot.Work();
        mDmgDisp.Work();
        charger.Work(1);
        ene_life.Work();
        center_circle.Work();
        center_cross.Work();
        eq_tray.Work();
        film_no.Work();
        ZoomWork();
        sp.Work(camera_power_up.mCamPartsSetFlg.IsUp(2));
        if (mInWaiter.Work() != 0) { mInAlpha.SetAddVal(0x10); }

        if (mNoSpiritGageTimer != 0)
        {
            mNoSpiritGageTimer = (char)(mNoSpiritGageTimer - 1);
            if (charger.IsReady() == 0) { mSpiritGageAlpha.Set(0); }
        }
        else if (mpSpiritGage == (CSpiritGage *)0 || charger.IsReady() == 0)
        {
            mSpiritGageAlpha.Fade2(0, 4);
            mSpiritNoise.Stop(10);
            mSpiritGageScale.SetMax();
        }
        else
        {
            int iVol = SND_VOL_MAX * (mpSpiritGage->GetPercent() * 70 / 100 + 30) / 100;
            iPitch   = mpSpiritGage->GetPercent() * 40 + SND_PITCH_UNITY;

            if (mpSpiritGage->GetPercent() == 0)
            {
                mSpiritNoise.Stop(10);
                mSpiritGageAlpha.Fade2(0x28, 4);
            }
            else
            {
                if (mSpiritNoise.IsPlaying() == 0)
                {
                    mSpiritNoise.Play(15, 1, 1, 10, (SND_3D_SET *)0, iVol, iPitch);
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

        mSpiritGageAlpha.Work();
        mSpiritGageScale.Work();
        if ((float)mCntFinder <= 20.0f) { mCntFinder = (short)(mCntFinder + 1); }
    }
    else
    {
        charger.Work(0);
        mSpiritNoise.Stop(10);
    }
}

void CNPlyrCamera::CaptureCircleDraw(int fndr_mx, int fndr_my, int iAlpha)
{
    DISP_SPRT ds;
    CopySprDToSpr(&ds, &n_finder_dat[FD_CAPTURE_CIRCLE]);
    ds.r     = 0x80;
    ds.g     = 0x80;
    ds.b     = 0x80;
    ds.alpha = (u_char)iAlpha;
    ds.x    += (float)fndr_mx;
    ds.y    += (float)fndr_my;
    DispSprD(&ds);
}

void CNPlyrCamera::PhotoInfoDisp(int iDamage, int iScore, PHOTO_BONUS_SHOT bonus)
{
    mDmgDisp.Req(iDamage, iScore, 60);
    (void)bonus;
}

void CNPlyrCamera::PhotoInfoDispNew(int iDamage, int iScore, BONUS_SHOT_SCORE bonus)
{
    ene_life.SetDamage(iDamage);
    mBonusShot.Req(iScore, bonus, 2);
}

void CNPlyrCamera::GetFinderMovePos(float *fx, float *fy)
{
    float fp[2];
    GetPlayerFinderPos(&fp[0], &fp[1]);
    *fx = (float)(short)(int)(fp[0] - NPC_CENTER_X);
    *fy = (float)(short)(int)(fp[1] - NPC_CENTER_Y);
}

void CNPlyrCamera::Draw(void)
{
    float fx, fy;
    int   fndr_mx, fndr_my, iAlpha, iSpiritGageAlpha;
    float iSpiritGageScale;
    static char aFilmTypeNo[5] = { 7, 14, 61, 90, 0 };

    if (mDrawLockCnt != 0) { return; }

    GetFinderMovePos(&fx, &fy);
    fndr_mx = (int)fx;
    fndr_my = (int)(fy - GetFreqCamera() * 0.25f);

    if (PlayerModeIsFinder() != 0)
    {
        iAlpha           = mMasterAlpha.Get() * mInAlpha.Get() / mInAlpha.GetMax();
        iSpiritGageAlpha = mSpiritGageAlpha.Get() * iAlpha / mMasterAlpha.GetMax();
        iSpiritGageScale = ((float)(mSpiritGageScale.Get() * 20 / mSpiritGageScale.GetMax()) / 100.0f + 1.0f)
                           * camera_power_up.GetRadiusRate();
        if (mSpiritGageScale.Get() == mSpiritGageScale.GetMax()) { iSpiritGageAlpha = 0; }

        PK2SendVram((uintptr_t)finder_buf, -1, -1, 0);
        MioPan_RendererDrawFinderMask(mMasterAlpha.Get());
        eq_tray.RenzMarkDraw(fndr_mx, fndr_my, iAlpha);
        finder_base.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        film_no.Draw(GetPlyrItemHaveNum(camera_film.mFilmType),
                     aFilmTypeNo[camera_film.mFilmType],
                     fndr_mx, fndr_my, mMasterAlpha.Get());
        FinderDpadDraw(fndr_mx, fndr_my, mMasterAlpha.Get());
        if (camera_power_up.mCamPartsSetFlg.IsUp(0) != 0)
        {
            ene_life.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        }
        if (camera_power_up.mAdditionFlg.IsUp(0) != 0)
        {
            sp.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        }
        eq_tray.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        CaptureCircleDraw(fndr_mx, fndr_my, iAlpha);
        center_circle.Draw(fndr_mx, fndr_my, iAlpha, camera_power_up.GetRadiusRate());
        center_cross.Draw(fndr_mx, fndr_my, iAlpha);
        charger.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        search_mark.Draw(fndr_mx, fndr_my, mMasterAlpha.Get(), camera_power_up.GetRadiusRate());
        DrawSpiritGageBase(fndr_mx, fndr_my, iSpiritGageAlpha, iSpiritGageScale);
        if (mpSpiritGage != (CSpiritGage *)0)
        {
            mpSpiritGage->Draw(fndr_mx, fndr_my, iSpiritGageAlpha, iSpiritGageScale);
        }

        PK2SendVram((uintptr_t)pl_life_buf, -1, -1, 0);
        filament.Draw(fndr_mx, fndr_my, mMasterAlpha.Get(), 0);
        hp.Draw(fndr_mx, fndr_my, mMasterAlpha.Get());
        mBonusShot.Draw(fndr_mx, fndr_my);
    }
    else
    {
        PK2SendVram((uintptr_t)pl_life_buf, -1, -1, 0);
        filament.Draw(0x130, 0x1a2, 0x80, 1);
        hp.Draw(0x15, 0x1b, 0x80);
    }
}

void CNPlyrCamera::FrameReset(void)
{
    center_circle.FrameReset();
    filament.FrameReset();
}
