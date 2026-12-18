// ===========================================================================
// desktop_app.cpp - the bootstrap and the frame loop.
//
// Start-up order:
//   1. turn on DPI awareness and work out the initial scale
//   2. create the frameless Win32 window (win32_window) and its swap chain
//      (d3d11_renderer)
//   3. start ImGui with the Win32 and DX11 backends
//   4. load assets, then start the KeyAuth session on its worker thread
//   5. loop: pump messages, pump ImGui, draw one application frame, present
//
// The loop never blocks on the network. Everything that talks to KeyAuth runs on
// auth_service's worker thread and is read back through a mutex guarded snapshot,
// which is why the licence screen can keep animating while a request is in
// flight.
// ===========================================================================

#include "loader/desktop_app.h"

#include "loader/app.h"
#include "loader/auth_gate.h"
#include "loader/asset_io.h"
#include "loader/avatars.h"
#include "loader/images.h"
#include "loader/diagnostics.h"
#include "loader/environment.h"
#include "loader/product_info.h"
#include "loader/geist_data.h"
#include "loader/snapshot.h"
#include "loader/d3d11_renderer.h"
#include "loader/win32_window.h"
#include "loader/auth_service.h"
#include "ui/foundation/rounded_panel.h"
#include "ui/foundation/runtime.h"
#include "ui/foundation/theme.h"
#include "ui/foundation/typography/font_cache.h"

#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"

#include <array>
#include <cstdio>
#include <optional>
#include <string>

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND window, UINT message,
                                                             WPARAM w_param, LPARAM l_param);

namespace solace::runtime
{
namespace
{
// ---------------------------------------------------------------------------
// Console and drag plumbing.
// ---------------------------------------------------------------------------

// Set from the window procedure the moment a left mouse button goes down, and
// cleared by drag_host_window once it has been looked at. The raw Win32 message
// is the drag trigger rather than ImGui's own click state: ImGui clears its
// input state when the app loses focus, so the click that brings the window
// back into focus can be missed - and that click is exactly the one users drag
// with. Reading the message directly means the very first click always works.
bool g_left_press_waiting = false;

bool take_left_press()
{
    const bool waiting = g_left_press_waiting;
    g_left_press_waiting = false;
    return waiting;
}

// Gives the process a private, hidden console before anything else runs.
//
// This is a windows-subsystem binary, so it has no console of its own, and some
// of the components it loads shell out to console tools (the licence client's
// integrity checks run utilities such as certutil). Windows gives a console
// process spawned from a console-less parent a brand new console WINDOW, which
// flashes on screen. A child attaches to its parent's console instead, so one
// hidden console here means nothing the app runs can ever flash a window.
void install_hidden_console()
{
    if (::GetConsoleWindow() != nullptr)
        return; // started from a terminal; leave the caller's console alone

    if (!::AllocConsole())
        return;

    if (HWND console = ::GetConsoleWindow())
        ::ShowWindow(console, SW_HIDE);
}

void set_ui_dpi(UINT dpi, bool rebuild_fonts)
{
    const UINT safe_dpi = dpi > 0 ? dpi : USER_DEFAULT_SCREEN_DPI;
    ui_runtime::set_scale(
        static_cast<float>(safe_dpi) / static_cast<float>(USER_DEFAULT_SCREEN_DPI), rebuild_fonts);
}

void warm_fonts()
{
    fonts.get(geist_regular, 12);
    fonts.get(geist_regular, 14);
    fonts.get(geist_regular, 16);
    fonts.get(geist_medium, 14);
    fonts.get(geist_medium, 16);
    fonts.get(geist_semibold, 20);
}

std::optional<LRESULT> handle_window_message(void*, HWND window, UINT message, WPARAM w_param,
                                             LPARAM l_param)
{
    // Recorded before ImGui sees the message: see take_left_press().
    if (message == WM_LBUTTONDOWN)
        g_left_press_waiting = true;

    if (ImGui_ImplWin32_WndProcHandler(window, message, w_param, l_param))
        return static_cast<LRESULT>(true);

    switch (message)
    {
    case WM_DPICHANGED:
        set_ui_dpi(static_cast<UINT>(HIWORD(w_param)), true);
        break;

    case WM_KEYDOWN:
        // Escape closes the window, but not while the licence screen is showing:
        // that would quit the app mid sign-in.
        if (w_param == VK_ESCAPE && !auth_gate::active())
        {
            ::PostMessageW(window, WM_CLOSE, 0, 0);
            return static_cast<LRESULT>(0);
        }
        break;
    }
    return std::nullopt;
}

class imgui_session final
{
  public:
    imgui_session() = default;
    ~imgui_session()
    {
        shutdown();
    }

    imgui_session(const imgui_session&) = delete;
    imgui_session& operator=(const imgui_session&) = delete;

    [[nodiscard]] bool initialize(HWND window, ID3D11Device* device, ID3D11DeviceContext* context)
    {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        context_created_ = true;

        ImGuiIO& io = ImGui::GetIO();
        io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
        io.IniFilename = nullptr;
        io.Fonts->TexMinWidth = 1024;
        io.Fonts->TexMinHeight = 1024;

        ImGui::StyleColorsDark();
        ImGui::GetStyle().CircleTessellationMaxError = 0.10f;

        win32_initialized_ = ImGui_ImplWin32_Init(window);
        if (!win32_initialized_)
            return false;

        dx11_initialized_ = ImGui_ImplDX11_Init(device, context);
        return dx11_initialized_;
    }

    void new_frame() const
    {
        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();
    }

  private:
    void shutdown() noexcept
    {
        if (dx11_initialized_)
        {
            ImGui_ImplDX11_Shutdown();
            dx11_initialized_ = false;
        }
        if (win32_initialized_)
        {
            ImGui_ImplWin32_Shutdown();
            win32_initialized_ = false;
        }
        if (context_created_)
        {
            ui_runtime::clear_animation_states();
            ImGui::DestroyContext();
            context_created_ = false;
        }
    }

    bool context_created_ = false;
    bool win32_initialized_ = false;
    bool dx11_initialized_ = false;
};

class ui_services final
{
  public:
    ui_services() = default;
    ~ui_services()
    {
        shutdown();
    }

    ui_services(const ui_services&) = delete;
    ui_services& operator=(const ui_services&) = delete;

    void initialize(const platform::d3d11_renderer& renderer)
    {
        active_ = true;

        const std::string theme = environment::value("THEME");
        if (!theme.empty())
            solace::set_dark(_stricmp(theme.c_str(), "light") != 0);

        fonts.install_kerning();
        warm_fonts();

        images::options slides;
        slides.max_edge = 1024;
        slides.aspect = 416.f / 650.f;
        slides.radius_ratio = 0.f;
        slides.saturate = 1.f;
        images::load_folder(asset_io::asset_directory(L"slides", L"SLIDES"), slides);

        const bool panel_initialized =
            solace::rounded_panel::init(renderer.device(), renderer.context());

        avatars::load(asset_io::asset_directory(L"avatars", L"AVATARS"),
                      asset_io::asset_directory(L"logos", L"LOGOS"),
                      asset_io::asset_directory(L"brands", L"BRANDS"), renderer.device(),
                      renderer.context());

        if (!panel_initialized)
            diagnostics::warning("ui",
                                 "Rounded panel shader unavailable; using geometry fallback.");

        // Start the KeyAuth session and the update check on a worker thread.
        security::auth_service::start();
    }

    void begin_frame(const platform::d3d11_renderer& renderer) const
    {
        snapshot::attach(renderer.device(), renderer.context(), renderer.swap_chain());
        fonts.update();
        images::update(renderer.device(), renderer.context());
    }

    void after_render(const platform::d3d11_renderer& renderer) const
    {
        snapshot::poll(renderer.device(), renderer.context(), renderer.swap_chain());
    }

  private:
    void shutdown() noexcept
    {
        if (!active_)
            return;

        images::shutdown();
        solace::rounded_panel::shutdown();
        avatars::shutdown();
        snapshot::shutdown();
        active_ = false;
    }

    bool active_ = false;
};


// Lets the user move the frameless window by dragging it from any point that is
// not an interactive control.
//
// This hands the drag to Windows rather than moving the window by hand: sending
// WM_NCLBUTTONDOWN with HTCAPTION puts the system into its own window-move loop,
// which handles cursor capture, the 1-pixel snap, multi-monitor edges and the
// window staying under the cursor. Doing that by hand with SetWindowPos, as this
// used to, is slower, tears against the per-frame layout, and fights with the
// code that centres the window.
//
// A drag may start from anywhere inside the plate: ImGui only knows about the
// controls it was told about, so the cursor merely being inside the client area
// counts as "on the window", which covers custom-drawn surfaces and the edge
// strips ImGui itself does not track. Controls - the close button, the combo box
// and its menu, the buttons - register as items, so hovering or pressing one
// keeps its own clicks. While a popup is open the first click belongs to the
// popup and never starts a drag.
//
// The press itself is taken from the raw WM_LBUTTONDOWN the window procedure
// records (take_left_press), not from ImGui's click state, so a click ImGui
// never registers - such as the one that returns focus to the window - still
// starts a drag.
void drag_host_window(HWND window)
{
    const ImGuiIO& io = ImGui::GetIO();
    const ImVec2 host = ui_runtime::host_size;

    const bool inside_plate = io.MousePos.x >= 0.f && io.MousePos.y >= 0.f &&
                              io.MousePos.x < host.x && io.MousePos.y < host.y;

    const bool popup_open =
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

    const bool can_start_drag =
        (inside_plate || ImGui::IsWindowHovered(ImGuiHoveredFlags_AnyWindow)) &&
        !ImGui::IsAnyItemHovered() && !ImGui::IsAnyItemActive() && !popup_open;

    // Always consumed, so a press that was rejected (on a control, or while a
    // popup was open) can never leak into a later frame.
    const bool pressed = take_left_press();

    if (can_start_drag && pressed)
    {
        diagnostics::info("drag", "starting system move loop");
        ::ReleaseCapture();
        ::SendMessageW(window, WM_NCLBUTTONDOWN, HTCAPTION, 0);
    }
}

// Resizes the real window to match ui_runtime::host_size, and re-centres it.
//
// CENTRING HAPPENS ONLY WHEN THE SIZE CHANGES. Centring on every frame would
// fight with drag_host_window(): the user drags the window, and the next frame
// snaps it back to the middle of the display. So the last applied size is
// remembered, and the window is only re-centred when the application actually
// asks for a different one, which happens when switching between the licence
// screen and the main window.
void sync_host_size(const platform::win32_window& window)
{
    const int width =
        ui_runtime::host_size.x > 1.f ? static_cast<int>(ui_runtime::host_size.x + 0.5f) : 1;
    const int height =
        ui_runtime::host_size.y > 1.f ? static_cast<int>(ui_runtime::host_size.y + 0.5f) : 1;

    // -1 means "no size applied yet", so the first frame always centres.
    static int applied_width = -1;
    static int applied_height = -1;

    window.set_client_size(
        platform::client_extent{static_cast<UINT>(width), static_cast<UINT>(height)});

    if (width == applied_width && height == applied_height)
        return; // same screen, same size: leave the window wherever the user put it

    applied_width = width;
    applied_height = height;
    window.center_on_display();
}
} // namespace

int run_desktop_app()
{
    install_hidden_console();

    ImGui_ImplWin32_EnableDpiAwareness();
    const UINT initial_dpi = ::GetDpiForSystem();
    set_ui_dpi(initial_dpi, false);

    platform::window_config window_config;
    window_config.class_name = product_info::window_class;
    window_config.title = product_info::window_title;

    platform::win32_window window;
    if (!window.create(window_config, initial_dpi, handle_window_message))
    {
        diagnostics::error("window", "Failed to create the Win32 host window.",
                           static_cast<long>(::GetLastError()));
        return diagnostics::to_process_exit_code(diagnostics::exit_code::window_initialization);
    }

    platform::d3d11_renderer renderer;
    if (!renderer.initialize(window.native_handle()))
    {
        diagnostics::error("renderer", "Failed to initialize Direct3D 11.",
                           static_cast<long>(renderer.last_error()));
        return diagnostics::to_process_exit_code(diagnostics::exit_code::renderer_initialization);
    }

    window.show();

    imgui_session imgui;
    if (!imgui.initialize(window.native_handle(), renderer.device(), renderer.context()))
    {
        diagnostics::error("imgui", "Failed to initialize an ImGui platform backend.");
        return diagnostics::to_process_exit_code(diagnostics::exit_code::imgui_initialization);
    }

    ui_services services;
    services.initialize(renderer);
    diagnostics::info("runtime", "Solace started.");

    diagnostics::exit_code exit_code = diagnostics::exit_code::success;
    while (window.pump_messages())
    {
        // If the window is fully hidden there is nothing to draw, so idle instead
        // of burning a core on invisible frames.
        const HRESULT visibility = renderer.test_occlusion();
        if (visibility == DXGI_STATUS_OCCLUDED)
        {
            ::Sleep(10);
            continue;
        }
        if (FAILED(visibility))
        {
            diagnostics::error("renderer", "Swap-chain visibility test failed.",
                               static_cast<long>(visibility));
            exit_code = diagnostics::exit_code::rendering_failure;
            break;
        }

        // The application asks for a window size by setting ui_runtime::host_size.
        // The resize is applied here, between frames, because the swap chain has
        // to be rebuilt and that cannot happen mid-draw.
        const std::optional<platform::client_extent> resize = window.take_pending_resize();
        if (resize && resize->width != 0 && resize->height != 0)
        {
            // Draw commands store raw ImTextureIDs. Release the old backdrop
            // before the swap-chain buffer and its SRV can be replaced.
            snapshot::invalidate_backdrop();
            if (!renderer.resize(resize->width, resize->height))
            {
                diagnostics::error("renderer", "Failed to resize the swap chain.",
                                   static_cast<long>(renderer.last_error()));
                exit_code = diagnostics::exit_code::rendering_failure;
                break;
            }
        }

        services.begin_frame(renderer);
        imgui.new_frame();

        // auth_gate::render() shows the licence screen and returns false until a
        // session is valid, after which main_ui::render() draws the main window.
        // See app.cpp for that branch.
        solace::application::render_frame();
        ui_runtime::collect_animation_states();
        drag_host_window(window.native_handle());
        // Re-centres and resizes the real window to match host_size.
        sync_host_size(window);

        ImGui::Render();
        renderer.clear(std::array<float, 4>{0.f, 0.f, 0.f, 0.f});
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());

        services.after_render(renderer);
        const HRESULT present_result = renderer.present(1);
        if (FAILED(present_result))
        {
            diagnostics::error("renderer", "Failed to present the frame.",
                               static_cast<long>(present_result));
            exit_code = diagnostics::exit_code::rendering_failure;
            break;
        }
    }

    diagnostics::info("runtime", "Solace stopped.");
    return diagnostics::to_process_exit_code(exit_code);
}
} // namespace solace::runtime
