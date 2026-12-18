#pragma once
#include "imgui.h"
#include <cmath>

// ============================================================
//  Window sizes
// ============================================================
static constexpr float LOGIN_W = 400.f;
static constexpr float LOGIN_H = 300.f;
static constexpr float UPDATE_W = 420.f;
static constexpr float UPDATE_H = 160.f;

namespace LoginUI
{
    static char s_key[256] = {};
    static bool s_init = false;

    // ---- colour palette ----
    static const ImU32 cAccent = IM_COL32(214, 23, 28, 255);
    static const ImU32 cAccentD = IM_COL32(128, 13, 18, 255);
    static const ImU32 cBg = IM_COL32(10, 10, 13, 255);
    static const ImU32 cPanel = IM_COL32(18, 18, 22, 255);
    static const ImU32 cBorder = IM_COL32(48, 48, 54, 255);
    static const ImU32 cText = IM_COL32(235, 235, 238, 255);
    static const ImU32 cDim = IM_COL32(100, 100, 108, 255);
    static const ImU32 cErr = IM_COL32(255, 72, 72, 255);

    static void DrawBG(ImDrawList* dl, ImVec2 p, ImVec2 sz, float t)
    {
        ImVec2 e = { p.x + sz.x, p.y + sz.y };
        dl->AddRectFilled(p, e, cBg);
        for (float y = p.y; y < e.y; y += 5.f)
            dl->AddLine({ p.x, y }, { e.x, y }, IM_COL32(255, 255, 255, 4));
        float lw = sz.x * (0.2f + 0.8f * fabsf(sinf(t * 0.5f)));
        float lx = p.x + (sz.x - lw) * 0.5f;
        dl->AddLine({ lx, e.y - 1 }, { lx + lw, e.y - 1 }, IM_COL32(214, 23, 28, 140), 2.f);
        float b = 40.f;
        dl->AddLine(p, { p.x + b, p.y }, cAccent, 2.f);
        dl->AddLine(p, { p.x,     p.y + b }, cAccent, 2.f);
        dl->AddLine({ e.x, p.y }, { e.x - b, p.y }, cAccent, 2.f);
        dl->AddLine({ e.x, p.y }, { e.x,     p.y + b }, cAccent, 2.f);
        dl->AddLine({ p.x, e.y }, { p.x + b, e.y }, cAccent, 2.f);
        dl->AddLine({ p.x, e.y }, { p.x,     e.y - b }, cAccent, 2.f);
        dl->AddLine(e, { e.x - b, e.y }, cAccent, 2.f);
        dl->AddLine(e, { e.x,     e.y - b }, cAccent, 2.f);
    }

    static void DrawPanel(ImDrawList* dl, ImVec2 p, ImVec2 sz)
    {
        ImVec2 e = { p.x + sz.x, p.y + sz.y };
        dl->AddRectFilled({ p.x + 4, p.y + 5 }, { e.x + 4, e.y + 5 }, IM_COL32(0, 0, 0, 90), 6.f);
        dl->AddRectFilled(p, e, cPanel, 6.f);
        dl->AddRect(p, e, cBorder, 6.f, 0, 1.f);
        dl->AddLine({ p.x + 8, p.y + 1 }, { e.x - 8, p.y + 1 }, IM_COL32(214, 23, 28, 120), 1.5f);
    }

    // ----------------------------------------------------------------
    //  Login card
    //  Layout (LOGIN_W=400, LOGIN_H=300):
    //    0–36   : title bar
    //    44–58  : "LICENSE KEY" label
    //    60–94  : input field  (h=34)
    //    104–120: remember checkbox
    //    128–152: error message area (h=24, only shown on FAILED)
    //    248–284: SIGN IN button  (pinned 16px from bottom)
    // ----------------------------------------------------------------
    template<typename AuthMgr, typename AState>
    static void Render(AuthMgr& auth, AState updatingState, float t)
    {
        if (!s_init) {
            if (!auth.saved_key.empty())
                strncpy_s(s_key, auth.saved_key.c_str(), _TRUNCATE);
            s_init = true;
        }

        ImGuiIO& io = ImGui::GetIO();
        ImVec2      sc = io.DisplaySize;
        ImDrawList* bg = ImGui::GetBackgroundDrawList();

        // Background fills the whole window (== card size)
        DrawBG(bg, { 0, 0 }, sc, t);

        // Window IS the card — ox/oy are always 0
        float ox = 0.f;
        float oy = 0.f;

        DrawPanel(bg, { ox, oy }, { LOGIN_W, LOGIN_H });

        // title bar row (h=36)
        bg->AddRectFilled({ ox, oy }, { ox + LOGIN_W, oy + 36 }, IM_COL32(8, 8, 10, 180), 6.f);
        bg->AddLine({ ox, oy + 36 }, { ox + LOGIN_W, oy + 36 }, IM_COL32(214, 23, 28, 80), 1.f);
        bg->AddText({ ox + 14, oy + 10 }, cText, "AUTHENTICATION");
        {
            const char* badge = "SECURE";
            ImVec2 bsz = ImGui::CalcTextSize(badge);
            // leave 38px gap on right for close button
            float bx = ox + LOGIN_W - bsz.x - 48.f, by = oy + 10.f;
            bg->AddRectFilled({ bx - 4,by - 2 }, { bx + bsz.x + 8,by + bsz.y + 2 }, IM_COL32(128, 13, 18, 60), 3.f);
            bg->AddRect({ bx - 4,by - 2 }, { bx + bsz.x + 8,by + bsz.y + 2 }, IM_COL32(128, 13, 18, 140), 3.f);
            bg->AddText({ bx, by }, cDim, badge);
        }
        // Close button — foreground so it's always on top; coords match WndProc hit test
        {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            float cx = LOGIN_W - 34.f, cy = 8.f;
            fg->AddRectFilled({ cx,cy }, { cx + 24,cy + 24 }, IM_COL32(40, 8, 8, 240), 4.f);
            fg->AddRect({ cx,cy }, { cx + 24,cy + 24 }, IM_COL32(214, 23, 28, 200), 4.f);
            fg->AddLine({ cx + 6,cy + 6 }, { cx + 18,cy + 18 }, cAccent, 1.8f);
            fg->AddLine({ cx + 18,cy + 6 }, { cx + 6, cy + 18 }, cAccent, 1.8f);
        }

        // ImGui window covering the card
        ImGui::SetNextWindowPos({ ox, oy });
        ImGui::SetNextWindowSize({ LOGIN_W, LOGIN_H });
        ImGui::SetNextWindowBgAlpha(0.f);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, { 0.f, 0.f });
        ImGui::Begin("##login_card", nullptr,
            ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
            ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoScrollbar |
            ImGuiWindowFlags_NoScrollWithMouse |
            ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoNav);
        ImGui::PopStyleVar();

        ImDrawList* dl = ImGui::GetWindowDrawList();
        const float PAD = 16.f;
        const float IW = LOGIN_W - PAD * 2.f;   // 368

        // ── "LICENSE KEY" label  (y = oy+44) ─────────────────────────
        ImGui::SetCursorScreenPos({ ox + PAD, oy + 44.f });
        ImGui::PushStyleColor(ImGuiCol_Text, cDim);
        ImGui::TextUnformatted("LICENSE KEY");
        ImGui::PopStyleColor();

        // ── Input field  (y = oy+60, h=34) ───────────────────────────
        {
            ImVec2 fp = { ox + PAD, oy + 60.f };
            ImVec2 fe = { fp.x + IW, fp.y + 34.f };
            dl->AddRectFilled(fp, fe, IM_COL32(6, 6, 8, 255), 4.f);
            dl->AddRect(fp, fe, cBorder, 4.f);

            ImGui::SetCursorScreenPos({ fp.x + 10.f, fp.y + (34.f - ImGui::GetTextLineHeight()) * 0.5f });
            ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
            ImGui::PushStyleColor(ImGuiCol_Border, IM_COL32(0, 0, 0, 0));
            ImGui::SetNextItemWidth(IW - 20.f);
            ImGui::InputText("##key", s_key, sizeof(s_key), ImGuiInputTextFlags_Password);
            ImGui::PopStyleColor(4);

            if (ImGui::IsItemFocused())
                dl->AddRect(fp, fe, IM_COL32(214, 23, 28, 160), 4.f, 0, 1.5f);
            if (!ImGui::IsItemFocused() && s_key[0] == '\0')
                dl->AddText({ fp.x + 10.f, fp.y + (34.f - ImGui::GetTextLineHeight()) * 0.5f },
                    IM_COL32(100, 100, 108, 120), "Enter your license key...");
        }

        // ── Remember checkbox  (y = oy+104) ──────────────────────────
        {
            const float BS = 14.f;
            ImVec2 cp = { ox + PAD, oy + 104.f };
            ImGui::SetCursorScreenPos(cp);
            if (ImGui::InvisibleButton("##rem", { IW, BS + 4.f }))
                auth.remember_me = !auth.remember_me;
            bool hv = ImGui::IsItemHovered();
            dl->AddRectFilled(cp, { cp.x + BS, cp.y + BS }, IM_COL32(6, 6, 8, 255), 3.f);
            dl->AddRect(cp, { cp.x + BS, cp.y + BS },
                auth.remember_me ? cAccent : cBorder, 3.f, 0, 1.3f);
            if (auth.remember_me) {
                dl->AddLine({ cp.x + 3, cp.y + BS * 0.55f },
                    { cp.x + BS * 0.44f, cp.y + BS - 3.f }, cAccent, 1.8f);
                dl->AddLine({ cp.x + BS * 0.44f, cp.y + BS - 3.f },
                    { cp.x + BS - 2, cp.y + 3.5f }, cAccent, 1.8f);
            }
            dl->AddText({ cp.x + BS + 8.f, cp.y + 1.f }, hv ? cText : cDim, "Remember session");
        }

        // ── Error message  (y = oy+130, h=26) ────────────────────────
        // Only rendered when FAILED and message non-empty — sits above button
        using AS = decltype(auth.state);
        if (auth.state == AS::FAILED && !auth.error_msg.empty()) {
            ImVec2 ep = { ox + PAD, oy + 130.f };
            ImVec2 esz = ImGui::CalcTextSize(auth.error_msg.c_str());
            // clamp text width to card width
            dl->AddRectFilled({ ep.x - 4, ep.y - 3 },
                { ep.x + IW + 4, ep.y + esz.y + 4 },
                IM_COL32(255, 72, 72, 22), 3.f);
            dl->AddRect({ ep.x - 4, ep.y - 3 },
                { ep.x + IW + 4, ep.y + esz.y + 4 },
                IM_COL32(255, 72, 72, 80), 3.f);
            dl->AddText(ep, cErr, auth.error_msg.c_str());
        }

        // ── SIGN IN button  (pinned 16px from bottom = oy+248) ───────
        {
            const float BTN_H = 36.f;
            const float BTN_Y = oy + LOGIN_H - BTN_H - 16.f;   // oy+248
            bool  busy = (auth.state == AS::AUTHENTICATING);
            const char* lbl = busy ? "AUTHENTICATING..." : "SIGN  IN";

            ImVec2 bp = { ox + PAD, BTN_Y };
            ImVec2 be = { bp.x + IW, bp.y + BTN_H };

            if (!busy) {
                ImGui::SetCursorScreenPos(bp);
                if (ImGui::InvisibleButton("##signin", { IW, BTN_H }))
                    auth.attempt_login(s_key);
                bool hv = ImGui::IsItemHovered();
                bool hd = ImGui::IsItemActive();
                dl->AddRectFilled(bp, be,
                    hd ? cAccentD : (hv ? cAccent : IM_COL32(22, 22, 26, 255)), 4.f);
                dl->AddRect(bp, be, hv ? cAccent : IM_COL32(214, 23, 28, 80), 4.f, 0, 1.f);
                dl->AddLine({ bp.x + 6, bp.y + 1 }, { be.x - 6, bp.y + 1 },
                    IM_COL32(255, 255, 255, hv ? 14 : 5));
            }
            else {
                dl->AddRectFilled(bp, be, IM_COL32(20, 20, 24, 255), 4.f);
                dl->AddRect(bp, be, IM_COL32(55, 55, 60, 255), 4.f);
            }

            ImVec2 tsz = ImGui::CalcTextSize(lbl);
            dl->AddText(
                { bp.x + (IW - tsz.x) * 0.5f, bp.y + (BTN_H - tsz.y) * 0.5f },
                busy ? cDim : cText, lbl);
        }

        ImGui::End();
    }

    // ----------------------------------------------------------------
    //  Update progress card  (UPDATE_W=420, UPDATE_H=160)
    //
    //  Layout (all Y relative to window top = 0):
    //    0  – 38  : title bar  (h=38)
    //    38 – 39  : separator line
    //    50 – 63  : status text row  (font ~13px)
    //    63 – 75  : percent text row
    //    84 – 100 : progress bar  (h=16)
    //   108 – 122 : animated sub-label  (e.g. "Please wait...")
    //   160       : window bottom
    // ----------------------------------------------------------------
    template<typename AuthMgr>
    static void RenderUpdate(AuthMgr& auth, float t)
    {
        ImVec2      sc = ImGui::GetIO().DisplaySize;   // == UPDATE_W x UPDATE_H
        ImDrawList* bg = ImGui::GetBackgroundDrawList();

        DrawBG(bg, { 0.f, 0.f }, sc, t);

        const float ox = 0.f;
        const float oy = 0.f;
        const float PAD = 14.f;
        const float IW = UPDATE_W - PAD * 2.f;   // 392

        DrawPanel(bg, { ox, oy }, { UPDATE_W, UPDATE_H });

        // ── Title bar  (h=38) ─────────────────────────────────────────
        bg->AddRectFilled({ ox, oy }, { ox + UPDATE_W, oy + 38 }, IM_COL32(8, 8, 10, 180), 6.f);
        bg->AddLine({ ox, oy + 38 }, { ox + UPDATE_W, oy + 38 }, IM_COL32(214, 23, 28, 80), 1.f);
        bg->AddText({ ox + PAD, oy + 12 }, cText, "SYSTEM UPDATE");

        // "AUTO" badge — leave 42px gap from right edge for close button
        {
            const char* b = "AUTO";
            ImVec2 bsz = ImGui::CalcTextSize(b);
            float bx = ox + UPDATE_W - bsz.x - 50.f;
            float by = oy + 11.f;
            bg->AddRectFilled({ bx - 4,by - 2 }, { bx + bsz.x + 8,by + bsz.y + 2 }, IM_COL32(214, 23, 28, 40), 3.f);
            bg->AddRect({ bx - 4,by - 2 }, { bx + bsz.x + 8,by + bsz.y + 2 }, IM_COL32(214, 23, 28, 120), 3.f);
            bg->AddText({ bx, by }, cAccent, b);
        }

        // Close button on foreground — coords match WndProc hit test exactly
        {
            ImDrawList* fg = ImGui::GetForegroundDrawList();
            float cx = UPDATE_W - 34.f, cy = 8.f;
            fg->AddRectFilled({ cx,cy }, { cx + 24,cy + 24 }, IM_COL32(40, 8, 8, 240), 4.f);
            fg->AddRect({ cx,cy }, { cx + 24,cy + 24 }, IM_COL32(214, 23, 28, 200), 4.f);
            fg->AddLine({ cx + 6, cy + 6 }, { cx + 18,cy + 18 }, cAccent, 1.8f);
            fg->AddLine({ cx + 18,cy + 6 }, { cx + 6, cy + 18 }, cAccent, 1.8f);
        }

        // ── Status text  (y=50) ───────────────────────────────────────
        bg->AddText({ ox + PAD, oy + 50.f }, cDim, auth.update_status.c_str());

        // ── Percent  (y=50, right-aligned) ───────────────────────────
        char pct[12]; snprintf(pct, sizeof(pct), "%d%%", (int)(auth.update_pct * 100.f));
        ImVec2 psz = ImGui::CalcTextSize(pct);
        bg->AddText({ ox + UPDATE_W - PAD - psz.x, oy + 50.f }, cAccent, pct);

        // ── Progress bar  (y=72, h=16) ───────────────────────────────
        const float BAR_X = ox + PAD;
        const float BAR_W = IW;
        const float BAR_Y = oy + 72.f;
        const float BAR_H = 16.f;

        // track
        bg->AddRectFilled({ BAR_X, BAR_Y }, { BAR_X + BAR_W, BAR_Y + BAR_H },
            IM_COL32(6, 6, 8, 255), 4.f);
        bg->AddRect({ BAR_X, BAR_Y }, { BAR_X + BAR_W, BAR_Y + BAR_H }, cBorder, 4.f);

        // fill
        if (auth.update_pct > 0.001f) {
            float f = auth.update_pct > 1.f ? 1.f : auth.update_pct;
            // dark red fill
            bg->AddRectFilled({ BAR_X, BAR_Y }, { BAR_X + BAR_W * f, BAR_Y + BAR_H }, cAccentD, 4.f);
            // bright red overlay glow
            bg->AddRectFilled({ BAR_X, BAR_Y }, { BAR_X + BAR_W * f, BAR_Y + BAR_H },
                IM_COL32(214, 23, 28, 45), 4.f);
            // leading edge pulse
            float pulse = 0.7f + 0.3f * sinf(t * 8.f);
            bg->AddLine({ BAR_X + BAR_W * f, BAR_Y + 3 },
                { BAR_X + BAR_W * f, BAR_Y + BAR_H - 3 },
                IM_COL32(214, 23, 28, (int)(255 * pulse)), 2.f);
        }

        // ── Sub-label  (y=100) — animated dots ───────────────────────
        int dots = (int)(t * 2.f) % 4;
        char sub[32]; snprintf(sub, sizeof(sub), "Please wait%.*s", dots, "...");
        bg->AddText({ ox + PAD, oy + 100.f }, IM_COL32(60, 60, 66, 255), sub);
    }

} // namespace LoginUI