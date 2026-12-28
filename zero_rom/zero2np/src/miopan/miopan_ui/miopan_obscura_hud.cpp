#include "miopan_obscura_hud.h"

#include <RmlUi/Core.h>
#include <SDL3/SDL_log.h>
#include <imgui.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

namespace
{

constexpr const char *kDocumentPath = "resources/rml/camera_obscura_hud.rml";
constexpr float kPi = 3.14159265358979323846f;

const char *const kFilmLabels[5] = {
    "TYPE-07",
    "TYPE-14",
    "TYPE-61",
    "TYPE-90",
    "TYPE-ZERO",
};

struct HudRuntime
{
    Rml::ElementDocument *doc = nullptr;
    Rml::Element *focal[3] = {};
    Rml::Element *filament_glow = nullptr;
    Rml::Element *filament_arrow = nullptr;
    Rml::Element *flash_banner = nullptr;
    Rml::Element *film_type = nullptr;
    Rml::Element *film_count = nullptr;
    MioPan_ObscuraHudState state{};
    bool visible = false;
    bool requested = false;
};

HudRuntime g_hud;

void ApplyRmlState()
{
    if (g_hud.doc == nullptr)
    {
        return;
    }
    const MioPan_ObscuraHudState &s = g_hud.state;
    for (int i = 0; i < 3; ++i)
    {
        if (g_hud.focal[i] != nullptr)
        {
            g_hud.focal[i]->SetClass("charged", i < s.focal_charged_count);
        }
    }
    if (g_hud.filament_glow != nullptr)
    {
        char width_css[32];
        const float pct = std::clamp(s.filament_intensity, 0.0f, 1.0f) * 100.0f;
        std::snprintf(width_css, sizeof(width_css), "%.1f%%", pct);
        g_hud.filament_glow->SetProperty("width", width_css);
    }
    if (g_hud.filament_arrow != nullptr)
    {
        char rot_css[48];
        std::snprintf(rot_css, sizeof(rot_css), "rotate(%.1fdeg)",
                      45.0f + std::clamp(s.filament_angle_deg, -180.0f, 180.0f));
        g_hud.filament_arrow->SetProperty("transform", rot_css);
    }
    if (g_hud.flash_banner != nullptr)
    {
        if (s.fatal_frame != 0)
        {
            g_hud.flash_banner->SetInnerRML("FATAL FRAME");
            g_hud.flash_banner->SetClass("hidden", false);
        }
        else if (s.shutter_chance != 0)
        {
            g_hud.flash_banner->SetInnerRML("SHUTTER CHANCE");
            g_hud.flash_banner->SetClass("hidden", false);
        }
        else
        {
            g_hud.flash_banner->SetClass("hidden", true);
        }
    }
    if (g_hud.film_type != nullptr)
    {
        const int idx = std::clamp(s.film_type, 0, 4);
        g_hud.film_type->SetInnerRML(kFilmLabels[idx]);
    }
    if (g_hud.film_count != nullptr)
    {
        if (s.film_type == 0 || s.film_count < 0)
        {
            g_hud.film_count->SetInnerRML("\xE2\x88\x9E");
        }
        else
        {
            char num[16];
            std::snprintf(num, sizeof(num), "%02d", s.film_count);
            g_hud.film_count->SetInnerRML(num);
        }
    }
}

} // namespace

extern "C" {

void MioPan_ObscuraHudUpdate(const MioPan_ObscuraHudState *state)
{
    if (state == nullptr)
    {
        MioPan_ObscuraHudHide();
        return;
    }
    g_hud.state = *state;
    g_hud.requested = (state->active != 0);
}

void MioPan_ObscuraHudHide(void)
{
    g_hud.state.active = 0;
    g_hud.requested = false;
}

} // extern "C"

namespace MioPanObscuraHud
{

bool Init(Rml::Context *context)
{
    if (context == nullptr)
    {
        return false;
    }
    g_hud.doc = context->LoadDocument(kDocumentPath);
    if (g_hud.doc == nullptr)
    {
        SDL_Log("MioPan Obscura HUD: failed to load %s", kDocumentPath);
        return false;
    }
    g_hud.focal[0] = g_hud.doc->GetElementById("focal-0");
    g_hud.focal[1] = g_hud.doc->GetElementById("focal-1");
    g_hud.focal[2] = g_hud.doc->GetElementById("focal-2");
    g_hud.filament_glow = g_hud.doc->GetElementById("filament-glow");
    g_hud.filament_arrow = g_hud.doc->GetElementById("filament-arrow");
    g_hud.flash_banner = g_hud.doc->GetElementById("flash-banner");
    g_hud.film_type = g_hud.doc->GetElementById("film-type");
    g_hud.film_count = g_hud.doc->GetElementById("film-count");
    return true;
}

void Shutdown()
{
    if (g_hud.doc != nullptr)
    {
        g_hud.doc->Close();
    }
    g_hud = HudRuntime{};
}

void Frame()
{
    if (g_hud.doc == nullptr)
    {
        if (!g_hud.requested)
        {
            g_hud.state.active = 0;
        }
        g_hud.requested = false;
        return;
    }
    if (g_hud.requested)
    {
        ApplyRmlState();
        if (!g_hud.visible)
        {
            g_hud.doc->Show(Rml::ModalFlag::None, Rml::FocusFlag::None);
            g_hud.visible = true;
        }
    }
    else
    {
        if (g_hud.visible)
        {
            g_hud.doc->Hide();
            g_hud.visible = false;
        }
        g_hud.state.active = 0;
    }
    g_hud.requested = false;
}

void DrawImGuiOverlay()
{
    if (g_hud.state.active == 0)
    {
        return;
    }
    ImGuiIO &io = ImGui::GetIO();
    const ImVec2 center(io.DisplaySize.x * 0.5f, io.DisplaySize.y * 0.5f);
    const float base_r = std::min(io.DisplaySize.x, io.DisplaySize.y) * 0.16f;
    ImDrawList *dl = ImGui::GetForegroundDrawList();

    // High-DPI charge arc around reticle
    const float charge = std::clamp(g_hud.state.charge_progress, 0.0f, 1.0f);
    if (charge > 0.005f)
    {
        const ImU32 arc_col = g_hud.state.fatal_frame
                                  ? IM_COL32(255, 64, 48, 240)
                                  : IM_COL32(248, 206, 128, 215);
        dl->PathArcTo(center, base_r * 1.06f, -kPi * 0.5f,
                      -kPi * 0.5f + charge * kPi * 2.0f, 64);
        dl->PathStroke(arc_col, 0, 3.0f);
    }

    // Subtle directional spirit needle
    if (g_hud.state.filament_intensity > 0.05f)
    {
        const float rad = (g_hud.state.filament_angle_deg - 90.0f) * (kPi / 180.0f);
        const ImVec2 p0(center.x + std::cos(rad) * (base_r * 1.15f),
                        center.y + std::sin(rad) * (base_r * 1.15f));
        const ImVec2 p1(center.x + std::cos(rad) * (base_r * 1.32f),
                        center.y + std::sin(rad) * (base_r * 1.32f));
        const int alpha = static_cast<int>(
            std::clamp(g_hud.state.filament_intensity, 0.0f, 1.0f) * 255.0f);
        dl->AddLine(p0, p1, IM_COL32(255, 92, 64, alpha), 3.0f);
    }

    // Crisp full-frame crimson pulse border during FATAL FRAME window
    if (g_hud.state.fatal_frame != 0)
    {
        dl->AddRect(ImVec2(8.0f, 8.0f),
                    ImVec2(io.DisplaySize.x - 8.0f, io.DisplaySize.y - 8.0f),
                    IM_COL32(255, 42, 42, 180), 0.0f, 0, 4.0f);
    }
}

} // namespace MioPanObscuraHud
