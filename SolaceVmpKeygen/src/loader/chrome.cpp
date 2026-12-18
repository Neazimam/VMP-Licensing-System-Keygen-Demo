// ===========================================================================
// chrome.cpp - the two pieces of window furniture every screen shares.
//
//   1. close_button()  the X drawn in the top-right corner of a frameless window
//   2. spinner()       the indeterminate "working" ring
//
// Both take an explicit `scale` so they stay the same physical size on any DPI,
// and an explicit `alpha` so a screen can fade them in or out.
// ===========================================================================

#include "loader/chrome.h"

#include "ui/foundation/primitives.h"
#include "ui/foundation/theme.h"

namespace solace::chrome
{
namespace
{
// Sizes in logical pixels, multiplied by the caller's scale.
constexpr float k_button_size = 30.f; // the square the X lives in
constexpr float k_margin = 10.f;      // gap between that square and the window edge
constexpr float k_button_rounding = 8.f;
constexpr float k_glyph_arm = 5.f;       // half the length of each stroke of the X
constexpr float k_glyph_thickness = 1.6f;
} // namespace

bool close_button(ImDrawList* draw_list, const ImRect& area, float scale, float alpha)
{
    if (!draw_list || scale <= 0.f)
        return false;

    const float size = k_button_size * scale;
    const float margin = k_margin * scale;

    // Anchor to the top-right of `area`, which callers pass as the plate or card
    // that fills the whole client area of the frameless window.
    const ImVec2 top_left(area.Max.x - margin - size, area.Min.y + margin);
    const ImVec2 bottom_right(top_left.x + size, top_left.y + size);

    // ImGui only routes mouse input to items it knows about, so the button is
    // registered as an invisible item and then queried. Doing this also means the
    // window-drag handler sees the cursor as "over an item" and does not start
    // moving the window when the user grabs the X.
    ImGui::PushID("window-close");
    ImGui::SetCursorScreenPos(top_left);
    ImGui::InvisibleButton("btn", ImVec2(size, size));
    const bool hovered = ImGui::IsItemHovered();
    const bool pressed = ImGui::IsItemClicked(ImGuiMouseButton_Left);
    ImGui::PopID();

    // Hover feedback: a subtle plate behind the glyph.
    if (hovered)
        draw_list->AddRectFilled(top_left, bottom_right, mo::with_alpha(c_card, alpha),
                                 k_button_rounding * scale);

    // The glyph turns the destructive red on hover, which is the usual signal
    // that this control closes something.
    const ImU32 colour = mo::with_alpha(hovered ? c_destructive : c_muted_foreground, alpha);
    const ImVec2 centre((top_left.x + bottom_right.x) * 0.5f,
                        (top_left.y + bottom_right.y) * 0.5f);
    const float arm = k_glyph_arm * scale;
    const float thickness = k_glyph_thickness * scale;

    // Two strokes make the X. Using draw-list lines rather than a font glyph keeps
    // it crisp at any size and independent of the icon set.
    draw_list->AddLine(ImVec2(centre.x - arm, centre.y - arm),
                       ImVec2(centre.x + arm, centre.y + arm), colour, thickness);
    draw_list->AddLine(ImVec2(centre.x + arm, centre.y - arm),
                       ImVec2(centre.x - arm, centre.y + arm), colour, thickness);

    return pressed;
}

void spinner(ImDrawList* draw_list, const ImVec2& centre, float diameter, float phase,
             ImU32 colour)
{
    if (!draw_list || diameter <= 0.f)
        return;

    const float radius = diameter * 0.5f;

    // The stroke scales with the ring so the same call looks right at any size,
    // but never becomes hairline thin.
    const float thickness = ImMax(2.f, radius * 0.16f);

    // A dim full ring gives the eye something stable, and the bright arc sweeping
    // over it reads as motion.
    draw_list->AddCircle(centre, radius, mo::with_alpha(colour, 0.16f), 0, thickness);

    constexpr int k_segments = 36;
    constexpr float k_sweep = 4.4f; // radians of arc covered by the bright head

    // ImDrawList has no arc primitive, so the bright portion is drawn as a row of
    // overlapping dots along the circle. k_segments makes them merge into a
    // continuous stroke at the sizes this app uses.
    for (int i = 0; i < k_segments; ++i)
    {
        const float t = (float)i / (float)k_segments;
        const float angle = phase + t * k_sweep;

        // Fade from tail to head so the leading edge is the brightest point.
        const float alpha = 0.15f + 0.85f * t;
        const ImVec2 point(centre.x + cosf(angle) * radius, centre.y + sinf(angle) * radius);
        draw_list->AddCircleFilled(point, thickness * 0.5f, mo::with_alpha(colour, alpha),
                                   k_segments);
    }
}
} // namespace solace::chrome
