#include "miopan_camera_springs.h"

#include <cmath>

namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kMaxDt = 0.05f;
constexpr float kMinOmega = 0.05f;
constexpr float kCritEps = 1e-3f;

float WrapRad(float a)
{
    if (!std::isfinite(a))
    {
        return 0.0f;
    }
    while (a > kPi)
    {
        a -= kTwoPi;
    }
    while (a < -kPi)
    {
        a += kTwoPi;
    }
    return a;
}

float Sanitize(float v, float fallback)
{
    return std::isfinite(v) ? v : fallback;
}

void StepScalarAnalytical(float *value,
                          float *velocity,
                          float target,
                          float omega,
                          float zeta,
                          float dt)
{
    if (!std::isfinite(target))
    {
        return;
    }
    if (!std::isfinite(*value))
    {
        *value = target;
        *velocity = 0.0f;
        return;
    }
    if (!std::isfinite(*velocity))
    {
        *velocity = 0.0f;
    }
    if (!std::isfinite(dt) || dt <= 0.0f)
    {
        return;
    }
    if (dt > kMaxDt)
    {
        dt = kMaxDt;
    }

    const float w = (omega > kMinOmega && std::isfinite(omega)) ? omega : kMinOmega;
    const float z = (zeta > 0.05f && std::isfinite(zeta)) ? zeta : 1.0f;

    const float d0 = *value - target;
    const float v0 = *velocity;
    float d1 = d0;
    float v1 = v0;

    if (std::fabs(z - 1.0f) <= kCritEps)
    {
        const float e = std::exp(-w * dt);
        const float c1 = d0;
        const float c2 = v0 + w * d0;
        const float p = c1 + c2 * dt;
        d1 = p * e;
        v1 = (c2 - w * p) * e;
    }
    else if (z < 1.0f)
    {
        const float s = std::sqrt(1.0f - z * z);
        const float wd = w * s;
        const float zw = z * w;
        const float e = std::exp(-zw * dt);
        const float cos_t = std::cos(wd * dt);
        const float sin_t = std::sin(wd * dt);
        const float c1 = d0;
        const float c2 = (v0 + zw * d0) / wd;
        d1 = e * (c1 * cos_t + c2 * sin_t);
        v1 = e * ((c2 * wd - zw * c1) * cos_t - (c1 * wd + zw * c2) * sin_t);
    }
    else
    {
        const float s = std::sqrt(z * z - 1.0f);
        const float r1 = -w * (z - s);
        const float r2 = -w * (z + s);
        const float denom = r1 - r2;
        if (std::fabs(denom) > 1e-6f)
        {
            const float c1 = (v0 - r2 * d0) / denom;
            const float c2 = d0 - c1;
            const float e1 = std::exp(r1 * dt);
            const float e2 = std::exp(r2 * dt);
            d1 = c1 * e1 + c2 * e2;
            v1 = c1 * r1 * e1 + c2 * r2 * e2;
        }
        else
        {
            const float e = std::exp(-w * dt);
            d1 = d0 * e;
            v1 = -w * d1;
        }
    }

    *value = Sanitize(target + d1, target);
    *velocity = Sanitize(v1, 0.0f);
}

} // namespace

extern "C" {

void MioPan_Spring1DReset(MioPan_Spring1D *s, float initial_value)
{
    if (s == nullptr) { return; }
    s->value = Sanitize(initial_value, 0.0f);
    s->velocity = 0.0f;
}

void MioPan_Spring1DImpulse(MioPan_Spring1D *s, float dv)
{
    if (s == nullptr || !std::isfinite(dv)) { return; }
    s->velocity = Sanitize(s->velocity + dv, 0.0f);
}

float MioPan_Spring1DStep(MioPan_Spring1D *s,
                          float target,
                          float omega,
                          float zeta,
                          float dt)
{
    if (s == nullptr) { return target; }
    StepScalarAnalytical(&s->value, &s->velocity, target, omega, zeta, dt);
    return s->value;
}

float MioPan_SpringAngleStep(MioPan_Spring1D *s,
                             float target_rad,
                             float omega,
                             float zeta,
                             float dt)
{
    if (s == nullptr) { return WrapRad(target_rad); }
    const float current = WrapRad(s->value);
    const float delta = WrapRad(target_rad - current);
    s->value = current;
    StepScalarAnalytical(&s->value, &s->velocity, current + delta, omega, zeta, dt);
    s->value = WrapRad(s->value);
    return s->value;
}

void MioPan_Spring3DReset(MioPan_Spring3D *s, const float initial_value[3])
{
    if (s == nullptr) { return; }
    for (int i = 0; i < 3; ++i)
    {
        s->value[i] = (initial_value != nullptr) ? Sanitize(initial_value[i], 0.0f) : 0.0f;
        s->velocity[i] = 0.0f;
    }
}

void MioPan_Spring3DImpulse(MioPan_Spring3D *s, const float dv[3])
{
    if (s == nullptr || dv == nullptr) { return; }
    for (int i = 0; i < 3; ++i)
    {
        if (std::isfinite(dv[i]))
        {
            s->velocity[i] = Sanitize(s->velocity[i] + dv[i], 0.0f);
        }
    }
}

void MioPan_Spring3DStep(MioPan_Spring3D *s,
                          const float target[3],
                          float omega,
                          float zeta,
                          float dt)
{
    if (s == nullptr || target == nullptr) { return; }
    for (int i = 0; i < 3; ++i)
    {
        StepScalarAnalytical(&s->value[i], &s->velocity[i], target[i], omega, zeta, dt);
    }
}

void MioPan_Spring3DStepSplitY(MioPan_Spring3D *s,
                                const float target[3],
                                float omega_xz,
                                float zeta_xz,
                                float omega_y,
                                float zeta_y,
                                float dt)
{
    if (s == nullptr || target == nullptr) { return; }
    StepScalarAnalytical(&s->value[0], &s->velocity[0], target[0], omega_xz, zeta_xz, dt);
    StepScalarAnalytical(&s->value[1], &s->velocity[1], target[1], omega_y,  zeta_y,  dt);
    StepScalarAnalytical(&s->value[2], &s->velocity[2], target[2], omega_xz, zeta_xz, dt);
}

} // extern "C"
