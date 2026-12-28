#include "miopan_touch_controls.h"

#include <cmath>
#include <cstring>

namespace
{

constexpr float kStickRadius = 0.11f;  /* normalized screen width */
constexpr float kDeadzone = 0.012f;

struct TouchRuntime
{
    float look_sensitivity = 3.2f;     /* rad across full screen width */
    bool move_active = false;
    SDL_FingerID move_finger = 0;
    float move_origin_x = 0.0f;
    float move_origin_y = 0.0f;
    float move_x = 0.0f;
    float move_y = 0.0f;

    bool look_active = false;
    SDL_FingerID look_finger = 0;
    float look_accum_yaw = 0.0f;
    float look_accum_pitch = 0.0f;
};

TouchRuntime g_touch;

float Clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

void UpdateMoveStick(float x, float y)
{
    const float dx = x - g_touch.move_origin_x;
    const float dy = g_touch.move_origin_y - y; /* up on screen = +forward */
    const float len = std::sqrt(dx * dx + dy * dy);
    if (len < kDeadzone)
    {
        g_touch.move_x = 0.0f;
        g_touch.move_y = 0.0f;
        return;
    }
    const float norm = Clamp((len - kDeadzone) / (kStickRadius - kDeadzone), 0.0f, 1.0f);
    g_touch.move_x = (dx / len) * norm;
    g_touch.move_y = (dy / len) * norm;
}
} // namespace

extern "C" {

void MioPan_TouchInit(void)
{
    g_touch = TouchRuntime{};
}

void MioPan_TouchReset(void)
{
    const float sens = g_touch.look_sensitivity;
    g_touch = TouchRuntime{};
    g_touch.look_sensitivity = sens;
}

void MioPan_TouchSetLookSensitivity(float rad_per_screen_width)
{
    g_touch.look_sensitivity = Clamp(rad_per_screen_width, 0.4f, 10.0f);
}

float MioPan_TouchGetLookSensitivity(void)
{
    return g_touch.look_sensitivity;
}

int MioPan_TouchProcessEvent(const SDL_Event *event)
{
    if (event == nullptr)
    {
        return 0;
    }
    switch (event->type)
    {
    case SDL_EVENT_FINGER_DOWN:
    {
        const float x = event->tfinger.x;
        const float y = event->tfinger.y;
        const SDL_FingerID id = event->tfinger.fingerID;
        if (x <= 0.50f && !g_touch.move_active)
        {
            g_touch.move_active = true;
            g_touch.move_finger = id;
            g_touch.move_origin_x = x;
            g_touch.move_origin_y = y;
            g_touch.move_x = 0.0f;
            g_touch.move_y = 0.0f;
            return 1;
        }
        if (x > 0.50f && !g_touch.look_active)
        {
            g_touch.look_active = true;
            g_touch.look_finger = id;
            return 1;
        }
        return 0;
    }
      case SDL_EVENT_FINGER_MOTION:
    {
        const SDL_FingerID id = event->tfinger.fingerID;
        if (g_touch.move_active && id == g_touch.move_finger)
        {
            UpdateMoveStick(event->tfinger.x, event->tfinger.y);
            return 1;
        }
        if (g_touch.look_active && id == g_touch.look_finger)
        {
            g_touch.look_accum_yaw += event->tfinger.dx * g_touch.look_sensitivity;
            g_touch.look_accum_pitch -= event->tfinger.dy * g_touch.look_sensitivity * 0.75f;
            return 1;
        }
        return 0;
    }
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED:
    {
        const SDL_FingerID id = event->tfinger.fingerID;
        if (g_touch.move_active && id == g_touch.move_finger)
        {
            g_touch.move_active = false;
            g_touch.move_finger = 0;
            g_touch.move_x = 0.0f;
            g_touch.move_y = 0.0f;
            return 1;
        }
        if (g_touch.look_active && id == g_touch.look_finger)
        {
            g_touch.look_active = false;
            g_touch.look_finger = 0;
            return 1;
        }
        return 0;
    }
    default:
        return 0;
    }
}

void MioPan_TouchConsumeFrame(MioPan_TouchState *out_state)
{
    if (out_state == nullptr)
    {
        return;
    }
    out_state->move_x = g_touch.move_x;
    out_state->move_y = g_touch.move_y;
    out_state->look_delta_yaw = g_touch.look_accum_yaw;
    out_state->look_delta_pitch = g_touch.look_accum_pitch;
    out_state->move_finger_down = g_touch.move_active ? 1 : 0;
    out_state->look_finger_down = g_touch.look_active ? 1 : 0;
    g_touch.look_accum_yaw = 0.0f;
    g_touch.look_accum_pitch = 0.0f;
}

} // extern "C"
