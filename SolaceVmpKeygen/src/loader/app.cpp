// ===========================================================================
// app.cpp - one frame of the application.
//
// This file is deliberately thin. It decides which of the two screens owns the
// window and hands over:
//
//   auth_gate::render()  the licence screen / hardcoded-key loading window.
//                        Returns false while it still owns the window, so
//                        nothing else is drawn.
//   main_ui::render()    the main window, defined in mainui.cpp. EDIT THAT FILE
//                        to change the main interface; nothing here needs to
//                        change.
//
// Which route is taken is decided in app_config.h. A hardcoded licence key makes
// auth_gate show its loading circle instead of the form; either route ends up in
// main_ui once KeyAuth accepts the key.
// ===========================================================================

#include "loader/app.h"

#include "loader/auth_gate.h"
#include "loader/geist_data.h"
#include "loader/mainui.h"
#include "ui/foundation/runtime.h"
#include "ui/foundation/theme.h"
#include "ui/foundation/typography/font_cache.h"

namespace solace::application
{
namespace
{
struct app_state
{
    bool fonts_warmed = false;
};

app_state& state()
{
    static app_state instance;
    return instance;
}

// Build the font sizes the interface uses once, up front. Doing this lazily inside
// a frame would rasterise mid-draw and show up as a hitch on the first paint.
void warm_fonts()
{
    fonts.get(geist_regular, text_xs);
    fonts.get(geist_regular, text_sm);
    fonts.get(geist_medium, text_sm);
    fonts.get(geist_semibold, text_xl);
}
} // namespace

// Called once per frame by the loop in desktop_app.cpp, between
// ImGui::NewFrame() and ImGui::Render().
void render_frame()
{
    app_state& s = state();

    if (!s.fonts_warmed)
    {
        s.fonts_warmed = true;
        warm_fonts();
    }

    // The licence gate owns the window until a session is valid. While it returns
    // false, stop here so the main window is not drawn underneath it.
    if (!auth_gate::render())
        return;

    // Signed in: draw the main interface.
    main_ui::render();
}
} // namespace solace::application
