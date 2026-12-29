#include "miopan_remake_camera.h"
#include "miopan_camera_springs.h"

#include "../os/miopan_redraw.h"
#include "../rendering/miopan_scenery.h"

#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kDegToRad = kPi / 180.0f;
constexpr float kRadToDeg = 180.0f / kPi;

constexpr float kPitchMinRad = -70.0f * kDegToRad;
constexpr float kPitchMaxRad =  75.0f * kDegToRad;
constexpr float kDefaultAspectRatio = 16.0f / 9.0f;
constexpr float kMinAspectRatio = 0.01f;

constexpr float kHideDistM = 0.40f;
constexpr float kShowDistM = 0.48f;
constexpr float kTeleportSnapM = 0.85f;
constexpr float kMaxDt = 0.05f;

constexpr float kAutoFollowDelaySec = 0.45f;
constexpr float kManualGraceTouchSec = 0.75f;
constexpr float kManualGraceMouseSec = 1.00f;
constexpr float kShoulderFlipHoldSec = 0.25f;

constexpr int kMaxClassicScares = 32;

struct ClassicScareRule
{
    int         area_no;
    int         cam_data_type;
    const void *rect_ptr;
};

struct CameraState
{
    MioPan_RemakeCamConfig cfg;
    MioPan_RemakeCamOutput last;

    float cmd_yaw;
    float cmd_pitch;
    MioPan_Spring1D yaw_spring;
    MioPan_Spring1D pitch_spring;

    MioPan_Spring3D body_anchor;
    MioPan_Spring1D lateral_spring;
    MioPan_Spring1D pivot_h_spring;
    MioPan_Spring1D boom_spring;
    MioPan_Spring1D brake_boom_spring;
    MioPan_Spring1D brake_pitch_spring;
    MioPan_Spring1D vert_drop_spring;
    MioPan_Spring1D roll_spring;
    MioPan_Spring1D fov_spring;
    MioPan_Spring1D fov_pulse_spring;
    MioPan_Spring1D bob_x_spring;
    MioPan_Spring1D bob_y_spring;
    MioPan_Spring1D stair_pitch_spring;
    MioPan_Spring1D obscura_spring;
    MioPan_Spring1D focus_spring;
    MioPan_Spring1D shake_amp_spring;

    float collision_dist_m;
    float boom_hold_timer;
    float shoulder_side_sign;
    float flip_pressure_timer;
    float ceiling_tuck_m;
    int   hide_mesh;

    float prev_pos[3];
    float prev_speed_mps;
    float prev_body_yaw;
    float prev_cam_yaw;
    float prev_yaw_rate;
    float prev_vert_vel_mps;
    float peak_sprint_speed_mps;
    int   prev_sprinting;
    int   prev_dodging;
    int   prev_hit;
    int   prev_obscura_mode;
    int   has_prev_sample;
    int   should_back_pedal;

    float manual_grace_timer;
    float move_same_dir_timer;
    float move_no_look_timer;
    float breathe_time;
    float step_phase;
    float shake_time;
    float external_dt;
    int   has_external_dt;

    int   recentre_active;
    int   quick_turn_active;
    float quick_turn_target_yaw;
    int   pending_reset;
    int   pending_quick_turn;
    int   pending_shutter;

    float classic_t;
    int   view_active;
    int   initialized;

    ClassicScareRule scare_rules[kMaxClassicScares];
    int              scare_rule_count;
};

CameraState g_cam;

float Clamp(float v, float lo, float hi)
{
    if (!std::isfinite(v)) { return lo; }
    return v < lo ? lo : (v > hi ? hi : v);
}

float Lerp(float a, float b, float t)
{
    return a + (b - a) * Clamp(t, 0.0f, 1.0f);
}

float Smoothstep(float t)
{
    const float c = Clamp(t, 0.0f, 1.0f);
    return c * c * (3.0f - 2.0f * c);
}

float WrapAngle(float angle)
{
    if (!std::isfinite(angle)) { return 0.0f; }
    while (angle > kPi)  { angle -= kTwoPi; }
    while (angle < -kPi) { angle += kTwoPi; }
    return angle;
}

float SmoothNoise(float t)
{
    return std::sin(t * 1.13f) * 0.55f +
           std::sin(t * 2.41f + 1.3f) * 0.30f +
           std::sin(t * 4.77f + 2.9f) * 0.15f;
}

float Len3(const float v[3])
{
    return std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
}

bool Normalize3Safe(float v[3])
{
    const float len2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (len2 > 1e-10f && std::isfinite(len2))
    {
        const float inv = 1.0f / std::sqrt(len2);
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
        return true;
    }
    return false;
}

void Cross3(const float a[3], const float b[3], float out[3])
{
    out[0] = a[1] * b[2] - a[2] * b[1];
    out[1] = a[2] * b[0] - a[0] * b[2];
    out[2] = a[0] * b[1] - a[1] * b[0];
}

float Dot3(const float a[3], const float b[3])
{
    return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

void SlerpDir(const float a[3], const float b[3], float t, float out[3])
{
    float fa[3] = {a[0], a[1], a[2]};
    float fb[3] = {b[0], b[1], b[2]};
    if (!Normalize3Safe(fa)) { fa[0] = 0.0f; fa[1] = 0.0f; fa[2] = 1.0f; }
    if (!Normalize3Safe(fb)) { out[0] = fa[0]; out[1] = fa[1]; out[2] = fa[2]; return; }

    const float dot = Clamp(Dot3(fa, fb), -1.0f, 1.0f);
    if (dot > 0.9995f || dot < -0.9995f)
    {
        out[0] = Lerp(fa[0], fb[0], t);
        out[1] = Lerp(fa[1], fb[1], t);
        out[2] = Lerp(fa[2], fb[2], t);
        if (!Normalize3Safe(out)) { out[0] = fb[0]; out[1] = fb[1]; out[2] = fb[2]; }
        return;
    }

    const float theta = std::acos(dot);
    const float sin_theta = std::sin(theta);
    const float wa = std::sin((1.0f - t) * theta) / sin_theta;
    const float wb = std::sin(t * theta) / sin_theta;
    out[0] = fa[0] * wa + fb[0] * wb;
    out[1] = fa[1] * wa + fb[1] * wb;
    out[2] = fa[2] * wa + fb[2] * wb;
    Normalize3Safe(out);
}

void RotateAroundAxis(const float v[3], const float axis[3], float angle_rad, float out[3])
{
    const float c = std::cos(angle_rad);
    const float s = std::sin(angle_rad);
    float kxv[3];
    Cross3(axis, v, kxv);
    const float kdv = Dot3(axis, v);
    out[0] = v[0] * c + kxv[0] * s + axis[0] * kdv * (1.0f - c);
    out[1] = v[1] * c + kxv[1] * s + axis[1] * kdv * (1.0f - c);
    out[2] = v[2] * c + kxv[2] * s + axis[2] * kdv * (1.0f - c);
}

void BuildLookAtColumnMajor(const float eye[3],
                            const float target[3],
                            const float up_vec[3],
                            float out[16])
{
    float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    if (!Normalize3Safe(f)) { f[0] = 0.0f; f[1] = 0.0f; f[2] = 1.0f; }
    float s[3];
    Cross3(f, up_vec, s);
    if (!Normalize3Safe(s)) { s[0] = 1.0f; s[1] = 0.0f; s[2] = 0.0f; }
    float u[3];
    Cross3(s, f, u);

    out[0] = s[0];  out[4] = s[1];  out[8]  = s[2];  out[12] = -Dot3(s, eye);
    out[1] = u[0];  out[5] = u[1];  out[9]  = u[2];  out[13] = -Dot3(u, eye);
    out[2] = -f[0]; out[6] = -f[1]; out[10] = -f[2]; out[14] = Dot3(f, eye);
    out[3] = 0.0f;  out[7] = 0.0f;  out[11] = 0.0f;  out[15] = 1.0f;
}

void BuildReversedZProjection(float fov_deg,
                              float aspect,
                              float near_z,
                              float far_z,
                              float out[16])
{
    std::memset(out, 0, sizeof(float) * 16u);
    const float safe_fov = Clamp(fov_deg, 15.0f, 110.0f);
    const float f = 1.0f / std::tan(safe_fov * 0.5f * kDegToRad);
    const float safe_aspect = aspect > kMinAspectRatio ? aspect : kDefaultAspectRatio;
    const float denom = far_z - near_z;
    const float inv_denom = (std::fabs(denom) > 1e-6f) ? (1.0f / denom) : 1.0f;

    out[0]  = f / safe_aspect;
    out[5]  = f;
    out[10] = near_z * inv_denom;
    out[11] = -1.0f;
    out[14] = (far_z * near_z) * inv_denom;
}

void LoadDefaults(MioPan_RemakeCamConfig &c)
{
    std::memset(&c, 0, sizeof(c));
    c.enabled               = 1;
    c.bypass_fixed_cuts     = 1;
    c.hybrid_mode           = MIOPAN_REMAKE_HYBRID_SMOOTH;
    c.preserve_special_cam  = 1;
    c.preserve_battle_cam   = 0;
    c.force_classic_now     = 0;
    c.y_down_world          = 1;
    c.auto_camera           = 1;
    c.back_mode             = MIOPAN_REMAKE_BACK_SMART_COMBAT;
    c.invert_y              = 0;

    c.world_units_per_metre = 475.0f;
    c.shoulder_offset_x     = 0.36f;
    c.pivot_height_y        = 1.30f;
    c.base_boom_dist        = 1.52f;
    c.idle_boom_dist        = 1.40f;
    c.sprint_boom_dist      = 1.90f;
    c.combat_boom_dist      = 1.55f;
    c.base_fov_deg          = 49.0f;
    c.sprint_fov_bonus_deg  = 3.0f;
    c.rest_pitch_deg        = -4.5f;
    c.target_converge_m     = 10.0f;
    c.near_plane_m          = 0.12f;
    c.far_plane_m           = 500.0f;
    c.aspect_ratio          = kDefaultAspectRatio;

    c.sensitivity           = 1.0f;
    c.sensitivity_yaw       = 1.0f;
    c.sensitivity_pitch     = 0.85f;
    c.stick_deadzone        = 0.18f;
    c.stick_yaw_dps         = 155.0f;
    c.stick_pitch_dps       = 95.0f;
    c.auto_follow_strength  = 1.0f;
    c.ghost_assist_strength = 0.55f;

    c.lateral_omega         = 8.0f;
    c.lateral_zeta          = 0.82f;
    c.boom_omega            = 6.5f;
    c.boom_zeta             = 0.85f;
    c.brake_omega           = 16.0f;
    c.brake_zeta            = 0.65f;
    c.brake_bounce_strength = 1.0f;
    c.brake_nod_deg         = 1.15f;
    c.roll_max_deg          = 1.45f;
    c.dodge_whip_strength   = 1.0f;
    c.stride_bob_amp        = 1.0f;
    c.breathing_amp_m       = 0.003f;
    c.shutter_kick_strength = 1.0f;

    c.collision_radius_m    = 0.095f;
    c.wall_margin_m         = 0.055f;
    c.thin_ignore_m         = 0.125f;
    c.boom_hold_sec         = 0.20f;
    c.hybrid_blend_sec      = 0.40f;
}

void ApplyPreset(int preset_id)
{
    MioPan_RemakeCamConfig &c = g_cam.cfg;
    const int keep_en = c.enabled;
    const int keep_yd = c.y_down_world;
    const float keep_sc = c.world_units_per_metre;
    const float keep_ar = c.aspect_ratio;
    LoadDefaults(c);
    c.enabled = keep_en;
    c.y_down_world = keep_yd;
    c.world_units_per_metre = keep_sc;
    c.aspect_ratio = keep_ar;

    if (preset_id == 1)
    {
        c.shoulder_offset_x     = 0.34f;
        c.pivot_height_y        = 1.32f;
        c.idle_boom_dist        = 1.28f;
        c.base_boom_dist        = 1.40f;
        c.sprint_boom_dist      = 1.72f;
        c.combat_boom_dist      = 1.42f;
        c.base_fov_deg          = 47.0f;
        c.brake_bounce_strength = 1.25f;
    }
    else if (preset_id == 2)
    {
        c.shoulder_offset_x    = 0.40f;
        c.pivot_height_y       = 1.28f;
        c.idle_boom_dist       = 1.50f;
        c.base_boom_dist       = 1.65f;
        c.sprint_boom_dist     = 2.08f;
        c.combat_boom_dist     = 1.68f;
        c.base_fov_deg         = 53.0f;
        c.sprint_fov_bonus_deg = 4.0f;
    }
    else if (preset_id == 3)
    {
        c.hybrid_mode          = MIOPAN_REMAKE_HYBRID_SMOOTH;
        c.preserve_special_cam = 1;
        c.preserve_battle_cam  = 1;
        c.hybrid_blend_sec     = 0.35f;
    }
}

float ResolveAspectRatio(const MioPan_RemakeCamInput *in)
{
    if (in != nullptr && in->aspect_ratio > kMinAspectRatio) { return in->aspect_ratio; }
    if (g_cam.cfg.aspect_ratio > kMinAspectRatio) { return g_cam.cfg.aspect_ratio; }
    return kDefaultAspectRatio;
}

float CastRayMetres(const float origin[3],
                    const float dir[3],
                    float max_dist_m,
                    float radius_m,
                    bool use_scenery)
{
    if (!use_scenery || max_dist_m <= 0.0f) { return max_dist_m; }
    const float scale = std::max(g_cam.cfg.world_units_per_metre, 1.0f);
    const float hit_units = MioPan_SceneryCast(origin,
                                               dir,
                                               max_dist_m * scale,
                                               radius_m * scale,
                                               g_cam.cfg.thin_ignore_m * scale);
    return Clamp(hit_units / scale, 0.0f, max_dist_m);
}

void ResetAllSprings(float yaw_rad, const float *player_pos)
{
    const MioPan_RemakeCamConfig &c = g_cam.cfg;
    const float rest_pitch = c.rest_pitch_deg * kDegToRad;

    g_cam.cmd_yaw = WrapAngle(yaw_rad);
    g_cam.cmd_pitch = Clamp(rest_pitch, kPitchMinRad, kPitchMaxRad);
    MioPan_Spring1DReset(&g_cam.yaw_spring, g_cam.cmd_yaw);
    MioPan_Spring1DReset(&g_cam.pitch_spring, g_cam.cmd_pitch);

    if (player_pos != nullptr)
    {
        MioPan_Spring3DReset(&g_cam.body_anchor, player_pos);
        std::memcpy(g_cam.prev_pos, player_pos, sizeof(float) * 3u);
    }

    g_cam.shoulder_side_sign = (c.shoulder_offset_x < 0.0f) ? -1.0f : 1.0f;
    MioPan_Spring1DReset(&g_cam.lateral_spring, c.shoulder_offset_x);
    MioPan_Spring1DReset(&g_cam.pivot_h_spring, c.pivot_height_y);
    MioPan_Spring1DReset(&g_cam.boom_spring, c.idle_boom_dist);
    MioPan_Spring1DReset(&g_cam.brake_boom_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.brake_pitch_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.vert_drop_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.roll_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.fov_spring, c.base_fov_deg);
    MioPan_Spring1DReset(&g_cam.fov_pulse_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.bob_x_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.bob_y_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.stair_pitch_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.obscura_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.focus_spring, 0.0f);
    MioPan_Spring1DReset(&g_cam.shake_amp_spring, 0.0f);

    g_cam.collision_dist_m = c.idle_boom_dist;
    g_cam.boom_hold_timer = 0.0f;
    g_cam.flip_pressure_timer = 0.0f;
    g_cam.ceiling_tuck_m = 0.0f;
    g_cam.hide_mesh = 0;

    g_cam.prev_speed_mps = 0.0f;
    g_cam.prev_body_yaw = yaw_rad;
    g_cam.prev_cam_yaw = g_cam.cmd_yaw;
    g_cam.prev_yaw_rate = 0.0f;
    g_cam.prev_vert_vel_mps = 0.0f;
    g_cam.peak_sprint_speed_mps = 0.0f;
    g_cam.prev_sprinting = 0;
    g_cam.prev_dodging = 0;
    g_cam.prev_hit = 0;
    g_cam.prev_obscura_mode = 0;
    g_cam.has_prev_sample = (player_pos != nullptr) ? 1 : 0;

    g_cam.manual_grace_timer = 0.0f;
    g_cam.move_same_dir_timer = 0.0f;
    g_cam.move_no_look_timer = 0.0f;
    g_cam.recentre_active = 0;
    g_cam.quick_turn_active = 0;
    g_cam.step_phase = 0.0f;
    g_cam.classic_t = 0.0f;
}

void ShapeRightStick(float raw_x, float raw_y, float deadzone, float *out_x, float *out_y)
{
    const float dz = Clamp(deadzone, 0.02f, 0.50f);
    const float x = (std::fabs(raw_x) < 0.08f) ? 0.0f : Clamp(raw_x, -1.0f, 1.0f);
    const float y = (std::fabs(raw_y) < 0.08f) ? 0.0f : Clamp(raw_y, -1.0f, 1.0f);
    const float mag = std::sqrt(x * x + y * y);
    if (mag <= dz)
    {
        *out_x = 0.0f;
        *out_y = 0.0f;
        return;
    }
    const float t = Clamp((mag - dz) / (1.0f - dz), 0.0f, 1.0f);
    const float gain = (t * t) / mag;
    *out_x = x * gain;
    *out_y = y * gain;
}

void TriggerBrakeImpulse(float energy01, float strength, float nod_deg)
{
    const float e = Clamp(energy01, 0.0f, 1.0f) * std::max(strength, 0.0f);
    if (e < 0.05f) { return; }
    MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, -2.85f * e);
    MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, -(nod_deg * 21.0f * kDegToRad) * e);
    MioPan_Spring1DImpulse(&g_cam.vert_drop_spring, -0.45f * e);
    MioPan_Spring1DImpulse(&g_cam.fov_pulse_spring, -24.0f * e);
}

} // namespace

MIOPAN_POSED(g_cam);

extern "C" {

void MioPan_RemakeCamInit(void)
{
    g_cam = CameraState{};
    LoadDefaults(g_cam.cfg);
    ResetAllSprings(0.0f, nullptr);
    g_cam.initialized = 1;
}

void MioPan_RemakeCamReset(float initial_yaw_rad)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    ResetAllSprings(initial_yaw_rad, g_cam.has_prev_sample ? g_cam.prev_pos : nullptr);
}

void MioPan_RemakeCamSetConfig(const MioPan_RemakeCamConfig *cfg)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    if (cfg != nullptr)
    {
        const float prev_aspect = (g_cam.cfg.aspect_ratio > kMinAspectRatio)
                                      ? g_cam.cfg.aspect_ratio
                                      : kDefaultAspectRatio;
        g_cam.cfg = *cfg;
        if (g_cam.cfg.aspect_ratio <= kMinAspectRatio)
        {
            g_cam.cfg.aspect_ratio = prev_aspect;
        }
    }
}

void MioPan_RemakeCamGetConfig(MioPan_RemakeCamConfig *out_cfg)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    if (out_cfg != nullptr) { *out_cfg = g_cam.cfg; }
}

void MioPan_RemakeCamSetAspect(float aspect)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    if (aspect > kMinAspectRatio) { g_cam.cfg.aspect_ratio = aspect; }
}

void MioPan_RemakeCamSetExternalDeltaTime(float dt_sec)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    if (std::isfinite(dt_sec) && dt_sec > 0.0f)
    {
        g_cam.external_dt = Clamp(dt_sec, 0.0005f, kMaxDt);
        g_cam.has_external_dt = 1;
    }
}

void MioPan_RemakeCamGetLastOutput(MioPan_RemakeCamOutput *out)
{
    if (out != nullptr) { *out = g_cam.last; }
}

int MioPan_RemakeCamEnabled(void)
{
    if (!g_cam.initialized) { return 0; }
    return (g_cam.cfg.enabled != 0 && g_cam.cfg.bypass_fixed_cuts != 0) ? 1 : 0;
}

int MioPan_RemakeCamViewActive(void)
{
    return (MioPan_RemakeCamEnabled() != 0 && g_cam.view_active != 0 &&
            g_cam.cfg.force_classic_now == 0 && g_cam.last.using_classic_pose == 0) ? 1 : 0;
}

float MioPan_RemakeCamGetYaw(void)         { return g_cam.initialized ? g_cam.yaw_spring.value : 0.0f; }
float MioPan_RemakeCamGetPitch(void)       { return g_cam.initialized ? g_cam.pitch_spring.value : 0.0f; }
float MioPan_RemakeCamGetRoll(void)        { return g_cam.initialized ? g_cam.last.roll_rad : 0.0f; }
int   MioPan_RemakeCamHidesPlayer(void)    { return (MioPan_RemakeCamViewActive() != 0 && g_cam.hide_mesh != 0) ? 1 : 0; }
int   MioPan_RemakeCamShouldBackPedal(void){ return (MioPan_RemakeCamViewActive() != 0 && g_cam.should_back_pedal != 0) ? 1 : 0; }

void MioPan_RemakeCamSetViewActive(int active)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    g_cam.view_active = active ? 1 : 0;
}

void MioPan_RemakeCamYield(void)
{
    if (!g_cam.initialized) { return; }
    g_cam.view_active = 0;
    g_cam.should_back_pedal = 0;
    g_cam.hide_mesh = 0;
    g_cam.last.roll_rad = 0.0f;
}

void MioPan_RemakeCamRequestReset(void)     { if (g_cam.initialized) { g_cam.pending_reset = 1; } }
void MioPan_RemakeCamRequestQuickTurn(void) { if (g_cam.initialized) { g_cam.pending_quick_turn = 1; } }
void MioPan_RemakeCamNotifyShutter(void)    { if (g_cam.initialized) { g_cam.pending_shutter = 1; } }

void MioPan_RemakeCamClearClassicScares(void)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    g_cam.scare_rule_count = 0;
}

int MioPan_RemakeCamAddClassicScare(int area_no, int cam_data_type, const void *rect_ptr)
{
    if (!g_cam.initialized) { MioPan_RemakeCamInit(); }
    if (g_cam.scare_rule_count >= kMaxClassicScares) { return 0; }
    ClassicScareRule &r = g_cam.scare_rules[g_cam.scare_rule_count++];
    r.area_no = area_no;
    r.cam_data_type = cam_data_type;
    r.rect_ptr = rect_ptr;
    return 1;
}

int MioPan_RemakeCamIsClassicScare(int area_no, int cam_data_type, const void *rect_ptr)
{
    if (!g_cam.initialized) { return 0; }
    for (int i = 0; i < g_cam.scare_rule_count; ++i)
    {
        const ClassicScareRule &r = g_cam.scare_rules[i];
        const bool area_ok = (r.area_no < 0 || r.area_no == area_no);
        const bool type_ok = (r.cam_data_type < 0 || r.cam_data_type == cam_data_type);
        const bool rect_ok = (r.rect_ptr == nullptr || r.rect_ptr == rect_ptr);
        if (area_ok && type_ok && rect_ok) { return 1; }
    }
    return 0;
}

void MioPan_RemakeCamComputeMoveXZ(float move_x,
                                   float move_y,
                                   float *out_world_dx,
                                   float *out_world_dz)
{
    const float yaw = g_cam.initialized ? g_cam.yaw_spring.value : 0.0f;
    const float sy = std::sin(yaw);
    const float cy = std::cos(yaw);
    if (out_world_dx != nullptr) { *out_world_dx = sy * move_y + cy * move_x; }
    if (out_world_dz != nullptr) { *out_world_dz = cy * move_y - sy * move_x; }
}
void MioPan_RemakeCamUpdate(const MioPan_RemakeCamInput *in,
                            MioPan_RemakeCamOutput *out)
{
    if (!g_cam.initialized)
    {
        MioPan_RemakeCamInit();
    }
    if (in == nullptr || out == nullptr)
    {
        return;
    }

    const MioPan_RemakeCamConfig &c = g_cam.cfg;
    const float scale = std::max(c.world_units_per_metre, 1.0f);
    const float up_sign = (c.y_down_world != 0) ? -1.0f : 1.0f;
    const bool use_cast = (in->use_scenery_cast != 0);
    const float forecast_share = (in->forecast_share > 0.0f && std::isfinite(in->forecast_share))
                                     ? Clamp(in->forecast_share, 0.05f, 1.0f)
                                     : 1.0f;

    float base_dt = (g_cam.has_external_dt != 0) ? g_cam.external_dt : in->dt;
    g_cam.has_external_dt = 0;
    if (!std::isfinite(base_dt) || base_dt <= 0.0f)
    {
        base_dt = 1.0f / 60.0f;
    }
    const float dt = Clamp(base_dt * forecast_share, 0.0f, kMaxDt);
    const float safe_dt = (dt > 1e-5f) ? dt : (1.0f / 60.0f);
    const float tick_hz = (in->tick_rate_hz > 1.0f && std::isfinite(in->tick_rate_hz))
                              ? in->tick_rate_hz
                              : 30.0f;

    /* Teleport / door warp snap protection */
    const float ref_prev[3] = {
        in->has_prev_pos ? in->player_prev_pos[0] : g_cam.prev_pos[0],
        in->has_prev_pos ? in->player_prev_pos[1] : g_cam.prev_pos[1],
        in->has_prev_pos ? in->player_prev_pos[2] : g_cam.prev_pos[2],
    };
    const float jump_vec[3] = {
        (in->player_pos[0] - ref_prev[0]) / scale,
        (in->player_pos[1] - ref_prev[1]) / scale,
        (in->player_pos[2] - ref_prev[2]) / scale,
    };
    const bool teleported = (g_cam.has_prev_sample == 0) || (Len3(jump_vec) > kTeleportSnapM);
    if (teleported)
    {
        const float keep_yaw = (g_cam.has_prev_sample == 0) ? in->player_yaw_rad : g_cam.cmd_yaw;
        ResetAllSprings(keep_yaw, in->player_pos);
    }

    /* Post-collision velocity vs commanded acceleration */
    const float actual_dx_m = (in->player_pos[0] - g_cam.prev_pos[0]) / scale;
    const float actual_dy_m = (in->player_pos[1] - g_cam.prev_pos[1]) / scale;
    const float actual_dz_m = (in->player_pos[2] - g_cam.prev_pos[2]) / scale;
    const float actual_vel_xz_m = std::sqrt(actual_dx_m * actual_dx_m + actual_dz_m * actual_dz_m);
    const float actual_speed_mps = (!teleported && dt > 1e-5f)
                                       ? (actual_vel_xz_m / safe_dt)
                                       : std::max(in->player_speed_mps, 0.0f);
    const float vert_vel_mps = (!teleported && dt > 1e-5f) ? ((actual_dy_m * up_sign) / safe_dt) : 0.0f;

    const float mv_now_m[3] = {
        (in->player_mv[0] * tick_hz) / scale,
        (in->player_mv[1] * tick_hz) / scale,
        (in->player_mv[2] * tick_hz) / scale,
    };
    const float mv_prev_m[3] = {
        (in->player_bmv[0] * tick_hz) / scale,
        (in->player_bmv[1] * tick_hz) / scale,
        (in->player_bmv[2] * tick_hz) / scale,
    };
    const float cmd_speed_mps = std::sqrt(mv_now_m[0] * mv_now_m[0] + mv_now_m[2] * mv_now_m[2]);
    const float wall_move_gate = (cmd_speed_mps > 0.20f)
                                     ? Clamp(actual_speed_mps / (cmd_speed_mps * 0.55f), 0.0f, 1.0f)
                                     : 1.0f;
    const float accel_mps2[3] = {
        ((mv_now_m[0] - mv_prev_m[0]) / safe_dt) * wall_move_gate,
        0.0f,
        ((mv_now_m[2] - mv_prev_m[2]) / safe_dt) * wall_move_gate,
    };

    const bool is_moving = (actual_speed_mps > 0.18f);
    const bool is_sprinting = (in->is_sprinting != 0 && actual_speed_mps > 0.55f);
    if (is_sprinting)
    {
        g_cam.peak_sprint_speed_mps = std::max(g_cam.peak_sprint_speed_mps, actual_speed_mps);
    }

    /* Manual look input (Touch / Mouse / Gamepad Right Stick) */
    const float obscura_sens_scale = Lerp(1.0f, 0.72f, Clamp(g_cam.obscura_spring.value, 0.0f, 1.0f));
    const float sens_y = std::max(c.sensitivity * c.sensitivity_yaw, 0.05f) * obscura_sens_scale;
    const float sens_p = std::max(c.sensitivity * c.sensitivity_pitch, 0.05f) * obscura_sens_scale;
    const float pitch_sign = (c.invert_y != 0) ? -1.0f : 1.0f;

    float stick_x = 0.0f;
    float stick_y = 0.0f;
    ShapeRightStick(in->stick_look_x, in->stick_look_y, c.stick_deadzone, &stick_x, &stick_y);

    const float stick_dyaw    = stick_x * (c.stick_yaw_dps * kDegToRad) * sens_y * dt;
    const float stick_dpitch  = stick_y * (c.stick_pitch_dps * kDegToRad) * sens_p * pitch_sign * dt;
    const float direct_dyaw   = in->look_delta_yaw_rad * sens_y;
    const float direct_dpitch = in->look_delta_pitch_rad * sens_p * pitch_sign;

    const float total_dyaw   = direct_dyaw + stick_dyaw;
    const float total_dpitch = direct_dpitch + stick_dpitch;
    const bool has_direct_look = (std::fabs(direct_dyaw) > 1e-6f || std::fabs(direct_dpitch) > 1e-6f);
    const bool has_stick_look  = (std::fabs(stick_dyaw) > 1e-6f || std::fabs(stick_dpitch) > 1e-6f);
    const bool has_manual_look = (has_direct_look || has_stick_look);

    if (has_manual_look)
    {
        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + total_dyaw);
        g_cam.cmd_pitch = Clamp(g_cam.cmd_pitch + total_dpitch, kPitchMinRad, kPitchMaxRad);
        g_cam.manual_grace_timer = (in->is_manual_touch_or_mouse != 0 && has_direct_look)
                                       ? kManualGraceMouseSec
                                       : kManualGraceTouchSec;
        g_cam.move_no_look_timer = 0.0f;
        g_cam.recentre_active = 0;
        g_cam.quick_turn_active = 0;
    }
    else
    {
        g_cam.manual_grace_timer = std::max(0.0f, g_cam.manual_grace_timer - dt);
    }

    if (in->reset_requested != 0 || g_cam.pending_reset != 0)
    {
        g_cam.recentre_active = 1;
        g_cam.quick_turn_active = 0;
        g_cam.pending_reset = 0;
    }
    if (in->quick_turn_requested != 0 || g_cam.pending_quick_turn != 0)
    {
        g_cam.quick_turn_active = 1;
        g_cam.recentre_active = 0;
        g_cam.quick_turn_target_yaw = WrapAngle(g_cam.cmd_yaw + kPi);
        g_cam.pending_quick_turn = 0;
    }

    /* LOS-filtered ghost focus & combat back-pedal */
    const float sy_cur = std::sin(g_cam.yaw_spring.value);
    const float cy_cur = std::cos(g_cam.yaw_spring.value);
    const float fwd_xz[3]   = {sy_cur, 0.0f, cy_cur};
    const float right_xz[3] = {cy_cur, 0.0f, -sy_cur};
    const float world_up[3] = {0.0f, up_sign, 0.0f};

    float target_focus = 0.0f;
    float target_ghost_yaw_bias = 0.0f;
    bool ghost_in_front = false;

    if (in->has_active_ghost != 0 && in->nearest_ghost_dist_m > 0.05f && in->nearest_ghost_dist_m < 6.0f)
    {
        float to_g[3] = {
            (in->ghost_world_pos[0] - in->player_pos[0]) / scale,
            (in->ghost_world_pos[1] - in->player_pos[1]) / scale,
            (in->ghost_world_pos[2] - in->player_pos[2]) / scale,
        };
        const float gdist = Len3(to_g);
        if (gdist > 0.05f && Normalize3Safe(to_g))
        {
            const float gdot = to_g[0] * fwd_xz[0] + to_g[2] * fwd_xz[2];
            if (gdot > 0.35f)
            {
                bool los_ok = true;
                if (use_cast)
                {
                    float g_origin[3] = {
                        in->player_pos[0],
                        in->player_pos[1] + up_sign * (c.pivot_height_y * scale),
                        in->player_pos[2],
                    };
                    const float hit_m = CastRayMetres(g_origin, to_g, gdist, 0.04f, true);
                    los_ok = (hit_m >= gdist - 0.35f);
                }
                if (los_ok)
                {
                    ghost_in_front = true;
                    target_focus = Clamp(1.0f - (in->nearest_ghost_dist_m / 5.0f), 0.0f, 1.0f);
                    const float g_yaw = std::atan2(to_g[0], to_g[2]);
                    const float g_diff = WrapAngle(g_yaw - g_cam.cmd_yaw);
                    const float aim_bias = WrapAngle(g_diff - (6.0f * kDegToRad * g_cam.shoulder_side_sign));
                    target_ghost_yaw_bias = Clamp(aim_bias, -14.0f * kDegToRad, 14.0f * kDegToRad) *
                                            Clamp(c.ghost_assist_strength, 0.0f, 1.0f);
                }
            }
        }
    }

    if (c.back_mode == MIOPAN_REMAKE_BACK_ALWAYS_PEDAL)
    {
        g_cam.should_back_pedal = 1;
    }
    else if (c.back_mode == MIOPAN_REMAKE_BACK_ALWAYS_TURN)
    {
        g_cam.should_back_pedal = 0;
    }
    else
    {
        g_cam.should_back_pedal = (in->is_in_battle != 0 && ghost_in_front) ? 1 : 0;
    }

    /* Full-Auto Smart Camera */
    if (g_cam.recentre_active != 0)
    {
        const float diff = WrapAngle(in->player_yaw_rad - g_cam.cmd_yaw);
        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + diff * Clamp(10.0f * dt, 0.0f, 1.0f));
        g_cam.cmd_pitch = Lerp(g_cam.cmd_pitch, c.rest_pitch_deg * kDegToRad, 8.0f * dt);
        if (std::fabs(diff) < 0.8f * kDegToRad) { g_cam.recentre_active = 0; }
    }
    else if (g_cam.quick_turn_active != 0)
    {
        const float diff = WrapAngle(g_cam.quick_turn_target_yaw - g_cam.cmd_yaw);
        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + diff * Clamp(16.0f * dt, 0.0f, 1.0f));
        if (std::fabs(diff) < 1.0f * kDegToRad) { g_cam.quick_turn_active = 0; }
    }
    else if (c.auto_camera != 0 &&
             !has_manual_look &&
             g_cam.manual_grace_timer <= 0.0f &&
             in->is_obscura_mode == 0)
    {
        if (is_moving && actual_speed_mps > 0.35f)
        {
            g_cam.move_no_look_timer += dt;
            const float turn_to_body = WrapAngle(in->player_yaw_rad - g_cam.cmd_yaw);
            const float abs_turn_deg = std::fabs(turn_to_body) * kRadToDeg;

            if (g_cam.should_back_pedal != 0 && ghost_in_front)
            {
                g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + target_ghost_yaw_bias * 2.2f * dt);
            }
            else if (g_cam.move_no_look_timer >= kAutoFollowDelaySec)
            {
                bool allow_orbit = false;
                float follow_rate = 0.0f;

                if (abs_turn_deg >= 20.0f && abs_turn_deg <= 125.0f)
                {
                    g_cam.move_same_dir_timer = 0.0f;
                    allow_orbit = true;
                    follow_rate = 1.65f;
                }
                else if (abs_turn_deg > 125.0f)
                {
                    g_cam.move_same_dir_timer += dt;
                    if (g_cam.move_same_dir_timer > 0.55f)
                    {
                        allow_orbit = true;
                        follow_rate = 1.15f;
                    }
                }
                else
                {
                    g_cam.move_same_dir_timer = 0.0f;
                }

                if (allow_orbit)
                {
                    const float orbit_side = (turn_to_body > 0.0f) ? -1.0f : 1.0f;
                    const float side_dir[3] = {
                        right_xz[0] * orbit_side,
                        0.0f,
                        right_xz[2] * orbit_side,
                    };
                    float probe_o[3] = {
                        in->player_pos[0],
                        in->player_pos[1] + up_sign * (c.pivot_height_y * scale),
                        in->player_pos[2],
                    };
                    const float clear_m = CastRayMetres(probe_o, side_dir, 0.90f, 0.08f, use_cast);
                    if (clear_m > 0.45f)
                    {
                        const float k = follow_rate * Clamp(c.auto_follow_strength, 0.0f, 2.0f) * dt;
                        g_cam.cmd_yaw = WrapAngle(g_cam.cmd_yaw + turn_to_body * Clamp(k, 0.0f, 0.25f));
                    }
                }
            }

            if (g_cam.move_no_look_timer >= 0.85f && in->is_stairs_up == 0 && in->is_stairs_down == 0)
            {
                const float rest = c.rest_pitch_deg * kDegToRad;
                g_cam.cmd_pitch = Lerp(g_cam.cmd_pitch, rest, 0.65f * Clamp(c.auto_follow_strength, 0.0f, 2.0f) * dt);
            }
        }
        else
        {
            g_cam.move_no_look_timer = 0.0f;
            g_cam.move_same_dir_timer = 0.0f;
        }
    }
    else
    {
        g_cam.move_same_dir_timer = 0.0f;
    }

    /* Dual-speed orientation damping */
    const float look_omega = (has_direct_look && in->is_manual_touch_or_mouse != 0)
                                 ? 36.0f
                                 : (has_stick_look ? 20.0f : 14.0f);
    const float yaw_smoothed = MioPan_SpringAngleStep(&g_cam.yaw_spring, g_cam.cmd_yaw, look_omega, 1.0f, dt);
    const float pitch_smoothed = Clamp(MioPan_Spring1DStep(&g_cam.pitch_spring, g_cam.cmd_pitch, look_omega, 1.0f, dt),
                                       kPitchMinRad, kPitchMaxRad);

    float stair_pitch_target = 0.0f;
    if (in->is_stairs_up != 0)        { stair_pitch_target =  3.5f * kDegToRad; }
    else if (in->is_stairs_down != 0) { stair_pitch_target = -5.5f * kDegToRad; }
    const float stair_pitch = MioPan_Spring1DStep(&g_cam.stair_pitch_spring, stair_pitch_target, 4.0f, 1.0f, dt);

    /* Local camera basis & impulses */
    const float sy = std::sin(yaw_smoothed);
    const float cy = std::cos(yaw_smoothed);
    const float cam_fwd_xz[3]    = {sy, 0.0f, cy};
    const float cam_right_xz[3]  = {cy, 0.0f, -sy};
    const float cam_neg_right[3] = {-cy, 0.0f, sy};

    const float accel_right = accel_mps2[0] * cam_right_xz[0] + accel_mps2[2] * cam_right_xz[2];
    const float body_yaw_rate = (!teleported && dt > 1e-5f)
                                    ? WrapAngle(in->player_yaw_rad - g_cam.prev_body_yaw) / safe_dt
                                    : 0.0f;
    const float cam_yaw_rate = (!teleported && dt > 1e-5f)
                                   ? WrapAngle(yaw_smoothed - g_cam.prev_cam_yaw) / safe_dt
                                   : 0.0f;

    const bool stopped_from_sprint = (g_cam.prev_sprinting != 0 && !is_sprinting && actual_speed_mps < 0.70f);
    const bool sharp_decel = (g_cam.prev_speed_mps > 0.65f && actual_speed_mps < g_cam.prev_speed_mps - 1.15f);
    if (!teleported && (stopped_from_sprint || sharp_decel) && in->is_obscura_mode == 0)
    {
        const float ref_v = std::max(g_cam.peak_sprint_speed_mps, 2.2f);
        const float r = g_cam.prev_speed_mps / ref_v;
        const float e = Clamp(r * r, 0.15f, 1.0f);
        TriggerBrakeImpulse(e, c.brake_bounce_strength, c.brake_nod_deg);
        if (stopped_from_sprint) { g_cam.peak_sprint_speed_mps = 0.0f; }
    }

    if (!teleported && g_cam.prev_sprinting == 0 && is_sprinting && in->is_obscura_mode == 0)
    {
        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 1.35f * c.brake_bounce_strength);
        MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, 0.55f * 16.0f * kDegToRad);
        MioPan_Spring1DImpulse(&g_cam.fov_pulse_spring, 18.0f);
    }

    if (!teleported && in->is_dodging != 0 && g_cam.prev_dodging == 0)
    {
        const float d_str = std::max(c.dodge_whip_strength, 0.0f);
        const float lat_dir = (accel_right >= 0.0f) ? 1.0f : -1.0f;
        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 3.10f * d_str);
        MioPan_Spring1DImpulse(&g_cam.lateral_spring, -0.75f * lat_dir * d_str);
        MioPan_Spring1DImpulse(&g_cam.roll_spring, (1.85f * kDegToRad) * 14.0f * lat_dir * d_str);
        MioPan_Spring1DImpulse(&g_cam.vert_drop_spring, -0.55f * d_str);
        MioPan_Spring1DImpulse(&g_cam.fov_pulse_spring, 30.0f * d_str);
        MioPan_Spring1DImpulse(&g_cam.shake_amp_spring, 0.025f * d_str);
    }

    if (!teleported && in->is_hit_flinch != 0 && g_cam.prev_hit == 0)
    {
        const float kick_mul = (in->hit_dmg_type == 2) ? 1.35f : 0.85f;
        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 2.60f * kick_mul);
        MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, 1.45f * 18.0f * kDegToRad * kick_mul);
        MioPan_Spring1DImpulse(&g_cam.roll_spring, (1.8f * kDegToRad) * 14.0f * g_cam.shoulder_side_sign * kick_mul);
        MioPan_Spring1DImpulse(&g_cam.shake_amp_spring, 0.045f * kick_mul);
    }

    if (in->is_obscura_lowering != 0 && g_cam.prev_obscura_mode == 1)
    {
        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, 0.90f);
        MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, -(0.55f * 14.0f * kDegToRad));
    }

    if (in->shutter_fired != 0 || g_cam.pending_shutter != 0)
    {
        const float s_k = std::max(c.shutter_kick_strength, 0.0f);
        MioPan_Spring1DImpulse(&g_cam.brake_boom_spring, -0.45f * s_k);
        MioPan_Spring1DImpulse(&g_cam.brake_pitch_spring, (0.65f * 18.0f * kDegToRad) * s_k);
        MioPan_Spring1DImpulse(&g_cam.shake_amp_spring, 0.018f * s_k);
        g_cam.pending_shutter = 0;
    }

    if (!teleported && std::fabs(vert_vel_mps - g_cam.prev_vert_vel_mps) > 1.8f)
    {
        MioPan_Spring1DImpulse(&g_cam.vert_drop_spring,
                               Clamp((vert_vel_mps - g_cam.prev_vert_vel_mps) * 0.06f, -0.25f, 0.25f));
    }

    /* Boom, pivot height, FOV, Obscura & ghost focus */
    float desired_boom = c.base_boom_dist;
    float desired_fov = c.base_fov_deg;
    float desired_pivot_y = c.pivot_height_y;

    if (in->is_crouching != 0)
    {
        desired_pivot_y = 0.88f;
        desired_boom = 1.02f;
        desired_fov = c.base_fov_deg - 2.0f;
    }
    else if (is_sprinting)
    {
        desired_boom = c.sprint_boom_dist;
        desired_fov = c.base_fov_deg + c.sprint_fov_bonus_deg;
    }
    else if (in->is_in_battle != 0 && ghost_in_front)
    {
        desired_boom = c.combat_boom_dist;
        desired_fov = c.base_fov_deg - 1.0f;
    }
    else if (!is_moving)
    {
        desired_boom = c.idle_boom_dist;
    }

    const float focus_w = MioPan_Spring1DStep(&g_cam.focus_spring, target_focus, 5.0f, 1.0f, dt);
    desired_boom -= 0.12f * focus_w;

    const float target_obscura = (in->is_obscura_mode != 0) ? 1.0f : 0.0f;
    const float obs_omega = (in->is_obscura_mode != 0) ? 16.0f : 12.0f;
    const float obs_zeta  = (in->is_obscura_mode != 0) ? 0.92f : 0.78f;
    const float obscura_blend = Clamp(MioPan_Spring1DStep(&g_cam.obscura_spring, target_obscura, obs_omega, obs_zeta, dt),
                                      0.0f, 1.0f);

    const float obscura_zoom = (in->obscura_fov_scale > kMinAspectRatio)
                                   ? Clamp(in->obscura_fov_scale, 0.5f, 1.5f)
                                   : 1.0f;
    const float focused_fov = desired_fov - 3.5f * focus_w;
    const float final_target_fov = Lerp(focused_fov, 42.0f * obscura_zoom, obscura_blend);
    const float fov_pulse = MioPan_Spring1DStep(&g_cam.fov_pulse_spring, 0.0f, 14.0f, 0.72f, dt);
    const float final_fov = Clamp(MioPan_Spring1DStep(&g_cam.fov_spring, final_target_fov, 10.0f, 1.0f, dt) + fov_pulse,
                                  24.0f, 95.0f);

    const float pivot_h_m    = MioPan_Spring1DStep(&g_cam.pivot_h_spring, desired_pivot_y, 7.5f, 1.0f, dt);
    const float base_boom_m  = MioPan_Spring1DStep(&g_cam.boom_spring, desired_boom, c.boom_omega, c.boom_zeta, dt);
    const float brake_boom_m = MioPan_Spring1DStep(&g_cam.brake_boom_spring, 0.0f, c.brake_omega, c.brake_zeta, dt);
    const float brake_pitch  = MioPan_Spring1DStep(&g_cam.brake_pitch_spring, 0.0f, 18.0f, 0.68f, dt);
    const float vert_drop_m  = MioPan_Spring1DStep(&g_cam.vert_drop_spring, 0.0f, 16.0f, 0.68f, dt);

    MioPan_Spring3DStepSplitY(&g_cam.body_anchor, in->player_pos, 18.0f, 1.0f, 10.0f, 1.0f, dt);

    const float base_pivot[3] = {
        g_cam.body_anchor.value[0],
        g_cam.body_anchor.value[1] + up_sign * ((pivot_h_m + vert_drop_m) * scale),
        g_cam.body_anchor.value[2],
    };

    /* Whisker shoulder (compress-first anti-ping-pong) */
    const float base_shoulder_abs = std::max(std::fabs(c.shoulder_offset_x), 0.10f);
    const float preferred_sign = (c.shoulder_offset_x < 0.0f) ? -1.0f : 1.0f;
    const float probe_m = base_shoulder_abs + 0.30f;

    const float hit_pref = CastRayMetres(base_pivot,
                                         (preferred_sign > 0.0f) ? cam_right_xz : cam_neg_right,
                                         probe_m, 0.08f, use_cast);
    const float hit_opp  = CastRayMetres(base_pivot,
                                         (preferred_sign > 0.0f) ? cam_neg_right : cam_right_xz,
                                         probe_m, 0.08f, use_cast);

    const bool pref_tight = (hit_pref < base_shoulder_abs + 0.08f);
    const bool opp_clear  = (hit_opp > hit_pref + 0.28f && hit_opp > base_shoulder_abs + 0.12f);

    if (pref_tight && opp_clear)
    {
        g_cam.flip_pressure_timer += dt;
        if (g_cam.flip_pressure_timer >= kShoulderFlipHoldSec)
        {
            g_cam.shoulder_side_sign = -preferred_sign;
        }
    }
    else if (!pref_tight)
    {
        g_cam.flip_pressure_timer = 0.0f;
        g_cam.shoulder_side_sign = preferred_sign;
    }

    const float active_hit = (g_cam.shoulder_side_sign == preferred_sign) ? hit_pref : hit_opp;
    const float safe_shoulder_abs = Clamp(active_hit - c.wall_margin_m, 0.08f, base_shoulder_abs);

    const float turn_lead = Clamp(-cam_yaw_rate * 0.030f - body_yaw_rate * 0.015f, -0.10f, 0.10f);
    const float strafe_lead = Clamp(-in->move_stick_x * 0.055f - Clamp(accel_right, -6.0f, 6.0f) * 0.012f, -0.11f, 0.11f);
    const float target_shoulder = g_cam.shoulder_side_sign * safe_shoulder_abs +
                                  (turn_lead + strafe_lead) * (1.0f - obscura_blend);
    const float shoulder_x_m = MioPan_Spring1DStep(&g_cam.lateral_spring,
                                                   target_shoulder,
                                                   c.lateral_omega,
                                                   c.lateral_zeta,
                                                   dt) * (1.0f - obscura_blend);

    const float up_clear_m = CastRayMetres(base_pivot, world_up, 0.45f, 0.06f, use_cast);
    const float target_tuck_m = (up_clear_m < 0.30f) ? (0.30f - up_clear_m) : 0.0f;
    g_cam.ceiling_tuck_m = Lerp(g_cam.ceiling_tuck_m, target_tuck_m, Clamp(14.0f * dt, 0.0f, 1.0f));

    const float shoulder_pivot[3] = {
        base_pivot[0] + cam_right_xz[0] * (shoulder_x_m * scale),
        base_pivot[1] - up_sign * (g_cam.ceiling_tuck_m * scale),
        base_pivot[2] + cam_right_xz[2] * (shoulder_x_m * scale),
    };

    const float final_pitch = Clamp(pitch_smoothed + stair_pitch + brake_pitch * (1.0f - obscura_blend),
                                    kPitchMinRad, kPitchMaxRad);
    const float cp = std::cos(final_pitch);
    const float sp = std::sin(final_pitch);
    const float look_dir[3] = {sy * cp, up_sign * sp, cy * cp};
    const float back_dir[3] = {-look_dir[0], -look_dir[1], -look_dir[2]};

    const float roll_max_rad = c.roll_max_deg * kDegToRad;
    const float target_roll = Clamp(
        (-in->move_stick_x * 0.45f * roll_max_rad) +
        (Clamp(cam_yaw_rate * 0.012f + body_yaw_rate * 0.008f, -1.0f, 1.0f) * roll_max_rad) +
        ((in->is_poisoned != 0) ? std::sin(g_cam.breathe_time * 1.6f) * (1.2f * kDegToRad) : 0.0f),
        -roll_max_rad * 1.5f,
        roll_max_rad * 1.5f) * (1.0f - obscura_blend);
    float final_roll = MioPan_Spring1DStep(&g_cam.roll_spring, target_roll, 11.0f, 0.80f, dt);

    /* Boom collision (0 ms snap-in, wall-clock hold, damped recovery) */
    const float want_boom_m = Clamp(base_boom_m + brake_boom_m, 0.35f, 3.00f);
    const float cast_raw = CastRayMetres(shoulder_pivot,
                                         back_dir,
                                         want_boom_m + c.wall_margin_m,
                                         c.collision_radius_m,
                                         use_cast);
    const float room_m = std::max(cast_raw - c.wall_margin_m, 0.0f);

    if (room_m < g_cam.collision_dist_m)
    {
        g_cam.collision_dist_m = room_m;
        g_cam.boom_hold_timer = c.boom_hold_sec;
    }
    else if (g_cam.boom_hold_timer > 0.0f)
    {
        g_cam.boom_hold_timer = std::max(0.0f, g_cam.boom_hold_timer - dt);
    }
    else
    {
        const float alpha = 1.0f - std::exp(-7.0f * dt);
        g_cam.collision_dist_m = Lerp(g_cam.collision_dist_m, room_m, alpha);
    }
    const float final_boom_m = g_cam.collision_dist_m * (1.0f - obscura_blend);

    /* Micro stride bob + limp + breathing + shake */
    g_cam.breathe_time += dt;
    g_cam.shake_time += dt * 19.0f;

    const float move_factor = Clamp(actual_speed_mps / 2.6f, 0.0f, 1.0f);
    const float cadence = is_sprinting ? 11.2f : (in->is_damaged_walk != 0 ? 5.6f : 7.4f);
    if (is_moving)
    {
        g_cam.step_phase += dt * cadence * Clamp(actual_speed_mps / 1.5f, 0.4f, 1.4f);
    }

    const float bob_scale = c.stride_bob_amp * (1.0f - obscura_blend) * (g_cam.should_back_pedal ? 0.70f : 1.0f);
    const float base_amp_y = (is_sprinting ? 0.011f : 0.006f) * move_factor * bob_scale;
    const float base_amp_x = (is_sprinting ? 0.005f : 0.003f) * move_factor * bob_scale;
    const float limp_wave = (in->is_damaged_walk != 0) ? (std::sin(g_cam.step_phase) * 0.45f) : 0.0f;
    const float breath_amp = (in->is_low_hp != 0) ? (c.breathing_amp_m * 1.9f) : c.breathing_amp_m;
    const float breath_y = SmoothNoise(g_cam.breathe_time * (in->is_low_hp ? 1.55f : 1.0f)) *
                           breath_amp * (1.0f - obscura_blend * 0.6f);

    const float bob_y_m = MioPan_Spring1DStep(&g_cam.bob_y_spring,
                                              (std::sin(g_cam.step_phase * 2.0f) + limp_wave) * base_amp_y + breath_y,
                                              14.0f, 0.88f, dt);
    const float bob_x_m = MioPan_Spring1DStep(&g_cam.bob_x_spring,
                                              std::cos(g_cam.step_phase) * base_amp_x,
                                              12.0f, 0.90f, dt);

    const float env_shake = MioPan_Spring1DStep(&g_cam.shake_amp_spring, 0.0f, 14.0f, 0.85f, dt);
    const float total_shake = std::max(env_shake, 0.0f) + focus_w * 0.0035f;
    const float micro_x = (bob_x_m + SmoothNoise(g_cam.shake_time) * total_shake) * scale;
    const float micro_y = up_sign * ((bob_y_m + SmoothNoise(g_cam.shake_time + 4.7f) * total_shake) * scale);

    float rm_eye[3] = {
        shoulder_pivot[0] + back_dir[0] * (final_boom_m * scale) + cam_right_xz[0] * micro_x,
        shoulder_pivot[1] + back_dir[1] * (final_boom_m * scale) + micro_y,
        shoulder_pivot[2] + back_dir[2] * (final_boom_m * scale) + cam_right_xz[2] * micro_x,
    };

    const float converge_m = std::max(c.target_converge_m, 2.0f);
    float rm_target[3] = {
        shoulder_pivot[0] + look_dir[0] * (converge_m * scale),
        shoulder_pivot[1] + look_dir[1] * (converge_m * scale),
        shoulder_pivot[2] + look_dir[2] * (converge_m * scale),
    };

    /* Hybrid Classic Scare Blend (Cubic Hermite + Dir Slerp) */
    const bool want_classic = (in->has_ps2_cam != 0 && (in->want_ps2_classic != 0 || c.force_classic_now != 0));
    if (in->force_snap_classic != 0 || c.hybrid_mode == MIOPAN_REMAKE_HYBRID_INSTANT)
    {
        g_cam.classic_t = want_classic ? 1.0f : 0.0f;
    }
    else
    {
        const float step_t = dt / std::max(c.hybrid_blend_sec, 0.05f);
        g_cam.classic_t = Clamp(g_cam.classic_t + (want_classic ? step_t : -step_t), 0.0f, 1.0f);
    }
    const float blend_s = Smoothstep(g_cam.classic_t);

    float final_eye[3]    = {rm_eye[0], rm_eye[1], rm_eye[2]};
    float final_target[3] = {rm_target[0], rm_target[1], rm_target[2]};
    float final_fov_out   = final_fov;

    if (in->has_ps2_cam != 0 && blend_s > 0.0001f)
    {
        final_eye[0] = Lerp(rm_eye[0], in->ps2_eye[0], blend_s);
        final_eye[1] = Lerp(rm_eye[1], in->ps2_eye[1], blend_s);
        final_eye[2] = Lerp(rm_eye[2], in->ps2_eye[2], blend_s);

        float dir_rm[3] = {rm_target[0] - rm_eye[0], rm_target[1] - rm_eye[1], rm_target[2] - rm_eye[2]};
        float dir_ps2[3] = {in->ps2_target[0] - in->ps2_eye[0],
                            in->ps2_target[1] - in->ps2_eye[1],
                            in->ps2_target[2] - in->ps2_eye[2]};
        float dir_blend[3];
        SlerpDir(dir_rm, dir_ps2, blend_s, dir_blend);
        const float look_len = converge_m * scale;
        final_target[0] = final_eye[0] + dir_blend[0] * look_len;
        final_target[1] = final_eye[1] + dir_blend[1] * look_len;
        final_target[2] = final_eye[2] + dir_blend[2] * look_len;

        final_roll = WrapAngle(final_roll + WrapAngle(in->ps2_roll_rad - final_roll) * blend_s);
        final_fov_out = Lerp(final_fov, Clamp(in->ps2_fov_deg, 15.0f, 110.0f), blend_s);
    }

    const float dx_e = (final_eye[0] - in->player_pos[0]) / scale;
    const float dz_e = (final_eye[2] - in->player_pos[2]) / scale;
    const float horiz_dist_m = std::sqrt(dx_e * dx_e + dz_e * dz_e);
    const float thresh_m = (g_cam.hide_mesh != 0) ? kShowDistM : kHideDistM;
    g_cam.hide_mesh = (obscura_blend > 0.72f || (blend_s < 0.5f && horiz_dist_m < thresh_m)) ? 1 : 0;

    float final_fwd[3] = {
        final_target[0] - final_eye[0],
        final_target[1] - final_eye[1],
        final_target[2] - final_eye[2],
    };
    if (!Normalize3Safe(final_fwd))
    {
        final_fwd[0] = look_dir[0];
        final_fwd[1] = look_dir[1];
        final_fwd[2] = look_dir[2];
    }
    float rolled_up[3];
    RotateAroundAxis(world_up, final_fwd, final_roll, rolled_up);
    if (!Normalize3Safe(rolled_up))
    {
        rolled_up[0] = world_up[0];
        rolled_up[1] = world_up[1];
        rolled_up[2] = world_up[2];
    }

    std::memcpy(out->eye, final_eye, sizeof(final_eye));
    std::memcpy(out->target, final_target, sizeof(final_target));
    std::memcpy(out->forward, final_fwd, sizeof(final_fwd));
    std::memcpy(out->forward_xz, cam_fwd_xz, sizeof(cam_fwd_xz));
    std::memcpy(out->right_xz, cam_right_xz, sizeof(cam_right_xz));
    std::memcpy(out->up, rolled_up, sizeof(rolled_up));
    out->roll_rad = final_roll;
    out->yaw_rad = yaw_smoothed;
    out->pitch_rad = final_pitch;
    out->player_yaw_rad = in->player_yaw_rad;
    out->fov_deg = final_fov_out;
    out->boom_dist_m = final_boom_m;
    out->shoulder_offset_m = shoulder_x_m;
    out->obscura_blend = obscura_blend;
    out->classic_blend = blend_s;
    out->focus_pull_weight = focus_w;
    out->hide_player_mesh = g_cam.hide_mesh;
    out->should_back_pedal = g_cam.should_back_pedal;
    out->using_classic_pose = (blend_s > 0.65f) ? 1 : 0;

    BuildLookAtColumnMajor(out->eye, out->target, rolled_up, out->view_matrix);
    BuildReversedZProjection(out->fov_deg, ResolveAspectRatio(in),
                             c.near_plane_m * scale,
                             c.far_plane_m * scale,
                             out->proj_matrix);

    std::memcpy(g_cam.prev_pos, in->player_pos, sizeof(float) * 3u);
    g_cam.prev_speed_mps = actual_speed_mps;
    g_cam.prev_body_yaw = in->player_yaw_rad;
    g_cam.prev_cam_yaw = yaw_smoothed;
    g_cam.prev_yaw_rate = cam_yaw_rate;
    g_cam.prev_vert_vel_mps = vert_vel_mps;
    g_cam.prev_sprinting = is_sprinting ? 1 : 0;
    g_cam.prev_dodging = in->is_dodging ? 1 : 0;
    g_cam.prev_hit = in->is_hit_flinch ? 1 : 0;
    g_cam.prev_obscura_mode = (in->is_obscura_mode != 0) ? 1 : 0;
    g_cam.has_prev_sample = 1;
    g_cam.last = *out;
}

} // extern "C"

namespace MioPanRemakeCam
{

void DrawImGuiControls()
{
    MioPan_RemakeCamConfig &c = g_cam.cfg;

    bool en = (c.enabled != 0);
    if (ImGui::Checkbox("Enable Remake Camera", &en)) { c.enabled = en ? 1 : 0; }
    ImGui::SameLine();
    bool auto_cam = (c.auto_camera != 0);
    if (ImGui::Checkbox("Full-Auto", &auto_cam)) { c.auto_camera = auto_cam ? 1 : 0; }

    if (ImGui::Button("Remake 2026"))    { ApplyPreset(0); } ImGui::SameLine();
    if (ImGui::Button("Tight Horror"))   { ApplyPreset(1); } ImGui::SameLine();
    if (ImGui::Button("Wide Explore"))   { ApplyPreset(2); } ImGui::SameLine();
    if (ImGui::Button("Classic Hybrid")) { ApplyPreset(3); }

    if (ImGui::CollapsingHeader("Framing & Offset", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::SliderFloat("Offset X", &c.shoulder_offset_x, -0.60f, 0.60f, "%.2f m");
        ImGui::SliderFloat("Height Y", &c.pivot_height_y, 0.80f, 1.80f, "%.2f m");
        ImGui::SliderFloat("Idle Boom", &c.idle_boom_dist, 0.80f, 2.20f, "%.2f m");
        ImGui::SliderFloat("Walk Boom", &c.base_boom_dist, 0.90f, 2.40f, "%.2f m");
        ImGui::SliderFloat("Sprint Boom", &c.sprint_boom_dist, 1.20f, 2.80f, "%.2f m");
        ImGui::SliderFloat("Combat Boom", &c.combat_boom_dist, 0.90f, 2.40f, "%.2f m");
        ImGui::SliderFloat("Base FOV", &c.base_fov_deg, 40.0f, 70.0f, "%.1f deg");
        ImGui::SliderFloat("Sprint FOV +", &c.sprint_fov_bonus_deg, 0.0f, 10.0f, "%.1f deg");
        ImGui::SliderFloat("Rest Pitch", &c.rest_pitch_deg, -15.0f, 10.0f, "%.1f deg");
    }

    if (ImGui::CollapsingHeader("Springs & Impulse Feel"))
    {
        ImGui::SliderFloat("Lateral Omega", &c.lateral_omega, 3.0f, 20.0f, "%.1f");
        ImGui::SliderFloat("Lateral Zeta", &c.lateral_zeta, 0.50f, 1.20f, "%.2f");
        ImGui::SliderFloat("Boom Omega", &c.boom_omega, 3.0f, 18.0f, "%.1f");
        ImGui::SliderFloat("Boom Zeta", &c.boom_zeta, 0.55f, 1.20f, "%.2f");
        ImGui::SliderFloat("Brake Bounce", &c.brake_bounce_strength, 0.0f, 2.0f, "%.2f x");
        ImGui::SliderFloat("Brake Omega", &c.brake_omega, 8.0f, 26.0f, "%.1f");
        ImGui::SliderFloat("Brake Zeta", &c.brake_zeta, 0.45f, 1.00f, "%.2f");
        ImGui::SliderFloat("Brake Nod", &c.brake_nod_deg, 0.0f, 3.0f, "%.2f deg");
        ImGui::SliderFloat("Roll Max", &c.roll_max_deg, 0.0f, 3.5f, "%.2f deg");
        ImGui::SliderFloat("Dodge Whip", &c.dodge_whip_strength, 0.0f, 2.0f, "%.2f x");
        ImGui::SliderFloat("Stride Bob", &c.stride_bob_amp, 0.0f, 2.5f, "%.2f x");
        ImGui::SliderFloat("Breathing", &c.breathing_amp_m, 0.0f, 0.012f, "%.4f m");
        ImGui::SliderFloat("Shutter Kick", &c.shutter_kick_strength, 0.0f, 2.0f, "%.2f x");
    }

    if (ImGui::CollapsingHeader("Input & Auto-Camera"))
    {
        ImGui::SliderFloat("Sensitivity", &c.sensitivity, 0.20f, 3.00f, "%.2f x");
        ImGui::SliderFloat("Sens Yaw", &c.sensitivity_yaw, 0.20f, 2.50f, "%.2f x");
        ImGui::SliderFloat("Sens Pitch", &c.sensitivity_pitch, 0.20f, 2.50f, "%.2f x");
        ImGui::SliderFloat("Stick Deadzone", &c.stick_deadzone, 0.05f, 0.40f, "%.2f");
        ImGui::SliderFloat("Auto-Follow", &c.auto_follow_strength, 0.0f, 2.0f, "%.2f x");
        ImGui::SliderFloat("Ghost Assist", &c.ghost_assist_strength, 0.0f, 1.5f, "%.2f x");
        bool inv_y = (c.invert_y != 0);
        if (ImGui::Checkbox("Invert Y", &inv_y)) { c.invert_y = inv_y ? 1 : 0; }
        const char *back_items[] = {"Smart Combat Back-Pedal", "Always Turn Around", "Always Back-Pedal"};
        ImGui::Combo("Stick Down Mode", &c.back_mode, back_items, 3);
    }

    if (ImGui::CollapsingHeader("Collision & Hybrid Classic"))
    {
        ImGui::SliderFloat("Collision Radius", &c.collision_radius_m, 0.04f, 0.20f, "%.3f m");
        ImGui::SliderFloat("Wall Margin", &c.wall_margin_m, 0.02f, 0.15f, "%.3f m");
        ImGui::SliderFloat("Thin Ignore", &c.thin_ignore_m, 0.04f, 0.25f, "%.3f m");
        ImGui::SliderFloat("Boom Hold", &c.boom_hold_sec, 0.0f, 0.50f, "%.2f s");
        const char *hyb_items[] = {"Remake Free", "Hybrid Smooth Blend", "Hybrid Instant Classic"};
        ImGui::Combo("Hybrid Mode", &c.hybrid_mode, hyb_items, 3);
        ImGui::SliderFloat("Blend Duration", &c.hybrid_blend_sec, 0.10f, 1.20f, "%.2f s");
        bool p_sp = (c.preserve_special_cam != 0);
        if (ImGui::Checkbox("Preserve Type-9 Special Cams", &p_sp)) { c.preserve_special_cam = p_sp ? 1 : 0; }
        bool p_bt = (c.preserve_battle_cam != 0);
        if (ImGui::Checkbox("Preserve Type-8 Battle Cams", &p_bt)) { c.preserve_battle_cam = p_bt ? 1 : 0; }
        bool f_cl = (c.force_classic_now != 0);
        if (ImGui::Checkbox("Instant Classic View", &f_cl)) { c.force_classic_now = f_cl ? 1 : 0; }
        if (ImGui::Button("Reset Behind Mio")) { MioPan_RemakeCamRequestReset(); }
        ImGui::SameLine();
        if (ImGui::Button("Quick Turn 180")) { MioPan_RemakeCamRequestQuickTurn(); }
    }
}

} // namespace MioPanRemakeCam
