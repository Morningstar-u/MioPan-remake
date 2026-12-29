#ifndef MIOPAN_REMAKE_CAMERA_H
#define MIOPAN_REMAKE_CAMERA_H

#ifdef __cplusplus
extern "C" {
#endif

enum MioPan_RemakeHybridMode
{
    MIOPAN_REMAKE_HYBRID_FREE    = 0,
    MIOPAN_REMAKE_HYBRID_SMOOTH  = 1,
    MIOPAN_REMAKE_HYBRID_INSTANT = 2
};

enum MioPan_RemakeBackMode
{
    MIOPAN_REMAKE_BACK_SMART_COMBAT = 0,
    MIOPAN_REMAKE_BACK_ALWAYS_TURN  = 1,
    MIOPAN_REMAKE_BACK_ALWAYS_PEDAL = 2
};

typedef struct MioPan_RemakeCamConfig
{
    int   enabled;
    int   bypass_fixed_cuts;
    int   hybrid_mode;
    int   preserve_special_cam;
    int   preserve_battle_cam;
    int   force_classic_now;
    int   y_down_world;
    int   auto_camera;
    int   back_mode;
    int   invert_y;

    float world_units_per_metre;
    float shoulder_offset_x;
    float pivot_height_y;
    float base_boom_dist;
    float idle_boom_dist;
    float sprint_boom_dist;
    float combat_boom_dist;
    float base_fov_deg;
    float sprint_fov_bonus_deg;
    float rest_pitch_deg;
    float target_converge_m;
    float near_plane_m;
    float far_plane_m;
    float aspect_ratio;

    float sensitivity;
    float sensitivity_yaw;
    float sensitivity_pitch;
    float stick_deadzone;
    float stick_yaw_dps;
    float stick_pitch_dps;
    float auto_follow_strength;
    float ghost_assist_strength;

    float lateral_omega;
    float lateral_zeta;
    float boom_omega;
    float boom_zeta;
    float brake_omega;
    float brake_zeta;
    float brake_bounce_strength;
    float brake_nod_deg;
    float roll_max_deg;
    float dodge_whip_strength;
    float stride_bob_amp;
    float breathing_amp_m;
    float shutter_kick_strength;

    float collision_radius_m;
    float wall_margin_m;
    float thin_ignore_m;
    float boom_hold_sec;
    float hybrid_blend_sec;
} MioPan_RemakeCamConfig;

typedef struct MioPan_RemakeCamInput
{
    float dt;
    float player_pos[3];
    float player_prev_pos[3];
    int   has_prev_pos;
    float player_mv[3];
    float player_bmv[3];
    float tick_rate_hz;
    float player_yaw_rad;
    float player_speed_mps;
    float move_stick_x;
    float move_stick_y;
    float look_delta_yaw_rad;
    float look_delta_pitch_rad;
    float stick_look_x;
    float stick_look_y;
    int   is_manual_touch_or_mouse;
    int   is_sprinting;
    int   is_damaged_walk;
    int   is_low_hp;
    int   is_stairs_up;
    int   is_stairs_down;
    int   is_dodging;
    int   is_hit_flinch;
    int   hit_dmg_type;
    int   is_poisoned;
    int   is_in_battle;
    int   is_crouching;
    int   is_obscura_mode;
    int   is_obscura_raising;
    int   is_obscura_lowering;
    int   is_door_mode;
    int   has_active_ghost;
    float ghost_world_pos[3];
    float nearest_ghost_dist_m;
    int   use_scenery_cast;
    float lateral_input;
    float aspect_ratio;
    float obscura_fov_scale;
    int   reset_requested;
    int   quick_turn_requested;
    int   shutter_fired;
    float forecast_share;
    int   is_forecasting;

    int   has_ps2_cam;
    int   want_ps2_classic;
    int   force_snap_classic;
    float ps2_eye[3];
    float ps2_target[3];
    float ps2_roll_rad;
    float ps2_fov_deg;
} MioPan_RemakeCamInput;

typedef struct MioPan_RemakeCamOutput
{
    float eye[3];
    float target[3];
    float forward[3];
    float forward_xz[3];
    float right_xz[3];
    float up[3];
    float roll_rad;
    float yaw_rad;
    float pitch_rad;
    float player_yaw_rad;
    float fov_deg;
    float boom_dist_m;
    float shoulder_offset_m;
    float obscura_blend;
    float classic_blend;
    float focus_pull_weight;
    int   hide_player_mesh;
    int   should_back_pedal;
    int   using_classic_pose;
    float view_matrix[16];
    float proj_matrix[16];
} MioPan_RemakeCamOutput;

void MioPan_RemakeCamInit(void);
void MioPan_RemakeCamReset(float initial_yaw_rad);
void MioPan_RemakeCamSetConfig(const MioPan_RemakeCamConfig *cfg);
void MioPan_RemakeCamGetConfig(MioPan_RemakeCamConfig *out_cfg);
void MioPan_RemakeCamSetAspect(float aspect);
void MioPan_RemakeCamSetExternalDeltaTime(float dt_sec);

void MioPan_RemakeCamUpdate(const MioPan_RemakeCamInput *in,
                            MioPan_RemakeCamOutput *out);
void MioPan_RemakeCamGetLastOutput(MioPan_RemakeCamOutput *out);

int   MioPan_RemakeCamEnabled(void);
int   MioPan_RemakeCamViewActive(void);
float MioPan_RemakeCamGetYaw(void);
float MioPan_RemakeCamGetPitch(void);
float MioPan_RemakeCamGetRoll(void);
int   MioPan_RemakeCamHidesPlayer(void);
int   MioPan_RemakeCamShouldBackPedal(void);
void  MioPan_RemakeCamSetViewActive(int active);
void  MioPan_RemakeCamYield(void);
void  MioPan_RemakeCamRequestReset(void);
void  MioPan_RemakeCamRequestQuickTurn(void);
void  MioPan_RemakeCamNotifyShutter(void);

void MioPan_RemakeCamClearClassicScares(void);
int  MioPan_RemakeCamAddClassicScare(int area_no, int cam_data_type, const void *rect_ptr);
int  MioPan_RemakeCamIsClassicScare(int area_no, int cam_data_type, const void *rect_ptr);

void MioPan_RemakeCamComputeMoveXZ(float move_x,
                                   float move_y,
                                   float *out_world_dx,
                                   float *out_world_dz);

#ifdef __cplusplus
}

namespace MioPanRemakeCam
{
void DrawImGuiControls();
}
#endif

#endif /* MIOPAN_REMAKE_CAMERA_H */
