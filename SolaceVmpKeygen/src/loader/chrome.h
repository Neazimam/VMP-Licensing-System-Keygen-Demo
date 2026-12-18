#pragma once

#include "imgui.h"
#include "imgui_internal.h"

namespace solace::chrome
{
// Draws the frameless window's close button in the top-right corner of `area`
// and reports whether it was pressed this frame.
//
// The button reserves its square so the window-drag handler does not start a
// move when the user grabs it.
[[nodiscard]] bool close_button(ImDrawList* draw_list, const ImRect& area, float scale, float alpha);

// Draws an indeterminate spinner centred on `centre`. `phase` advances with time
// and is supplied by the caller, so the caller owns the clock.
void spinner(ImDrawList* draw_list, const ImVec2& centre, float diameter, float phase,
             ImU32 colour);
} // namespace solace::chrome
