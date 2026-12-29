from pathlib import Path

def pick(name):
    m = list(Path(".").rglob(name))
    if len(m) != 1:
        raise RuntimeError(f"Expected 1 {name}, found {m}")
    return m[0]

def patch_one(path, ops):
    raw = path.read_bytes().decode("utf-8")
    crlf = "\r\n" in raw
    text = raw.replace("\r\n", "\n")
    for tag, old, new in ops:
        n = text.count(old)
        if n != 1:
            raise RuntimeError(f"{path} [{tag}] matched {n}x")
        text = text.replace(old, new, 1)
        print(f"OK {path.name} [{tag}]")
    if crlf:
        text = text.replace("\n", "\r\n")
    path.write_bytes(text.encode("utf-8"))

inp = pick("miopan_input.cpp")
if "s_joystick" not in inp.read_text(encoding="utf-8"):
    TOUCH_CORE = (
        "static SDL_Joystick *s_joystick;\n"
        "static int s_touch_enabled = 1;\n"
        "static unsigned int s_touch_buttons = 0;\n"
        "static float s_touch_sticks[4] = {0.0f, 0.0f, 0.0f, 0.0f};\n"
        "#ifdef __ANDROID__\n"
        "struct TouchBtnDef { int bit; float cx, cy, rx, ry; };\n"
        "static const TouchBtnDef kTouchBtns[] = {\n"
        "    {0, 0.12f, 0.29f, 0.036f, 0.072f}, {1, 0.12f, 0.51f, 0.036f, 0.072f},\n"
        "    {2, 0.06f, 0.40f, 0.036f, 0.072f}, {3, 0.18f, 0.40f, 0.036f, 0.072f},\n"
        "    {4, 0.88f, 0.29f, 0.036f, 0.072f}, {5, 0.88f, 0.55f, 0.036f, 0.072f},\n"
        "    {6, 0.81f, 0.42f, 0.036f, 0.072f}, {7, 0.95f, 0.42f, 0.036f, 0.072f},\n"
        "    {8, 0.17f, 0.12f, 0.042f, 0.055f}, {9, 0.07f, 0.12f, 0.042f, 0.055f},\n"
        "    {10, 0.83f, 0.12f, 0.042f, 0.055f}, {11, 0.93f, 0.12f, 0.042f, 0.055f},\n"
        "    {12, 0.58f, 0.92f, 0.048f, 0.050f}, {13, 0.42f, 0.92f, 0.048f, 0.050f},\n"
        "};\n"
        "struct TouchFinger { int active; SDL_FingerID id; float x, y; int stick; };\n"
        "static TouchFinger s_fingers[10];\n"
        "static void PushRmlBtnKey(int bit, bool down)\n"
        "{\n"
        "    SDL_Keycode kc = SDLK_UNKNOWN;\n"
        "    if (bit == 0) kc = SDLK_UP; else if (bit == 1) kc = SDLK_DOWN;\n"
        "    else if (bit == 2) kc = SDLK_LEFT; else if (bit == 3) kc = SDLK_RIGHT;\n"
        "    else if (bit == 5) kc = SDLK_RETURN;\n"
        "    else if (bit == 4 || bit == 7 || bit == 12) kc = SDLK_ESCAPE;\n"
        "    else if (bit == 6) kc = SDLK_DELETE;\n"
        "    else if (bit == 8) kc = SDLK_PAGEUP; else if (bit == 10) kc = SDLK_PAGEDOWN;\n"
        "    else if (bit == 13) kc = SDLK_TAB;\n"
        "    if (kc == SDLK_UNKNOWN) return;\n"
        "    SDL_Event ev{}; ev.type = down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;\n"
        "    ev.key.key = kc; ev.key.down = down; SDL_PushEvent(&ev);\n"
        "}\n"
        "static void RebuildTouchState(void)\n"
        "{\n"
        "    const unsigned int prev = s_touch_buttons;\n"
        "    unsigned int mask = 0; float st[4] = {0, 0, 0, 0};\n"
        "    if (s_touch_enabled != 0 && s_ui_wants_mouse == 0)\n"
        "    {\n"
        "        for (int i = 0; i < 10; i++)\n        {\n"
        "            if (!s_fingers[i].active) continue;\n"
        "            const float fx = s_fingers[i].x, fy = s_fingers[i].y;\n"
        "            if (s_fingers[i].stick == 1)\n"
        "            {\n"
        "                float dx = (fx - 0.13f) / 0.075f, dy = (fy - 0.77f) / 0.16f;\n"
        "                float d = SDL_sqrtf(dx * dx + dy * dy);\n"
        "                if (d > 1.0f) { dx /= d; dy /= d; }\n"
        "                st[0] = dx; st[1] = dy; continue;\n"
        "            }\n"
        "            if (s_fingers[i].stick == 2)\n"
        "            {\n"
        "                float dx = (fx - 0.87f) / 0.075f, dy = (fy - 0.77f) / 0.16f;\n"
        "                float d = SDL_sqrtf(dx * dx + dy * dy);\n"
        "                if (d > 1.0f) { dx /= d; dy /= d; }\n"
        "                st[2] = dx; st[3] = dy; continue;\n"
        "            }\n"
        "            for (int b = 0; b < (int)(sizeof(kTouchBtns) / sizeof(kTouchBtns[0])); b++)\n"
        "            {\n"
        "                const float dx = (fx - kTouchBtns[b].cx) / kTouchBtns[b].rx;\n"
        "                const float dy = (fy - kTouchBtns[b].cy) / kTouchBtns[b].ry;\n"
        "                if (dx * dx + dy * dy <= 1.25f) mask |= (1u << kTouchBtns[b].bit);\n"
        "            }\n"
        "        }\n"
        "    }\n"
        "    s_touch_buttons = mask;\n"
        "    memcpy(s_touch_sticks, st, sizeof(st));\n"
        "    if (s_menu_suppressed != 0)\n"
        "        for (int b = 0; b < 16; b++)\n"
        "            if (((mask ^ prev) & (1u << b)) != 0) PushRmlBtnKey(b, (mask & (1u << b)) != 0);\n"
        "}\n#endif\n"
    )
    SRC_OLD = (
        "    case MIOPAN_SRC_PAD_BUTTON:\n        if (s_gamepad == 0)\n        {\n            return 0;\n        }\n"
        "        return SDL_GetGamepadButton(s_gamepad, (SDL_GamepadButton)src->code)\n"
        "                   ? MIOPAN_SRC_FULL\n                   : 0;\n\n"
        "    case MIOPAN_SRC_PAD_AXIS:\n        if (s_gamepad == 0)\n        {\n            return 0;\n        }\n"
        "        value = SDL_GetGamepadAxis(s_gamepad, (SDL_GamepadAxis)src->code);"
    )
    SRC_NEW = (
        "    case MIOPAN_SRC_PAD_BUTTON:\n"
        "        if (s_gamepad != 0)\n"
        "            return SDL_GetGamepadButton(s_gamepad, (SDL_GamepadButton)src->code) ? MIOPAN_SRC_FULL : 0;\n"
        "        if (s_joystick != 0)\n"
        "        {\n"
        "            if (SDL_GetNumJoystickHats(s_joystick) > 0)\n"
        "            {\n"
        "                const Uint8 h = SDL_GetJoystickHat(s_joystick, 0);\n"
        "                if ((src->code == SDL_GAMEPAD_BUTTON_DPAD_UP && (h & SDL_HAT_UP) != 0) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_DOWN && (h & SDL_HAT_DOWN) != 0) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_LEFT && (h & SDL_HAT_LEFT) != 0) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_RIGHT && (h & SDL_HAT_RIGHT) != 0))\n"
        "                    return MIOPAN_SRC_FULL;\n"
        "            }\n"
        "            if (SDL_GetNumJoystickAxes(s_joystick) >= 8)\n            {\n"
        "                const int hx = SDL_GetJoystickAxis(s_joystick, 6);\n"
        "                const int hy = SDL_GetJoystickAxis(s_joystick, 7);\n"
        "                if ((src->code == SDL_GAMEPAD_BUTTON_DPAD_LEFT && hx < -16000) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_RIGHT && hx > 16000) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_UP && hy < -16000) ||\n"
        "                    (src->code == SDL_GAMEPAD_BUTTON_DPAD_DOWN && hy > 16000))\n"
        "                    return MIOPAN_SRC_FULL;\n"
        "            }\n"
        "            if (src->code >= 0 && src->code < SDL_GetNumJoystickButtons(s_joystick) &&\n"
        "                SDL_GetJoystickButton(s_joystick, src->code)) return MIOPAN_SRC_FULL;\n"
        "        }\n        return 0;\n\n"
        "    case MIOPAN_SRC_PAD_AXIS:\n"
        "        if (s_gamepad != 0)\n            value = SDL_GetGamepadAxis(s_gamepad, (SDL_GamepadAxis)src->code);\n"
        "        else if (s_joystick != 0 && src->code >= 0 && src->code < SDL_GetNumJoystickAxes(s_joystick))\n"
        "            value = SDL_GetJoystickAxis(s_joystick, src->code);\n"
        "        else\n            return 0;"
    )
    SEL_OLD = (
        "    /* A pad pulled out from under us. */\n"
        "    if (s_gamepad != 0 && !SDL_GamepadConnected(s_gamepad))\n    {\n        CloseGamepad();\n        s_devices_dirty = 1;\n    }\n\n"
        "    /* Nothing to reconsider: a pad is open and no device has come or gone. */\n"
        "    if (s_gamepad != 0 && s_devices_dirty == 0)\n    {\n        return 1;\n    }\n    s_devices_dirty = 0;\n\n"
        "    ids = SDL_GetGamepads(&count);\n    if (ids == 0 || count <= 0)\n    {\n"
        "        if (ids != 0)\n        {\n            SDL_free(ids);\n        }\n        return s_gamepad != 0 ? 1 : 0;\n    }"
    )
    SEL_NEW = (
        "    if (s_gamepad != 0 && !SDL_GamepadConnected(s_gamepad)) { CloseGamepad(); s_devices_dirty = 1; }\n"
        "    if (s_joystick != 0 && !SDL_JoystickConnected(s_joystick)) { CloseGamepad(); s_devices_dirty = 1; }\n"
        "    if ((s_gamepad != 0 || s_joystick != 0) && s_devices_dirty == 0) return 1;\n"
        "    s_devices_dirty = 0;\n\n"
        "    ids = SDL_GetGamepads(&count);\n"
        "    if (ids == 0 || count <= 0)\n    {\n"
        "        if (ids != 0) SDL_free(ids);\n"
        "        int jc = 0; SDL_JoystickID *jids = SDL_GetJoysticks(&jc);\n"
        "        if (jids != 0 && jc > 0)\n        {\n"
        "            if (s_joystick == 0)\n            {\n"
        "                s_joystick = SDL_OpenJoystick(jids[0]);\n"
        '                if (s_joystick != 0) SDL_Log("MioPan: using joystick \\"%s\\" (axes=%d hats=%d btns=%d)",\n'
        "                    SDL_GetJoystickName(s_joystick), SDL_GetNumJoystickAxes(s_joystick),\n"
        "                    SDL_GetNumJoystickHats(s_joystick), SDL_GetNumJoystickButtons(s_joystick));\n"
        "            }\n"
        "        }\n"
        "        if (jids != 0) SDL_free(jids);\n"
        "        return (s_gamepad != 0 || s_joystick != 0) ? 1 : 0;\n    }"
    )
    FINGER_CASES = (
        "        ClearGyroMotion();\n        break;\n\n"
        "#ifdef __ANDROID__\n"
        "    case SDL_EVENT_FINGER_DOWN:\n"
        "    {\n"
        "        const float fx = event->tfinger.x, fy = event->tfinger.y;\n"
        "        if (fy <= 0.085f && fx >= 0.37f && fx <= 0.63f) break;\n"
        "        int slot = -1;\n"
        "        for (int i = 0; i < 10; i++) if (!s_fingers[i].active) { slot = i; break; }\n"
        "        if (slot >= 0)\n        {\n"
        "            int st = 0;\n"
        "            if (SDL_fabsf((fx - 0.13f) / 0.085f) <= 1.0f && SDL_fabsf((fy - 0.77f) / 0.18f) <= 1.0f) st = 1;\n"
        "            else if (SDL_fabsf((fx - 0.87f) / 0.085f) <= 1.0f && SDL_fabsf((fy - 0.77f) / 0.18f) <= 1.0f) st = 2;\n"
        "            s_fingers[slot] = {1, event->tfinger.fingerID, fx, fy, st};\n"
        "            RebuildTouchState();\n"
        "        }\n        break;\n    }\n"
        "    case SDL_EVENT_FINGER_MOTION:\n"
        "        for (int i = 0; i < 10; i++)\n"
        "            if (s_fingers[i].active && s_fingers[i].id == event->tfinger.fingerID)\n"
        "            { s_fingers[i].x = event->tfinger.x; s_fingers[i].y = event->tfinger.y; RebuildTouchState(); break; }\n"
        "        break;\n"
        "    case SDL_EVENT_FINGER_UP:\n"
        "    case SDL_EVENT_FINGER_CANCELED:\n"
        "        for (int i = 0; i < 10; i++)\n"
        "            if (s_fingers[i].active && s_fingers[i].id == event->tfinger.fingerID)\n"
        "            { s_fingers[i].active = 0; RebuildTouchState(); break; }\n"
        "        break;\n"
        "    case SDL_EVENT_JOYSTICK_ADDED:\n    case SDL_EVENT_JOYSTICK_REMOVED:\n        s_devices_dirty = 1; break;\n"
        "#endif\n    default:"
    )
    EXT_FNS = (
        "void MioPan_InputSetTouchEnabled(int enabled)\n"
        "{\n    s_touch_enabled = enabled != 0 ? 1 : 0;\n"
        "    if (!s_touch_enabled) { s_touch_buttons = 0; memset(s_touch_sticks, 0, sizeof(s_touch_sticks)); memset(s_fingers, 0, sizeof(s_fingers)); }\n}\n"
        "int MioPan_InputGetTouchEnabled(void) { return s_touch_enabled; }\n"
        "void MioPan_InputGetTouchVisual(unsigned int *out_buttons, float out_sticks[4])\n"
        "{\n    if (out_buttons != 0) *out_buttons = s_touch_buttons;\n"
        "    if (out_sticks != 0) memcpy(out_sticks, s_touch_sticks, sizeof(s_touch_sticks));\n}\n\n"
        "int MioPan_InputMoveSettingsAreDefault(void)"
    )
    patch_one(inp, [
        ("inc", "#include <SDL3/SDL_touch.h>\n", "#include <SDL3/SDL_touch.h>\n#include <SDL3/SDL_joystick.h>\n#include <SDL3/SDL_keycode.h>\n"),
        ("var", "static int s_pointer_over_ui;\n", "static int s_pointer_over_ui;\n" + TOUCH_CORE),
        ("src", SRC_OLD, SRC_NEW),
        ("close", "        s_gamepad = 0;\n    }\n    SyncGyroSensor();\n}",
         "        s_gamepad = 0;\n    }\n    if (s_joystick != 0) { SDL_CloseJoystick(s_joystick); s_joystick = 0; }\n    SyncGyroSensor();\n}"),
        ("sel", SEL_OLD, SEL_NEW),
        ("init", "SDL_INIT_EVENTS | SDL_INIT_GAMEPAD", "SDL_INIT_EVENTS | SDL_INIT_GAMEPAD | SDL_INIT_JOYSTICK"),
        ("held", "    held = ButtonHeldRaw(index, SDL_GetKeyboardState(0));",
         "    held = ButtonHeldRaw(index, SDL_GetKeyboardState(0)) || ((s_touch_buttons & (1u << index)) != 0 ? 1 : 0);"),
        ("press", "    if (MioPan_MenuMouseHeld(index) || FinderMouseHeld(index))\n        return 255;",
         "    if (MioPan_MenuMouseHeld(index) || FinderMouseHeld(index) || (s_touch_buttons & (1u << index)) != 0)\n        return 255;"),
        ("stk",
         "    if (s_sticks[index].analog.kind == MIOPAN_SRC_PAD_AXIS && s_gamepad != 0)\n    {\n"
         "        int raw = SDL_GetGamepadAxis(\n            s_gamepad, (SDL_GamepadAxis)s_sticks[index].analog.code);\n"
         "        analog_value = AxisToPs2(s_sticks[index].analog.dir < 0 ? -raw : raw);\n    }",
         "    if (s_sticks[index].analog.kind == MIOPAN_SRC_PAD_AXIS)\n    {\n"
         "        int raw = 0;\n"
         "        if (s_gamepad != 0) raw = SDL_GetGamepadAxis(s_gamepad, (SDL_GamepadAxis)s_sticks[index].analog.code);\n"
         "        else if (s_joystick != 0 && s_sticks[index].analog.code < SDL_GetNumJoystickAxes(s_joystick))\n"
         "            raw = SDL_GetJoystickAxis(s_joystick, s_sticks[index].analog.code);\n"
         "        analog_value = AxisToPs2(s_sticks[index].analog.dir < 0 ? -raw : raw);\n    }\n"
         "    const int touch_val = AxisToPs2((int)(s_touch_sticks[index] * 32767.0f));\n"
         "    if (AbsInt(touch_val - 127) > AbsInt(analog_value - 127)) analog_value = touch_val;"),
        ("ev", "        ClearGyroMotion();\n        break;\n\n    default:", FINGER_CASES),
        ("ext", "int MioPan_InputMoveSettingsAreDefault(void)", EXT_FNS),
    ])

ui = pick("miopan_ui.cpp")
if "DrawAndroidTouchOverlay" not in ui.read_text(encoding="utf-8"):
    UI_DRAW = (
        "#ifdef __ANDROID__\n"
        "static bool g_show_touch_pad = true;\n"
        'extern "C" { void MioPan_InputSetTouchEnabled(int); void MioPan_InputGetTouchVisual(unsigned int *, float[4]); }\n'
        "static void DrawAndroidTouchOverlay()\n{\n"
        "    const ImGuiViewport *vp = ImGui::GetMainViewport();\n"
        "    const float w = vp->Size.x, h = vp->Size.y;\n"
        "    if (w <= 1.0f || h <= 1.0f) return;\n"
        "    ImDrawList *dl = ImGui::GetForegroundDrawList();\n"
        "    auto pill = [&](float cx, float cy, const char *txt, bool on) {\n"
        "        const ImVec2 c(vp->Pos.x + cx * w, vp->Pos.y + cy * h);\n"
        "        const ImVec2 b(0.042f * w, 0.030f * h);\n"
        "        dl->AddRectFilled(ImVec2(c.x - b.x, c.y - b.y), ImVec2(c.x + b.x, c.y + b.y),\n"
        "            on ? IM_COL32(163, 20, 40, 200) : IM_COL32(25, 18, 19, 170), 8.0f);\n"
        "        dl->AddRect(ImVec2(c.x - b.x, c.y - b.y), ImVec2(c.x + b.x, c.y + b.y), IM_COL32(222, 211, 196, 150), 8.0f);\n"
        "        const ImVec2 ts = ImGui::CalcTextSize(txt);\n"
        "        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(222, 211, 196, 230), txt);\n"
        "    };\n"
        '    pill(0.42f, 0.045f, g_show_touch_pad ? "PAD ON" : "PAD OFF", g_show_touch_pad);\n'
        '    pill(0.58f, 0.045f, g_show_main_menu_bar ? "CLOSE" : "MENU", g_show_main_menu_bar);\n'
        "    if (!g_show_touch_pad || g_show_main_menu_bar || g_ui_mouse_busy) return;\n"
        "    unsigned int mask = 0; float st[4] = {0, 0, 0, 0};\n"
        "    MioPan_InputGetTouchVisual(&mask, st);\n"
        "    struct B { int bit; float x, y, r; const char *lbl; };\n"
        "    static const B kB[] = {\n"
        '        {0, 0.12f, 0.29f, 0.055f, "^"}, {1, 0.12f, 0.51f, 0.055f, "v"},\n'
        '        {2, 0.06f, 0.40f, 0.055f, "<"}, {3, 0.18f, 0.40f, 0.055f, ">"},\n'
        '        {4, 0.88f, 0.29f, 0.055f, "/\\\\"}, {5, 0.88f, 0.55f, 0.055f, "X"},\n'
        '        {6, 0.81f, 0.42f, 0.055f, "[]"}, {7, 0.95f, 0.42f, 0.055f, "O"},\n'
        '        {8, 0.17f, 0.12f, 0.045f, "L1"}, {9, 0.07f, 0.12f, 0.045f, "L2"},\n'
        '        {10, 0.83f, 0.12f, 0.045f, "R1"}, {11, 0.93f, 0.12f, 0.045f, "R2"},\n'
        '        {12, 0.58f, 0.92f, 0.042f, "STA"}, {13, 0.42f, 0.92f, 0.042f, "SEL"},\n'
        "    };\n"
        "    for (const B &b : kB)\n    {\n"
        "        const bool on = (mask & (1u << b.bit)) != 0;\n"
        "        const ImVec2 c(vp->Pos.x + b.x * w, vp->Pos.y + b.y * h);\n"
        "        const float rad = b.r * h;\n"
        "        dl->AddCircleFilled(c, rad, on ? IM_COL32(212, 42, 61, 180) : IM_COL32(18, 13, 13, 120), 24);\n"
        "        dl->AddCircle(c, rad, IM_COL32(222, 211, 196, 150), 24, 1.5f);\n"
        "        const ImVec2 ts = ImGui::CalcTextSize(b.lbl);\n"
        "        dl->AddText(ImVec2(c.x - ts.x * 0.5f, c.y - ts.y * 0.5f), IM_COL32(222, 211, 196, 230), b.lbl);\n"
        "    }\n"
        "    auto stick = [&](float cx, float cy, float sx, float sy) {\n"
        "        const ImVec2 c(vp->Pos.x + cx * w, vp->Pos.y + cy * h);\n"
        "        const float R = 0.14f * h;\n"
        "        dl->AddCircleFilled(c, R, IM_COL32(18, 13, 13, 90), 32);\n"
        "        dl->AddCircle(c, R, IM_COL32(222, 211, 196, 120), 32, 1.5f);\n"
        "        dl->AddCircleFilled(ImVec2(c.x + sx * R * 0.7f, c.y + sy * R * 0.7f), R * 0.36f, IM_COL32(212, 42, 61, 175), 24);\n"
        "    };\n"
        "    stick(0.13f, 0.77f, st[0], st[1]); stick(0.87f, 0.77f, st[2], st[3]);\n"
        "}\n#endif\n\nnamespace MioPanUi\n{"
    )
    patch_one(ui, [
        ("draw_fn", "namespace MioPanUi\n{", UI_DRAW),
        ("ev", "        ImGui::SetCurrentContext(g_context);\n",
         "        ImGui::SetCurrentContext(g_context);\n#ifdef __ANDROID__\n"
         "        if (event->type == SDL_EVENT_FINGER_DOWN)\n        {\n"
         "            const float tx = event->tfinger.x, ty = event->tfinger.y;\n"
         "            if (ty <= 0.085f && tx >= 0.37f && tx <= 0.47f) { g_show_touch_pad = !g_show_touch_pad; MioPan_InputSetTouchEnabled(g_show_touch_pad && !g_show_main_menu_bar ? 1 : 0); return; }\n"
         "            if (ty <= 0.085f && tx >= 0.53f && tx <= 0.63f) { ToggleMainMenuBar(); MioPan_InputSetTouchEnabled(g_show_touch_pad && !g_show_main_menu_bar ? 1 : 0); return; }\n"
         "        }\n#endif\n"),
        ("call", "    DrawMainMenuBar();\n", "    DrawMainMenuBar();\n#ifdef __ANDROID__\n    DrawAndroidTouchOverlay();\n#endif\n"),
    ])
