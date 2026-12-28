#include "miopan_remake_camera.h"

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

constexpr float kPitchMinRad = -75.0f * kDegToRad;
constexpr float kPitchMaxRad = 80.0f * kDegToRad;

constexpr float kSpringStiffness = 18.0f;
constexpr float kSpringDamping = 7.5f;
constexpr float kWhiskerOffsetM = 0.30f;
constexpr float kCollisionRadiusM = 0.20f;
constexpr float kRecoveryRate = 6.5f;
constexpr float kObscuraLerpRate = 14.0f;
constexpr float kThinIgnoreM = 0.08f;
constexpr float kDefaultAspectRatio = 16.0f / 9.0f;
constexpr float kMinAspectRatio = 0.01f;

struct CameraState
{
    MioPan_RemakeCamConfig cfg;
    MioPan_RemakeCamOutput last;
    float yaw = 0.0f;
    float pitch = 0.0f;
    float boom_dist_m = 1.10f;
    float target_boom_m = 1.10f;
    float collision_dist_m = 1.10f;
    float fov_deg = 53.0f;
    float pivot_h_m = 1.42f;
    float shoulder_x_m = 0.36f;
    float sway_offset_m = 0.0f;
    float sway_vel_mps = 0.0f;
    float obscura_blend = 0.0f;
    float focus_weight = 0.0f;
    float breathe_time = 0.0f;
    float step_phase = 0.0f;
    float shake_time = 0.0f;
    bool initialized = false;
};

CameraState g_cam;

float Clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

float Lerp(float a, float b, float t)
{
    return a + (b - a) * Clamp(t, 0.0f, 1.0f);
}
float WrapAngle(float angle)
{
    while (angle > kPi)
    {
        angle -= kTwoPi;
    }
    while (angle < -kPi)
    {
        angle += kTwoPi;
    }
    return angle;
}

float SmoothNoise(float t)
{
    return std::sin(t * 1.13f) * 0.55f +
           std::sin(t * 2.41f + 1.3f) * 0.30f +
           std::sin(t * 4.77f + 2.9f) * 0.15f;
}

void Normalize3(float v[3])
{
    const float len2 = v[0] * v[0] + v[1] * v[1] + v[2] * v[2];
    if (len2 > 1e-10f)
    {
        const float inv = 1.0f / std::sqrt(len2);
        v[0] *= inv;
        v[1] *= inv;
        v[2] *= inv;
    }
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

void BuildLookAtColumnMajor(const float eye[3],
                            const float target[3],
                            const float world_up[3],
                            float out[16])
{
    float f[3] = {target[0] - eye[0], target[1] - eye[1], target[2] - eye[2]};
    Normalize3(f);
    float s[3];
    Cross3(f, world_up, s);
    Normalize3(s);
    float u[3];
    Cross3(s, f, u);

    out[0] = s[0];  out[4] = s[1];  out[8]  = s[2];  out[12] = -Dot3(s, eye);
    out[1] = u[0];  out[5] = u[1];  out[9]  = u[2];  out[13] = -Dot3(u, eye);
    out[2] = -f[0]; out[6] = -f[1]; out[10] = -f[2]; out[14] = Dot3(f, eye);
    out[3] = 0.0f;  out[7] = 0.0f;  out[11] = 0.0f;  out[15] = 1.0f;
}
/* Reversed-Z perspective (near -> 1.0, far -> 0.0), matching MioPan's GPU depth. */
void BuildReversedZProjection(float fov_deg,
                              float aspect,
                              float near_z,
                              float far_z,
                              float out[16])
{
    std::memset(out, 0, sizeof(float) * 16u);
    const float f = 1.0f / std::tan(fov_deg * 0.5f * kDegToRad);
    const float safe_aspect = aspect > kMinAspectRatio ? aspect : kDefaultAspectRatio;
    const float denom = far_z - near_z;
    const float inv_denom = (std::fabs(denom) > 1e-6f) ? (1.0f / denom) : 1.0f;

    out[0] = f / safe_aspect;
    out[5] = f;
    out[10] = near_z * inv_denom;
    out[11] = -1.0f;
    out[14] = (far_z * near_z) * inv_denom;
}

void LoadDefaults()
{
    MioPan_RemakeCamConfig &c = g_cam.cfg;
    c.enabled = 1;
    c.bypass_fixed_cuts = 1;
    c.y_down_world = 1;
    c.world_units_per_metre = 475.0f;
    c.shoulder_offset_x = 0.36f;
    c.pivot_height_y = 1.42f;
    c.base_boom_dist = 1.10f;
    c.base_fov_deg = 53.0f;
    c.sensitivity = 1.0f;
    c.near_plane_m = 0.12f;
    c.far_plane_m = 500.0f;
    c.aspect_ratio = kDefaultAspectRatio;
}

float ResolveAspectRatio(const MioPan_RemakeCamInput *in)
{
    if (in != nullptr && in->aspect_ratio > kMinAspectRatio)
    {
        return in->aspect_ratio;
    }
    if (g_cam.cfg.aspect_ratio > kMinAspectRatio)
    {
        return g_cam.cfg.aspect_ratio;
    }
    return kDefaultAspectRatio;
}
float CastRayMetres(const float origin[3],
                    const float dir[3],
                    float max_dist_m,
                    float radius_m,
                    bool use_scenery)
{
    if (!use_scenery || max_dist_m <= 0.0f)
    {
        return max_dist_m;
    }
    const float scale = std::max(g_cam.cfg.world_units_per_metre, 1.0f);
    const float hit_units = MioPan_SceneryCast(origin,
                                               dir,
                                               max_dist_m * scale,
                                               radius_m * scale,
                                               kThinIgnoreM * scale);
    return Clamp(hit_units / scale, 0.0f, max_dist_m);
}

void UpdateHorizontalSway(float dt, float target_shoulder_m, float lateral_input)
{
    const float desired = target_shoulder_m + lateral_input * 0.08f;
    const float disp = desired - g_cam.sway_offset_m;
    const float accel = kSpringStiffness * disp - kSpringDamping * g_cam.sway_vel_mps;
    g_cam.sway_vel_mps += accel * dt;
    g_cam.sway_offset_m += g_cam.sway_vel_mps * dt;
}

} // namespace

extern "C" {

void MioPan_RemakeCamInit(void)
{
    g_cam = CameraState{};
    LoadDefaults();
    g_cam.boom_dist_m = g_cam.cfg.base_boom_dist;
    g_cam.target_boom_m = g_cam.cfg.base_boom_dist;
    g_cam.collision_dist_m = g_cam.cfg.base_boom_dist;
    g_cam.fov_deg = g_cam.cfg.base_fov_deg;
    g_cam.pivot_h_m = g_cam.cfg.pivot_height_y;
    g_cam.shoulder_x_m = g_cam.cfg.shoulder_offset_x;
    g_cam.sway_offset_m = g_cam.cfg.shoulder_offset_x;
    g_cam.initialized = true;
}

void MioPan_RemakeCamReset(float initial_yaw_rad)
{
    if (!g_cam.initialized)
    {
        MioPan_RemakeCamInit();
    }
    g_cam.yaw = WrapAngle(initial_yaw_rad);
    g_cam.pitch = 0.0f;
    g_cam.boom_dist_m = g_cam.cfg.base_boom_dist;
    g_cam.target_boom_m = g_cam.cfg.base_boom_dist;
    g_cam.collision_dist_m = g_cam.cfg.base_boom_dist;
    g_cam.fov_deg = g_cam.cfg.base_fov_deg;
    g_cam.pivot_h_m = g_cam.cfg.pivot_height_y;
    g_cam.shoulder_x_m = g_cam.cfg.shoulder_offset_x;
    g_cam.sway_offset_m = g_cam.cfg.shoulder_offset_x;
    g_cam.sway_vel_mps = 0.0f;
    g_cam.obscura_blend = 0.0f;
    g_cam.focus_weight = 0.0f;
    g_cam.step_phase = 0.0f;
}
void MioPan_RemakeCamSetConfig(const MioPan_RemakeCamConfig *cfg)
{
    if (!g_cam.initialized)
    {
        MioPan_RemakeCamInit();
    }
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
    if (!g_cam.initialized)
    {
        MioPan_RemakeCamInit();
    }
    if (out_cfg != nullptr)
    {
        *out_cfg = g_cam.cfg;
    }
}

void MioPan_RemakeCamSetAspect(float aspect)
{
    if (!g_cam.initialized)
    {
        MioPan_RemakeCamInit();
    }
    if (aspect > kMinAspectRatio)
    {
        g_cam.cfg.aspect_ratio = aspect;
    }
}

void MioPan_RemakeCamGetLastOutput(MioPan_RemakeCamOutput *out)
{
    if (out != nullptr)
    {
        *out = g_cam.last;
    }
}

void MioPan_RemakeCamComputeMoveXZ(float move_x,
                                   float move_y,
                                   float *out_world_dx,
                                   float *out_world_dz)
{
    const float sy = std::sin(g_cam.yaw);
    const float cy = std::cos(g_cam.yaw);
    const float fwd_x = sy;
    const float fwd_z = cy;
    const float right_x = cy;
    const float right_z = -sy;
    if (out_world_dx != nullptr)
    {
        *out_world_dx = fwd_x * move_y + right_x * move_x;
    }
    if (out_world_dz != nullptr)
    {
        *out_world_dz = fwd_z * move_y + right_z * move_x;
    }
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

    const float dt = Clamp(in->dt, 0.0f, 0.05f);
    const float scale = std::max(g_cam.cfg.world_units_per_metre, 1.0f);
    const float up_sign = (g_cam.cfg.y_down_world != 0) ? -1.0f : 1.0f;
    const bool use_cast = (in->use_scenery_cast != 0);

    g_cam.yaw = WrapAngle(g_cam.yaw + in->look_delta_yaw_rad * g_cam.cfg.sensitivity);
    g_cam.pitch = Clamp(g_cam.pitch + in->look_delta_pitch_rad * g_cam.cfg.sensitivity,
                        kPitchMinRad, kPitchMaxRad);

    const float sy = std::sin(g_cam.yaw);
    const float cy = std::cos(g_cam.yaw);
    const float cp = std::cos(g_cam.pitch);
    const float sp = std::sin(g_cam.pitch);

    const float fwd_xz[3] = {sy, 0.0f, cy};
    const float right_xz[3] = {cy, 0.0f, -sy};
    const float neg_right[3] = {-cy, 0.0f, sy};
    const float world_up[3] = {0.0f, up_sign, 0.0f};
    const float look_dir[3] = {sy * cp, up_sign * sp, cy * cp};
    const float back_dir[3] = {-look_dir[0], -look_dir[1], -look_dir[2]};

    /* State 1: Velocity-Driven Boom, Pivot Height & FOV */
    float desired_boom = g_cam.cfg.base_boom_dist;
    float desired_fov = g_cam.cfg.base_fov_deg;
    float desired_pivot_y = g_cam.cfg.pivot_height_y;
    if (in->is_crouching != 0)
    {
        desired_pivot_y = 0.88f;
        desired_boom = 0.95f;
        desired_fov = 50.0f;
    }
    else if (in->is_sprinting != 0 && in->player_speed_mps > 0.25f)
    {
        desired_boom = std::max(g_cam.cfg.base_boom_dist, 1.52f);
        desired_fov = g_cam.cfg.base_fov_deg + 10.0f;
    }

    g_cam.pivot_h_m = Lerp(g_cam.pivot_h_m, desired_pivot_y, 8.0f * dt);
    g_cam.target_boom_m = Lerp(g_cam.target_boom_m, desired_boom, 6.5f * dt);

    /* State 5: Contextual Ghost / Anomaly Focus Pull (< 5.0 m) */
    const bool near_ghost = (in->has_active_ghost != 0 &&
                             in->nearest_ghost_dist_m > 0.01f &&
                             in->nearest_ghost_dist_m < 5.0f);
    const float target_focus = near_ghost
                                   ? Clamp(1.0f - (in->nearest_ghost_dist_m / 5.0f), 0.0f, 1.0f)
                                   : 0.0f;
    g_cam.focus_weight = Lerp(g_cam.focus_weight, target_focus, 5.0f * dt);

    /* State 6: Smooth Camera Obscura FPV transition (14.0f * dt, FOV = 42.0f * zoom) */
    const float target_obscura = (in->is_obscura_mode != 0) ? 1.0f : 0.0f;
    g_cam.obscura_blend = Lerp(g_cam.obscura_blend, target_obscura, kObscuraLerpRate * dt);
    const float obscura_zoom = (in->obscura_fov_scale > kMinAspectRatio)
                                   ? Clamp(in->obscura_fov_scale, 0.5f, 1.5f)
                                   : 1.0f;
    const float focused_fov = desired_fov - 7.0f * g_cam.focus_weight;
    const float final_target_fov = Lerp(focused_fov, 42.0f * obscura_zoom, g_cam.obscura_blend);
    g_cam.fov_deg = Lerp(g_cam.fov_deg, final_target_fov, 10.0f * dt);
    const float base_pivot[3] = {
        in->player_pos[0],
        in->player_pos[1] + up_sign * (g_cam.pivot_h_m * scale),
        in->player_pos[2],
    };

    /* State 2: Left/Right Whisker Raycasts (+-0.30 m) & Spring-Damper Sway */
    const float probe_m = std::max(std::fabs(g_cam.cfg.shoulder_offset_x), 0.36f) + kWhiskerOffsetM;
    const float hit_right = CastRayMetres(base_pivot, right_xz, probe_m, 0.10f, use_cast);
    const float hit_left = CastRayMetres(base_pivot, neg_right, probe_m, 0.10f, use_cast);
    float target_shoulder = g_cam.cfg.shoulder_offset_x;
    if (hit_right < probe_m * 0.85f && hit_left > hit_right + 0.10f)
    {
        target_shoulder = -std::fabs(g_cam.cfg.shoulder_offset_x);
    }
    const float lateral_input = Clamp(in->lateral_input, -1.0f, 1.0f);
    UpdateHorizontalSway(dt, target_shoulder, lateral_input);
    g_cam.shoulder_x_m = g_cam.sway_offset_m * (1.0f - g_cam.obscura_blend);

    const float shoulder_pivot[3] = {
        base_pivot[0] + right_xz[0] * (g_cam.shoulder_x_m * scale),
        base_pivot[1],
        base_pivot[2] + right_xz[2] * (g_cam.shoulder_x_m * scale),
    };

    /* State 3: Asymmetric Sphere-Ray Collision (0 ms snap-in, 6.5f*dt out) */
    const float cast_boom = CastRayMetres(shoulder_pivot,
                                          back_dir,
                                          g_cam.target_boom_m,
                                          kCollisionRadiusM,
                                          use_cast);
    if (cast_boom < g_cam.collision_dist_m)
    {
        g_cam.collision_dist_m = cast_boom;
    }
    else
    {
        g_cam.collision_dist_m = Lerp(g_cam.collision_dist_m, cast_boom, kRecoveryRate * dt);
    }
    g_cam.boom_dist_m = g_cam.collision_dist_m * (1.0f - g_cam.obscura_blend);

    /* State 4: Handheld Breathing (0.004 m) & Footstep Cadence Bobbing */
    g_cam.breathe_time += dt;
    g_cam.shake_time += dt * 19.0f;
    const float move_factor = Clamp(in->player_speed_mps / 3.0f, 0.0f, 1.0f);
    g_cam.step_phase += dt * (in->is_sprinting != 0 ? 11.5f : 7.5f) * move_factor;
    const float breathe_y = SmoothNoise(g_cam.breathe_time) * 0.004f;
    const float bob_y = std::sin(g_cam.step_phase * 2.0f) * 0.018f * move_factor;
    const float bob_x = std::cos(g_cam.step_phase) * 0.010f * move_factor;
    const float ghost_shake = g_cam.focus_weight * 0.006f;
    const float shake_x = SmoothNoise(g_cam.shake_time) * ghost_shake;
    const float shake_y = SmoothNoise(g_cam.shake_time + 4.7f) * ghost_shake;
    const float micro_x = (bob_x + shake_x) * scale;
    const float micro_y = up_sign * ((breathe_y + bob_y + shake_y) * scale);
    out->eye[0] = shoulder_pivot[0] + back_dir[0] * (g_cam.boom_dist_m * scale) + right_xz[0] * micro_x;
    out->eye[1] = shoulder_pivot[1] + back_dir[1] * (g_cam.boom_dist_m * scale) + micro_y;
    out->eye[2] = shoulder_pivot[2] + back_dir[2] * (g_cam.boom_dist_m * scale) + right_xz[2] * micro_x;
    out->target[0] = out->eye[0] + look_dir[0] * scale;
    out->target[1] = out->eye[1] + look_dir[1] * scale;
    out->target[2] = out->eye[2] + look_dir[2] * scale;
    std::memcpy(out->forward, look_dir, sizeof(look_dir));
    std::memcpy(out->forward_xz, fwd_xz, sizeof(fwd_xz));
    std::memcpy(out->right_xz, right_xz, sizeof(right_xz));
    std::memcpy(out->up, world_up, sizeof(world_up));
    out->yaw_rad = g_cam.yaw;
    out->pitch_rad = g_cam.pitch;
    out->player_yaw_rad = g_cam.yaw;
    out->fov_deg = g_cam.fov_deg;
    out->boom_dist_m = g_cam.boom_dist_m;
    out->shoulder_offset_m = g_cam.shoulder_x_m;
    out->obscura_blend = g_cam.obscura_blend;
    out->focus_pull_weight = g_cam.focus_weight;
    out->hide_player_mesh = (g_cam.obscura_blend > 0.72f || g_cam.boom_dist_m < 0.28f) ? 1 : 0;

    BuildLookAtColumnMajor(out->eye, out->target, world_up, out->view_matrix);
    const float aspect = ResolveAspectRatio(in);
    BuildReversedZProjection(out->fov_deg, aspect,
                             g_cam.cfg.near_plane_m * scale,
                             g_cam.cfg.far_plane_m * scale,
                             out->proj_matrix);
    g_cam.last = *out;
}

} // extern "C"

namespace MioPanRemakeCam
{

void DrawImGuiControls()
{
    MioPan_RemakeCamConfig &c = g_cam.cfg;
    bool en = (c.enabled != 0);
    if (ImGui::Checkbox("Enable Remake Camera", &en))
    {
        c.enabled = en ? 1 : 0;
    }
    ImGui::SliderFloat("Offset X", &c.shoulder_offset_x, -0.60f, 0.60f, "%.2f m");
    ImGui::SliderFloat("Height Y", &c.pivot_height_y, 0.70f, 2.00f, "%.2f m");
    ImGui::SliderFloat("Boom Dist", &c.base_boom_dist, 0.50f, 2.60f, "%.2f m");
    ImGui::SliderFloat("Base FOV", &c.base_fov_deg, 40.0f, 80.0f, "%.1f deg");
    ImGui::SliderFloat("Sensitivity", &c.sensitivity, 0.20f, 4.00f, "%.2f x");
}

} // namespace MioPanRemakeCam
