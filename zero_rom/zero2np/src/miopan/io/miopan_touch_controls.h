#ifndef MIOPAN_TOUCH_CONTROLS_H
#define MIOPAN_TOUCH_CONTROLS_H

#include <SDL3/SDL_events.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Clean invisible split-screen touch controller for Android ARM64.
 *   - Left half  (normalized X <= 0.50): floating virtual movement stick
 *   - Right half (normalized X >  0.50): camera yaw/pitch look drag
 * Zero emulator buttons are drawn on screen during exploration.
 */

typedef struct MioPan_TouchState
{
    float move_x;            /* -1..+1 camera-relative strafe */
    float move_y;            /* -1..+1 camera-relative forward/back */
    float look_delta_yaw;    /* radians accumulated since last consume */
    float look_delta_pitch;  /* radians accumulated since last consume */
    int   move_finger_down;
    int   look_finger_down;
} MioPan_TouchState;

void MioPan_TouchInit(void);
void MioPan_TouchReset(void);
void MioPan_TouchSetLookSensitivity(float rad_per_screen_width);
float MioPan_TouchGetLookSensitivity(void);

/* Feed every SDL_Event; returns 1 when consumed as a touch gesture. */
int MioPan_TouchProcessEvent(const SDL_Event *event);

/* Copies live movement + accumulated look deltas, then clears look deltas. */
void MioPan_TouchConsumeFrame(MioPan_TouchState *out_state);

#ifdef __cplusplus
}
#endif

#endif /* MIOPAN_TOUCH_CONTROLS_H */
