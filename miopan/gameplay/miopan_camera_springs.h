#ifndef MIOPAN_CAMERA_SPRINGS_H
#define MIOPAN_CAMERA_SPRINGS_H

#ifdef __cplusplus
extern "C" {
#endif

typedef struct MioPan_Spring1D
{
    float value;
    float velocity;
} MioPan_Spring1D;

typedef struct MioPan_Spring3D
{
    float value[3];
    float velocity[3];
} MioPan_Spring3D;

void  MioPan_Spring1DReset(MioPan_Spring1D *s, float initial_value);
void  MioPan_Spring1DImpulse(MioPan_Spring1D *s, float dv);
float MioPan_Spring1DStep(MioPan_Spring1D *s,
                          float target,
                          float omega,
                          float zeta,
                          float dt);

float MioPan_SpringAngleStep(MioPan_Spring1D *s,
                             float target_rad,
                             float omega,
                             float zeta,
                             float dt);

void MioPan_Spring3DReset(MioPan_Spring3D *s, const float initial_value[3]);
void MioPan_Spring3DImpulse(MioPan_Spring3D *s, const float dv[3]);
void MioPan_Spring3DStep(MioPan_Spring3D *s,
                          const float target[3],
                          float omega,
                          float zeta,
                          float dt);

void MioPan_Spring3DStepSplitY(MioPan_Spring3D *s,
                                const float target[3],
                                float omega_xz,
                                float zeta_xz,
                                float omega_y,
                                float zeta_y,
                                float dt);

#ifdef __cplusplus
}
#endif

#endif /* MIOPAN_CAMERA_SPRINGS_H */
