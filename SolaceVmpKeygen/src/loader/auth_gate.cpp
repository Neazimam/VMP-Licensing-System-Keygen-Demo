// ===========================================================================
// auth_gate.cpp - the licence screen, and the loading window used when a key is
// hardcoded.
//
// This module owns the window until a KeyAuth session is valid. It has three
// possible appearances, chosen by the state it reads from auth_service:
//
//   1. The FORM          no key in app_config.h, not authenticated yet. That is
//                        the card with the key field, "Remember this key" and
//                        the Unlock button, further down this file.
//
//   2. The LOADING circle  a key IS hardcoded in app_config.h. The key is handed
//                        to auth_service on the first frame and this window shows
//                        a spinner and "Signing in..." until KeyAuth answers. The
//                        form is never drawn, so the user never sees it.
//
//   3. LICENCE REJECTED  the hardcoded key was refused. Same small window, but it
//                        replaces the spinner with the server's reason so the app
//                        does not spin forever. Fix the key in app_config.h.
//
// render() returns true once authentication succeeds, at which point app.cpp
// stops calling this and draws mainui.cpp instead.
//
// HOW TO CHANGE THE HARDCODED KEY: edit src/loader/app_config.h. Nothing in this
// file needs to change.
// ===========================================================================

#include "loader/auth_gate.h"

#include "loader/app_config.h"
#include "loader/auth_service.h"
#include "loader/brand.h"
#include "loader/chrome.h"
#include "ui/controls/form_controls.h"
#include "ui/foundation/primitives.h"
#include "ui/foundation/rounded_panel.h"
#include "ui/foundation/runtime.h"
#include "ui/foundation/theme.h"

#include <cmath>
#include <string>

#include <windows.h>

namespace solace::auth_gate
{
namespace
{
// Everything the screen remembers between frames. A single static instance is
// used, which is fine because there is exactly one licence screen.
struct gate_state
{
    // --- form state ---
    char license[128] = ""; // the text field's buffer; ImGui edits this directly
    bool remember = true;   // "Remember this key" is on by default

    input_state key_input;              // animated field chrome for `license`
    checkbox_state remember_box;        // animated checkbox chrome
    stateful_button_state submit;       // animated Unlock button

    mo::presence message_presence;      // drives the message fade
    std::string message_text;
    std::string last_license;           // the key most recently handed to auth_service
    bool submitted = false;             // true after the first Unlock press

    // --- hardcoded-key state ---
    // True once the key from app_config.h has been handed over, so it is
    // submitted exactly once on the first frame rather than every frame.
    bool auto_submitted = false;
    float spin = 0.f; // advances with time; drives the spinner rotation
};

gate_state& state()
{
    static gate_state instance;
    return instance;
}

// True when app_config.h provides a key. Checked every frame (it is a compile
// time constant, so this costs nothing) and selects between the two modes.
[[nodiscard]] bool has_hardcoded_license()
{
    return config::license_key != nullptr && config::license_key[0] != '\0';
}

// The hardcoded-key window. Shows a spinner while KeyAuth is being asked, and the
// server's rejection reason if it says no. Always returns false: while this is on
// screen the main window must not draw. app.cpp keeps calling render() until
// auth_service reports authenticated, at which point the auto-login branch is
// skipped because render() returns true before reaching it.
bool render_auto_login(float dt)
{
    gate_state& s = state();

    // Spin at a fixed speed regardless of frame rate.
    s.spin += dt * 4.2f;

    const security::status status = security::auth_service::snapshot();

    // Hand the key over once. auth_service does the network work on its own
    // thread, so this call returns immediately and the loop keeps drawing.
    if (!s.auto_submitted)
    {
        s.auto_submitted = true;
        s.last_license = config::license_key;
        // remember = true, so a good key is stored beside the executable and
        // later launches need no network round trip for the licence itself.
        security::auth_service::submit_license(s.last_license, true);
    }

    // A fixed, compact window. ui_runtime::host_size is what desktop_app reads to
    // resize the real Win32 window, and it also re-centres it.
    const float width = px(config::licence_window_width);
    const float height = px(150.f);
    ui_runtime::host_size = ImVec2(width, height);

    ImGui::SetNextWindowSize(ImVec2(width, height));
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));

    ImGui::Begin("Licence", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    {
        ui_runtime::apply_style();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        ImDrawList* dl = window->DrawList;
        const ImRect card(window->Pos, window->Pos + window->Size);

        // The window is frameless and transparent, so the card is drawn by hand.
        rounded_panel::draw(dl, card.Min, card.Max, c_background,
                            px(config::window_rounding));
        draw_border(dl, card, px(config::window_rounding), px(1.f), c_border, c_background);

        // Same close button as every other screen.
        if (chrome::close_button(dl, card, ui_runtime::scale, 1.f))
        {
            HWND host = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
            if (host)
                ::PostMessageW(host, WM_CLOSE, 0, 0);
        }

        const ImVec2 centre = card.GetCenter();

        if (status.state == security::phase::failed)
        {
            // KeyAuth refused the hardcoded key. Show why instead of spinning on.
            // There is no retry button: the key is a compile time constant, so the
            // only fix is to edit app_config.h and rebuild.
            ImFont* title = font_semibold(16.f);
            const char* heading = "Licence rejected";
            const float heading_width = text_width(title, heading);
            draw_text(dl, title, ImVec2(centre.x - heading_width * 0.5f, centre.y - px(26.f)),
                      c_foreground, heading);

            // status.message is the server's own wording; fall back to a pointer to
            // the config when it is empty (for example a network failure).
            ImFont* body = font_regular(text_xs);
            const char* detail = status.message.empty() ? "Check the key in app_config.h."
                                                        : status.message.c_str();
            const float wrap = card.GetWidth() - px(32.f);
            draw_text_wrapped(dl, body, ImVec2(card.Min.x + px(16.f), centre.y),
                              c_destructive, detail, wrap, px(18.f));
        }
        else
        {
            // Still working: KeyAuth is being contacted, or (during an update) the
            // advertised payload is being downloaded. fmodf keeps the phase in one
            // turn so the rotation never loses precision on a long run.
            chrome::spinner(dl, ImVec2(centre.x, centre.y - px(10.f)), px(34.f),
                            fmodf(s.spin, 6.2831853f), c_foreground);

            const char* label = status.state == security::phase::updating
                                    ? "Installing update..."
                                    : "Signing in...";
            ImFont* font = font_regular(text_xs);
            const float label_width = text_width(font, label);
            draw_text(dl, font, ImVec2(centre.x - label_width * 0.5f, centre.y + px(20.f)),
                      c_muted_foreground, label);
        }
    }
    ImGui::End();
    return false;
}

// The UI is shown before any frame has run, so the first snapshot drives the
// label and the button state.
button_state button_for(const security::status& status)
{
    switch (status.state)
    {
    case security::phase::starting:
    case security::phase::authenticating:
        return btn_loading;
    case security::phase::updating:
        return btn_loading;
    case security::phase::failed:
        return btn_error;
    default:
        return btn_idle;
    }
}

const char* label_for(const security::status& status)
{
    switch (status.state)
    {
    case security::phase::starting:
        return "Connecting";
    case security::phase::authenticating:
        return "Checking";
    case security::phase::updating:
        return "Updating";
    case security::phase::failed:
        return "Try again";
    default:
        return "Unlock";
    }
}

const char* blurb_for(const security::status& status)
{
    switch (status.state)
    {
    case security::phase::starting:
        return "Contacting the licence service.";
    case security::phase::updating:
        return "A required update is being installed. The app will restart.";
    default:
        return "Enter your licence key to continue.";
    }
}
} // namespace

// ---------------------------------------------------------------------------
// render() - the single entry point app.cpp calls every frame.
//
// Returns true when the licence is valid and the main window may be drawn.
// Returns false while this module still owns the window.
// ---------------------------------------------------------------------------
bool render()
{
    gate_state& s = state();
    const float dt = ImGui::GetIO().DeltaTime;

    // Success is checked FIRST, before any branch below. render_auto_login()
    // always returns false while it is drawing, so if this test came later the
    // hardcoded-key path could never hand over to the main window and would sit
    // on its loading circle forever.
    if (security::auth_service::authenticated())
        return true;

    // Branch one: a key is hardcoded in app_config.h, so the form is never shown.
    // Checked before the form is laid out, so the user never sees it flash.
    if (has_hardcoded_license())
        return render_auto_login(dt);

    // Branch two: no hardcoded key, and not signed in yet, so the user gets the
    // form below. If a previously remembered key had already signed us in, the
    // authenticated() check above would have returned already.
    const security::status status = security::auth_service::snapshot();

    // --- the normal licence form -------------------------------------------------
    // From here on this is the card the user types into.

    // Any of these means a request is in flight, so the field and button lock.
    const button_state button = button_for(status);
    const bool busy = status.state == security::phase::starting ||
                      status.state == security::phase::authenticating ||
                      status.state == security::phase::updating;

    // A failed state only paints the field red once the user has actually pressed
    // Unlock, so the screen does not greet them with a red box on first launch.
    const bool show_failure = status.state == security::phase::failed && s.submitted;

    // Describe the key field for the one frame being built. `buf` points straight
    // at gate_state::license, which is where ImGui writes what the user types.
    input_desc key_desc;
    key_desc.label = "Licence key";
    key_desc.placeholder = "XXXX-XXXX-XXXX-XXXX";
    key_desc.buf = s.license;
    key_desc.buf_size = IM_ARRAYSIZE(s.license);
    key_desc.left = icon_lock;
    key_desc.disabled = busy;
    if (show_failure)
        key_desc.error = status.message.c_str();

    // Advance the animated chrome. These run every frame whether or not the
    // controls are interacted with, because they own springs that need to settle.
    input_update(s.key_input, key_desc, dt);
    checkbox_update(s.remember_box, s.remember, dt);
    stateful_button_update(s.submit, button, label_for(status), dt);

    // The line under the title. While an update is running we surface the
    // updater's own progress text; otherwise it is the phase blurb.
    const char* message = status.state == security::phase::updating ? status.message.c_str()
                                                                    : blurb_for(status);
    s.message_presence.update(message != nullptr && *message != '\0', dt, 0.2f);

    // Usable width inside the card: full width minus the 1px border on each side
    // minus 16px of padding on each side.
    const float content_width = px(config::licence_window_width - 2.f - 32.f);

    // The window height is measured rather than fixed, so a longer message or a
    // taller error simply makes the card grow. Each line mirrors a step below.
    const int blurb_lines = wrapped_line_count(font_regular(text_sm), message, content_width);
    float height = px(24.f);
    height += px(30.f);
    height += px(20.f) * (float)blurb_lines;
    height += px(24.f);
    height += input_height(s.key_input);
    height += px(16.f);
    height += px(20.f);
    height += px(24.f);
    height += px(44.f);
    height += px(24.f);
    height += px(1.f) * 2.f;

    ui_runtime::host_size = ImVec2(px(config::licence_window_width), height);

    ImGui::SetNextWindowSize(ImVec2(px(config::licence_window_width), height));
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));

    ImGui::Begin("Licence", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    {
        ui_runtime::apply_style();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        ImDrawList* dl = window->DrawList;
        const ImRect card(window->Pos, window->Pos + window->Size);

        rounded_panel::draw(dl, card.Min, card.Max, c_background, px(config::window_rounding));
        draw_border(dl, card, px(config::window_rounding), px(1.f), c_border, c_background);

        // Frameless window: the close button lives in the card's top-right corner.
        if (chrome::close_button(dl, card, ui_runtime::scale, 1.f))
        {
            HWND host = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
            if (host)
                ::PostMessageW(host, WM_CLOSE, 0, 0);
        }

        // Everything below is laid out top-down from a running `y`, in the same
        // order as the height calculation above. If you add a control, add its
        // height there too or the card will clip it.
        const float x = card.Min.x + px(16.f);
        float y = card.Min.y + px(24.f);

        // Title: the product name.
        ImFont* title = font_semibold(20.f);
        draw_text(dl, title, ImVec2(x, y + line_top(title, px(28.f))), c_foreground,
                  brand::product);
        y += px(30.f);

        // Blurb: explains the current phase, or carries the updater's progress.
        draw_text_wrapped(dl, font_regular(text_sm), ImVec2(x, y), c_muted_foreground, message,
                          content_width, px(20.f));
        y += px(20.f) * (float)blurb_lines;
        y += px(24.f);

        // The licence key field. `blurred` would report focus loss; this screen
        // does not validate on blur, so it is ignored.
        bool blurred = false;
        input_draw("licence", s.key_input, key_desc, ImVec2(x, y), content_width, &blurred);
        y += input_height(s.key_input);
        y += px(16.f);

        // "Remember this key" writes straight into gate_state::remember, which is
        // what gets passed to submit_license below.
        checkbox_draw("remember", s.remember_box, &s.remember, "Remember this key",
                      ImVec2(x, y), busy);
        y += px(20.f);
        y += px(24.f);

        // Unlock. `busy` disables it while a request is in flight, so a double
        // click cannot spend a key twice.
        const bool pressed =
            stateful_button_draw("unlock", s.submit, button, ImVec2(x, y), content_width, busy);
        if (pressed)
        {
            // submitted gates the red error styling; auth_service does the actual
            // work on its worker thread and the result arrives on a later frame.
            s.submitted = true;
            s.last_license = s.license;
            security::auth_service::submit_license(s.last_license, s.remember);
        }
        y += px(44.f);

        // A hairline that closes the card off visually.
        if (!s.remember)
            dl->AddRectFilled(ImVec2(x, y), ImVec2(x + content_width, y + px(1.f)),
                              c_border);
    }
    ImGui::End();
    return false;
}

// Called when the user signs out. Clears the form and forgets the stored key, so
// the next launch starts at the empty licence screen.
void sign_out()
{
    security::auth_service::sign_out();

    gate_state& s = state();
    s.license[0] = '\0';
    s.last_license.clear();
    s.message_text.clear();
    s.submitted = false;
}

// True while this module still owns the window. Used by the window message
// handler to decide whether Escape should quit the app (it should not, mid
// sign-in).
bool active()
{
    return !security::auth_service::authenticated();
}
} // namespace solace::auth_gate
