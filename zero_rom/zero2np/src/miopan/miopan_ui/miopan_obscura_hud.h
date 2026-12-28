#ifndef MIOPAN_OBSCURA_HUD_H
#define MIOPAN_OBSCURA_HUD_H

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Authentic Fatal Frame II Remake Camera Obscura Viewfinder HUD.
 * Exploration mode stays 100% clean (zero emulator buttons).
 * In Camera Obscura mode, displays high-DPI directional Filament indicator,
 * 3 charging Focal Points, SHUTTER CHANCE / FATAL FRAME flash, film type,
 * and shot counter via RmlUi + precision Dear ImGui draw-list arcs.
 */

typedef struct MioPan_ObscuraHudState
{
    int   active;              /* 1 = viewfinder raised, 0 = hidden (clean HUD) */
    float filament_intensity;  /* 0..1 proximity/spirit intensity */
    float filament_angle_deg;  /* -180..+180 direction toward nearest spirit */
    int   focal_charged_count; /* 0..3 charging focal points */
    float charge_progress;     /* 0..1 reticle charge arc */
    int   shutter_chance;      /* 1 = "SHUTTER CHANCE" window */
    int   fatal_frame;         /* 1 = "FATAL FRAME" window */
    int   film_type;           /* 0=07, 1=14, 2=61, 3=90, 4=Zero */
    int   film_count;          /* shots remaining (-1 or type 0 = unlimited) */
} MioPan_ObscuraHudState;

void MioPan_ObscuraHudUpdate(const MioPan_ObscuraHudState *state);
void MioPan_ObscuraHudHide(void);

#ifdef __cplusplus
}

namespace Rml
{
class Context;
}

namespace MioPanObscuraHud
{
bool Init(Rml::Context *context);
void Shutdown();
void Frame();
/* Draws high-DPI reticle arcs & filament needle over the viewport. */
void DrawImGuiOverlay();
} // namespace MioPanObscuraHud
#endif

#endif /* MIOPAN_OBSCURA_HUD_H */
