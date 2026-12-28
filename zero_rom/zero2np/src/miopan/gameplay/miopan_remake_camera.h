#ifndef MIOPAN_REMAKE_CAMERA_H
#define MIOPAN_REMAKE_CAMERA_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * 6-State Kinematic Over-the-Shoulder Remake Camera Rig.
 *
 * Bypasses PS2 fixed camera cuts during exploration, locks Mio's facing yaw
 * to camera yaw (backward movement steps away without flipping the camera),
 * and allows full 360 yaw / -75..+80 pitch using MioPan_SceneryCast().
 *
 * All tuning distances are in metres and converted into PS2 world units by
 * `world_units_per_metre` (default 475.0f; Mio is ~760 units tall, ~1.6 m).
 */

typedef struct MioPan_RemakeCamConfig
{
    int   enabled;               /* 1 = active remake rig, 0 = legacy PS2 */
    int   bypass_fixed_cuts;     /* 1 = ignore fixed_camera_id in play */
    int   y_down_world;          /* 1 = PS2 world Y grows downward */
    float world_units_per_metre; /* default 475.0f */
    float shoulder_offset_x;     /* default +0.36f m (right shoulder) */
    float pivot_height_y;        /* default 1.42f m */
    float base_boom_dist;        /* default 1.10f m */
    float base_fov_deg;          /* default 53.0f deg */
    float sensitivity;           /* default 1.0f */
    float near_plane_m;          /* default 0.12f m */
    float far_plane_m;           /* default 500.0f m */
    float aspect_ratio;          /* default 16.0f / 9.0f; live viewport W/H */
} MioPan_RemakeCamConfig;

typedef struct MioPan_RemakeCamInput
{
    float dt;                    /* seconds since last update */
    float player_pos[3];         /* Mio's world position */
    float player_speed_mps;      /* horizontal speed in metres/sec */
    float look_delta_yaw_rad;    /* right-zone / mouse / stick yaw delta */
    float look_delta_pitch_rad;  /* right-zone / mouse / stick pitch delta */
    int   is_sprinting;          /* 1 = sprint state */
    int   is_crouching;          /* 1 = crouch state */
    int   is_obscura_mode;       /* 1 = Camera Obscura FPV viewfinder */
    int   has_active_ghost;      /* 1 = spirit active in scene */
    float nearest_ghost_dist_m;  /* distance to nearest ghost in metres */
    int   use_scenery_cast;      /* 1 = collide via MioPan_SceneryCast */
    float lateral_input;         /* -1..+1 camera-relative strafe for sway */
    float aspect_ratio;          /* viewport W/H; <= 0 uses cfg.aspect_ratio */
    float obscura_fov_scale;     /* Obscura zoom multiplier; <= 0 means 1.0 */
} MioPan_RemakeCamInput;
typedef struct MioPan_RemakeCamOutput
{
    float eye[3];                /* final camera world position */
    float target[3];             /* look-at world position */
    float forward[3];            /* unit forward vector */
    float forward_xz[3];         /* unit horizontal forward (sin(y),0,cos(y)) */
    float right_xz[3];           /* unit horizontal right (cos(y),0,-sin(y)) */
    float up[3];                 /* camera up vector */
    float yaw_rad;               /* 360 deg wrapped yaw */
    float pitch_rad;             /* clamped -75..+80 deg pitch */
    float player_yaw_rad;        /* locked to camera yaw during exploration */
    float fov_deg;               /* final vertical FOV in degrees */
    float boom_dist_m;           /* post-collision boom distance (m) */
    float shoulder_offset_m;     /* current whiskered shoulder offset (m) */
    float obscura_blend;         /* 0..1 smooth transition to FPV */
    float focus_pull_weight;     /* 0..1 ghost proximity pull weight */
    int   hide_player_mesh;      /* 1 when FPV or extreme wall squeeze */
    float view_matrix[16];       /* column-major lookAt view matrix */
    float proj_matrix[16];       /* column-major reversed-Z projection */
} MioPan_RemakeCamOutput;

void MioPan_RemakeCamInit(void);
void MioPan_RemakeCamReset(float initial_yaw_rad);
void MioPan_RemakeCamSetConfig(const MioPan_RemakeCamConfig *cfg);
void MioPan_RemakeCamGetConfig(MioPan_RemakeCamConfig *out_cfg);
void MioPan_RemakeCamSetAspect(float aspect);

void MioPan_RemakeCamUpdate(const MioPan_RemakeCamInput *in,
                            MioPan_RemakeCamOutput *out);
void MioPan_RemakeCamGetLastOutput(MioPan_RemakeCamOutput *out);

/* Utility: maps camera-relative move stick (move_x right, move_y forward) into
 * world XZ movement while keeping player facing yaw locked to camera yaw. */
void MioPan_RemakeCamComputeMoveXZ(float move_x,
                                   float move_y,
                                   float *out_world_dx,
                                   float *out_world_dz);

#ifdef __cplusplus
}

namespace MioPanRemakeCam
{
/* Exposes the 5 real-time Dear ImGui calibration sliders:
 * Offset X, Height Y, Boom Dist, Base FOV, Sensitivity. */
void DrawImGuiControls();
} // namespace MioPanRemakeCam
#endif

#endif /* MIOPAN_REMAKE_CAMERA_H */
