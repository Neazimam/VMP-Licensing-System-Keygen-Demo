#pragma once

// ---------------------------------------------------------------------------
// MainUi - the window shown after a licence has been accepted.
//
// This is the file to edit when you want to change the main interface. The
// licence screen lives in auth_gate.cpp and never needs touching for that.
//
// Everything you normally need is already available here:
//   primitives.h   draw_text, draw_text_wrapped, text_width, draw_border, color_tween
//   theme.h        px(), every theme colour (c_background, c_foreground,
//                  c_muted_foreground, c_card, c_border, c_primary, ...) and the
//                  font accessors (font_regular/medium/semibold)
//   rounded_panel.h  rounded_panel::draw
//   icons.h        icons::draw(icons::id::chevron_down, ...)  (Lucide set)
//   motion/motion.h  the mo:: animation helpers
//   form_controls.h  input_draw, checkbox_draw, stateful_button_draw, ...
//   chrome.h       chrome::close_button, chrome::spinner
//   app_config.h   window size and rounding
// ---------------------------------------------------------------------------

namespace solace::main_ui
{
// Draws one frame of the main window.
void render();

// Headless VMProtect serial generation (used by the Keygen GUI and by
// `--gen` command-line testing). Writes license.lic + license.reg.
int generate_selftest(const char* hwid, const char* name, int year, int month, int day,
                      const char* out_dir);
} // namespace solace::main_ui
