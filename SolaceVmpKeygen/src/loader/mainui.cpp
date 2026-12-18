// ---------------------------------------------------------------------------
// MainUi - Solace's main window.
//
// Hosts the VMProtect keygen: a 3-tab (File / Registry / Text) interface that
// drives the official VMProtect KeyGen API (KeyGenAPI.h -> KeyGen64.dll) and
// produces RSA-3072 serials bound to HWID + expiry date + customer name.
// (WinLicense SDK calls and WinlicenseSDK64.dll were removed.)
//
// The UI is built entirely from Solace's own native elements (rounded_panel,
// draw_border, draw_text, the input_draw form control, chrome::close_button
// and the theme palette) so it matches the rest of the app. The Generate
// action uses the native stateful_button (with success / error animation);
// secondary actions (Get HWID, Copy) are compact auto-sized pills; and the
// expiry is chosen from a themed calendar popup that opens on click.
//
// Layout is fluid: every coordinate is derived from the card rect through
// px() and fractions of the content width, so it stays correct at any DPI
// scale or window size -- nothing here assumes a fixed geometry.
//
// Entry point: solace::main_ui::render(), called once per frame by app.cpp
// after ImGui::NewFrame().
// ---------------------------------------------------------------------------

#define _CRT_SECURE_NO_WARNINGS

#include "loader/mainui.h"

#include "loader/app_config.h"
#include "loader/chrome.h"
#include "ui/controls/form_controls.h"
#include "ui/foundation/icons.h"
#include "ui/foundation/primitives.h"
#include "ui/foundation/rounded_panel.h"
#include "ui/foundation/runtime.h"
#include "ui/foundation/theme.h"

#include "imgui.h"
#include "imgui_internal.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <string>
#include <vector>
#include <windows.h>

#include "KeyGenAPI.h"

#ifdef _M_X64
#pragma comment(lib, "KeyGen64.lib")
#else
#pragma comment(lib, "KeyGen32.lib")
#endif

namespace solace::main_ui
{
namespace
{

// ================================================================
//  VMProtect key material (same RSA-3072 pair as the protected app)
// ================================================================
static VMProtectAlgorithms g_Algorithm = ALGORITHM_RSA;
static size_t g_nBits = 3072;

byte g_vPrivate[384] = {
197, 184, 161, 215, 247, 143,  85, 144, 223,  77, 230,  84,  56, 120,  60, 115,
113, 162, 147, 104,  12, 221, 161, 121,  58,  44,  39,  68,  59, 178, 217,  91,
175,  94,  76, 220, 179, 229, 165, 177, 129, 155,  39,   4, 100, 171,  88,  38,
204, 189,  18,  83,  52, 203, 142,  31,  65, 242, 110,  20, 168, 128,  30, 181,
155, 221,  88, 211, 144, 112, 165, 226,  88,   0, 125,  65,  70, 236, 200, 244,
175,  55, 157,  59,  28,  39,  42, 188,  97,  88,  82, 159, 106, 216, 103, 119,
 78, 131,  36, 218,  94, 152, 110,  97,  33,  50, 148, 154,  68,  54, 126, 101,
 56, 170,  57, 184, 222, 168,  23, 213,  45,  53,  56, 210, 241, 236, 167, 220,
129, 240, 190,  33,  86, 145, 159,  54,  88, 240,  76, 117, 111, 251,  72, 253,
124, 167, 109, 148, 163,  77,  55,  70, 191,  62,  21,  50, 205,  92, 168, 116,
222, 144,  80, 247,  32, 115,  49, 230,  56, 127, 165,  61, 229,  71,  27, 173,
 11, 165, 120,  54, 182, 134,  65,   1, 180, 244, 123, 151, 223, 175,  53,  18,
 98,  12,  42, 162,  42, 112, 255, 185, 155, 225, 118,  65, 169, 210,  39, 244,
230, 197, 179,  91,  77,  16,   6,  85,  36, 171,  18, 210, 120, 118,  13, 176,
172, 208, 243,  61, 106, 201,   7,  91,  27, 127,  11, 108,  65, 168,  25, 159,
 12, 242, 244,  40, 235, 204, 188, 142, 108, 184, 101, 171, 157, 147,  89, 187,
255, 158, 126,  16,  35, 239,  98, 212, 225, 211,   7,  54, 186,  12, 129, 195,
 47,  75,  73,  74, 101, 145, 162,  55, 139,  43, 176, 217,  21, 248, 115, 218,
 16,  82, 137,  69, 154, 165, 155,  74,  87,  58,  54, 114, 169,  84, 163,  75,
  8, 201, 188, 200,  37, 251, 164, 199, 146,  53,  17, 215, 216, 114,  67,  42,
 43, 231, 131,   9,   3,  84, 165, 120, 163,   9, 238,  27, 142, 183, 124, 139,
223, 193, 196, 244,  49, 233,  98, 188, 170, 192,  32, 158, 161,  79, 134,  69,
167, 229,  54, 136,  65,  27,  63,  23, 136,  37, 191, 111, 214, 197, 186, 133,
218, 217, 191, 184,  18,   4, 224, 166, 250, 160,  38,  20,  62,  58,  27, 213
};

byte g_vModulus[384] = {
216,  49, 209,  29,  37, 231,  74, 187, 180,  39, 252,  37, 223,  22, 165,  50,
190, 244, 104, 132, 139,  36, 234, 193,  51,  34, 199,  16,  28,  82, 133, 237,
178, 107,  50, 198, 132, 143, 154,  87, 205, 167, 140,  15, 218, 105, 169, 202,
172, 152, 191, 220, 126, 147,  21, 213,  84, 220, 183,  84, 188, 228,   6,  92,
228,  54,  50,   0, 130, 104,  95,   9, 144,   7, 243,  32,  49,  67, 131, 122,
  1, 148, 227, 213, 184, 181,   6,  19, 111,  32,  35, 233,  37, 166,  65, 130,
122, 180,  28, 155,  40, 247, 208, 253, 101, 165, 220,  91,  73,  90,  10, 241,
  4,  93, 245,  92, 104, 113,  58, 245, 202, 200, 124, 236,  96, 147, 219, 153,
  1,  46,  14,  94,  85, 236,  46,  80, 244, 191, 142, 254,  36, 216, 149, 240,
 19,  92,  91,  41, 234, 164, 196,  51,  15,  63,  77, 251, 112, 216, 133,  94,
115, 203, 197,  53, 161,  94, 167, 139, 213, 189, 155, 173,  95,  93, 196, 198,
225,   6,   6, 167, 189, 100,  41,  40,  26,   7, 122,  19,  70, 226, 102,  96,
 91,  38, 146,  72, 253, 244, 229, 124, 204,  65, 136, 158,  88, 145, 207, 110,
 87, 212, 116, 201,   7,  45, 134, 159,  37,  14,   7, 212, 222,  84, 146,  97,
148,  88,  15,  24,  54, 195,  15,  73,  72, 238,  39, 111,  47, 242,   6,  32,
104, 251, 227, 233, 147, 208,  86,  24,  14, 109, 156, 105,  39,  67,  11, 236,
 72, 169, 255,  27,  97, 104, 114,  24,  86, 235, 158, 163, 224, 160,  96,  34,
190, 110,  17, 215,  85,   1,   4, 123,  27, 243, 128, 225, 133, 226,  12, 182,
 76, 252, 145,  96, 189,  12, 198, 171, 115,  14,  46, 143,  43, 193,  43, 136,
196,  74,  93,  13,  69, 189, 243, 232, 146,  50,  68, 252, 202, 217,  35, 108,
236, 210, 189,  76, 210,  12,  77,  36, 175, 169,   9,  37, 138,   7, 101, 246,
152, 136,  48, 103,  45, 179, 139,  81,  23, 237, 187, 190, 137,   7,  81, 129,
 51, 145, 176,  45, 228, 156, 208, 203,  38,  70, 181, 183, 230, 177, 221,  11,
 49, 174, 101,  43, 221,  60, 169, 112, 163, 177,   3,  81,  88, 231, 124, 233
};

byte g_vProductCode[8] = { 189, 171, 187, 166, 34, 141, 183, 100 };

// ================================================================
//  Persistent keygen state
// ================================================================
struct keygen_state
{
    int tab = 0; // 0 File, 1 Registry, 2 Text

    char name[256] = "";
    char hwid[256] = "";
    char executions[16] = "0"; // optional VMProtect running-time limit, minutes

    // Expiry is chosen from the calendar popup, not typed, so it lives as a
    // calendar date (cal_month is 0-based; January = 0).
    int cal_year = 2027;
    int cal_month = 6;
    int cal_day = 16;

    char dat_file[256] = "license.lic";
    char reg_path[256] = "HKEY_CURRENT_USER\\Software\\VMPResearch\\Test";
    char reg_value[256] = "License";
    char reg_file[256] = "license.reg";

    char text_key[4000] = "";

    // Last outcome shown inline under the Generate button. msg_time is seconds
    // since it was set (large = stale); it also drives the button animation.
    char msg[256] = "";
    bool msg_success = false;
    float msg_time = 1e6f;

    // Animated chrome for the native form controls. The left column is shared
    // across every tab; the right column owns one set per tab-specific field.
    input_state name_in, hwid_in, exec_in;
    input_state file_in, reg_path_in, reg_value_in, reg_file_in;

    stateful_button_state generate_btn;
};

keygen_state& state()
{
    static keygen_state instance;
    return instance;
}

// ================================================================
//  Helpers: messages, clipboard, HWID, VMProtect serial generation
// ================================================================
void show_message(const char* text, bool success)
{
    keygen_state& s = state();
    strncpy_s(s.msg, text, 255);
    s.msg_success = success;
    s.msg_time = 0.f;
}

void copy_to_clipboard(const char* text)
{
    if (!text[0]) return;
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    HGLOBAL hData = GlobalAlloc(GMEM_MOVEABLE, strlen(text) + 1);
    if (hData)
    {
        char* pchData = static_cast<char*>(GlobalLock(hData));
        if (pchData)
        {
            strcpy_s(pchData, strlen(text) + 1, text);
            GlobalUnlock(hData);
            SetClipboardData(CF_TEXT, hData);
        }
    }
    CloseClipboard();
}

// The keygen does not read local hardware (that would need VMProtectSDK64.dll).
// The customer's HWID always comes from the protected HwidFetcher / Data folder.
void fetch_hwid()
{
    show_message("Paste the customer's HWID from HwidFetcher into the HWID field.", false);
}

// Shared precondition for every generate handler. The expiry comes from the
// calendar picker, so it is always a valid date -- only name/HWID need checking.
bool validate_input(const keygen_state& s)
{
    if (!s.name[0] || !s.hwid[0]) { show_message("Name and HWID are required.", false); return false; }
    return true;
}

// Builds a SYSTEMTIME from the calendar selection (1-based month for Win32).
SYSTEMTIME expiry_from_calendar(const keygen_state& s)
{
    SYSTEMTIME st{};
    st.wYear = (WORD)s.cal_year;
    st.wMonth = (WORD)(s.cal_month + 1);
    st.wDay = (WORD)s.cal_day;
    return st;
}

std::string one_line(const std::string& in)
{
    std::string out;
    out.reserve(in.size());
    for (char c : in)
        if (c != '\r' && c != '\n' && c != ' ' && c != '\t') out.push_back(c);
    return out;
}

// Signs HWID + expiry + customer name with the VMProtect key pair.
bool make_serial(const keygen_state& s, std::string& out, std::string& error)
{
    VMProtectProductInfo productInfo = { 0 };
    productInfo.algorithm = g_Algorithm;
    productInfo.nBits = g_nBits;
    productInfo.pPrivate = g_vPrivate;
    productInfo.nPrivateSize = sizeof(g_vPrivate);
    productInfo.pModulus = g_vModulus;
    productInfo.nModulusSize = sizeof(g_vModulus);
    productInfo.pProductCode = g_vProductCode;
    productInfo.nProductCodeSize = sizeof(g_vProductCode);

    std::wstring wname(s.name, s.name + strlen(s.name));

    SYSTEMTIME st = expiry_from_calendar(s);

    VMProtectSerialNumberInfo serialInfo = { 0 };
    serialInfo.flags = HAS_HARDWARE_ID | HAS_EXP_DATE | HAS_USER_NAME;
    serialInfo.pHardwareID = const_cast<char*>(s.hwid);
    serialInfo.pUserName = const_cast<wchar_t*>(wname.c_str());
    serialInfo.dwExpDate = MAKEDATE(st.wYear, st.wMonth, st.wDay);

    const int minutes = atoi(s.executions);
    if (minutes > 0)
    {
        serialInfo.flags |= HAS_TIME_LIMIT;
        serialInfo.nRunningTimeLimit = (BYTE)(minutes > 255 ? 255 : minutes);
    }

    char* serial = nullptr;
    VMProtectErrors err = VMProtectGenerateSerialNumber(&productInfo, &serialInfo, &serial);
    if (err != ALL_RIGHT)
    {
        switch (err)
        {
        case HWID_HAS_BAD_SIZE:         error = "HWID has a bad size."; break;
        case HWID_IS_TOO_LONG:          error = "HWID is too long."; break;
        case BAD_PRIVATE_EXPONENT:      error = "Bad private exponent (key mismatch)."; break;
        case BAD_MODULUS:               error = "Bad modulus (key mismatch)."; break;
        case PRODUCT_CODE_HAS_BAD_SIZE: error = "Product code has a bad size."; break;
        case USER_NAME_IS_TOO_LONG:     error = "User name is too long."; break;
        default:                        error = "VMProtect refused to generate the serial."; break;
        }
        return false;
    }

    out = one_line(serial);
    VMProtectFreeSerialNumberMemory(serial);
    return true;
}

bool write_text_file(const char* path, const std::string& data)
{
    std::ofstream f(path, std::ios::binary);
    if (!f) return false;
    f.write(data.data(), (std::streamsize)data.size());
    return f.good();
}

// Converts HKCU/HKLM/... shorthand to the long form used by .reg files.
std::string normalize_reg_path(const char* path)
{
    std::string p(path);
    while (!p.empty() && (p.front() == ' ' || p.front() == '\t')) p.erase(p.begin());
    while (!p.empty() && (p.back() == ' ' || p.back() == '\t')) p.pop_back();

    struct { const char* short_name; const char* long_name; } k_roots[] = {
        { "HKCU", "HKEY_CURRENT_USER" }, { "HKLM", "HKEY_LOCAL_MACHINE" },
        { "HKCR", "HKEY_CLASSES_ROOT" }, { "HKU", "HKEY_USERS" } };
    for (auto& r : k_roots)
    {
        const size_t n = strlen(r.short_name);
        if (_strnicmp(p.c_str(), r.short_name, n) == 0 && (p.size() == n || p[n] == '\\'))
        {
            p = std::string(r.long_name) + p.substr(n);
            break;
        }
    }
    return p;
}

std::string make_reg_file(const keygen_state& s, const std::string& serial, std::string& error)
{
    std::string path = normalize_reg_path(s.reg_path);
    if (path.rfind("HKEY_", 0) != 0)
    {
        error = "Registry path must start with HKEY_ (or HKCU/HKLM).";
        return {};
    }
    if (!s.reg_value[0])
    {
        error = "Registry value name is required.";
        return {};
    }
    std::string reg =
        "Windows Registry Editor Version 5.00\r\n\r\n"
        "[" + path + "]\r\n"
        "\"" + std::string(s.reg_value) + "\"=\"" + serial + "\"\r\n";
    return reg;
}

// ================================================================
//  Generate handlers -- one per tab.
// ================================================================
void generate_file_key()
{
    keygen_state& s = state();
    if (!validate_input(s)) return;

    std::string serial, error;
    if (!make_serial(s, serial, error)) { show_message(error.c_str(), false); return; }

    if (write_text_file(s.dat_file, serial))
        show_message("VMProtect license file written.", true);
    else
        show_message("Could not write the output file.", false);
}

void generate_reg_key()
{
    keygen_state& s = state();
    if (!validate_input(s)) return;

    std::string serial, error;
    if (!make_serial(s, serial, error)) { show_message(error.c_str(), false); return; }

    const std::string reg = make_reg_file(s, serial, error);
    if (reg.empty()) { show_message(error.c_str(), false); return; }

    if (write_text_file(s.reg_file, reg))
        show_message("VMProtect registry file written.", true);
    else
        show_message("Could not write the output file.", false);
}

void generate_text_key()
{
    keygen_state& s = state();
    if (!validate_input(s)) return;

    std::string serial, error;
    if (!make_serial(s, serial, error)) { show_message(error.c_str(), false); return; }

    strncpy_s(s.text_key, sizeof(s.text_key) - 1, serial.c_str(), _TRUNCATE);
    show_message("VMProtect serial generated.", true);
}

// ================================================================
//  Small native widgets composed from the Solace primitives
// ================================================================

// Builds an input_desc for a plain labelled text field.
input_desc field(const char* label, const char* placeholder, char* buf, int buf_size,
                 icon_id icon = icon_none)
{
    input_desc d;
    d.label = label;
    d.placeholder = placeholder;
    d.buf = buf;
    d.buf_size = buf_size;
    d.left = icon;
    return d;
}

// A muted section header with a hairline running to the right edge.
void section_label(ImDrawList* dl, const char* text, float x, float y, float w)
{
    ImFont* f = font_medium(text_xs);
    draw_text(dl, f, ImVec2(x, y + line_top(f, px(leading_xs))), c_muted_foreground, text);
    const float tw = text_width(f, text);
    const float line_y = y + px(leading_xs) * 0.5f;
    dl->AddLine(ImVec2(x + tw + px(sp_2), line_y), ImVec2(x + w, line_y), c_border, px(1.f));
}

// One segment of the tab strip. Active segment takes the primary fill (light
// pill, dark text); the rest sit on the background with a hairline border.
bool tab_button(ImDrawList* dl, int idx, const char* label, const ImVec2& pos, float w, float h)
{
    keygen_state& s = state();
    char id[32];
    snprintf(id, sizeof(id), "##tab%d", idx);

    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, h));
    if (clicked) s.tab = idx;

    const bool active = (s.tab == idx);
    const bool hover = ImGui::IsItemHovered();

    const ImU32 fill = active ? c_primary : c_card;
    const ImU32 fg = active ? c_primary_foreground : c_foreground;
    const ImVec2 br(pos.x + w, pos.y + h);

    rounded_panel::draw(dl, pos, br, fill, px(rounded_md));
    if (!active)
        draw_border(dl, ImRect(pos, br), px(rounded_md), px(1.f),
                    hover ? c_border_strong : c_border, fill);

    ImFont* f = font_medium(text_sm);
    const float tw = text_width(f, label);
    draw_text(dl, f, ImVec2(pos.x + (w - tw) * 0.5f, pos.y + line_top(f, h)), fg, label);
    return clicked;
}

button_state generate_status(const keygen_state& s)
{
    if (s.msg_time < 1.5f) return s.msg_success ? btn_success : btn_error;
    return btn_idle;
}

const char* generate_label(const keygen_state& s)
{
    switch (s.tab)
    {
    case 0: return "Generate license file";
    case 1: return "Generate registry file";
    case 2: return "Generate text serial";
    default: return "Generate";
    }
}

// Width of a pill large enough to fit `label` with consistent padding.
float pill_width(const char* label)
{
    return text_width(font_medium(text_sm), label) + px(sp_5) * 2.f;
}

// A compact, fully-rounded text button sized to its label, for secondary
// actions. Subtle chip on the background; the border lifts on hover.
bool pill_button(ImDrawList* dl, const char* id, const char* label, const ImVec2& pos,
                 float height, bool disabled)
{
    const float w = pill_width(label);
    const ImVec2 br(pos.x + w, pos.y + height);

    ImGui::SetCursorScreenPos(pos);
    const bool clicked = ImGui::InvisibleButton(id, ImVec2(w, height)) && !disabled;
    const bool hover = ImGui::IsItemHovered() && !disabled;

    const ImU32 fill = hover ? mo::mix(c_card, c_foreground, 0.08f) : c_card;
    rounded_panel::draw(dl, pos, br, fill, height * 0.5f);
    draw_border(dl, ImRect(pos, br), height * 0.5f, px(1.f),
                hover ? c_border_strong : c_border, fill);

    const ImU32 fg = disabled ? c_muted_foreground : c_foreground;
    draw_text(dl, font_medium(text_sm),
              ImVec2(pos.x + px(sp_5), pos.y + line_top(font_medium(text_sm), height)), fg, label);
    return clicked;
}

// ================================================================
//  Calendar popup
// ================================================================
static const char* const k_months_short[] = {
    "Jan", "Feb", "Mar", "Apr", "May", "Jun",
    "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
static const char* const k_months_long[] = {
    "January", "February", "March", "April", "May", "June",
    "July", "August", "September", "October", "November", "December"};
static const char* const k_weekdays[] = {"Su", "Mo", "Tu", "We", "Th", "Fr", "Sa"};

// A small chevron drawn with two line segments (left or right).
void draw_arrow(ImDrawList* dl, const ImVec2& pos, float w, float h, bool hover, bool left)
{
    const float cx = pos.x + w * 0.5f;
    const float cy = pos.y + h * 0.5f;
    const float s = px(sp_2);
    const ImU32 col = hover ? c_foreground : c_muted_foreground;
    const float x0 = left ? cx + s * 0.35f : cx - s * 0.35f;
    const float x1 = left ? cx - s * 0.35f : cx + s * 0.35f;
    dl->AddLine(ImVec2(x0, cy - s), ImVec2(x1, cy), col, px(1.5f));
    dl->AddLine(ImVec2(x1, cy), ImVec2(x0, cy + s), col, px(1.5f));
}

// Renders the month grid inside the popup window whose rect is `area`. Each
// day is an InvisibleButton skinned with the theme; the selected day takes the
// primary fill, hovered days get a subtle pill.
void render_calendar(ImDrawList* dl, const ImRect& area)
{
    keygen_state& s = state();
    const float pad = px(sp_3);
    const float inner_w = area.GetWidth() - pad * 2.f;
    const float cell_w = inner_w / 7.f;
    const float cell_h = cell_w; // square day cells

    const float header_h = px(sp_6);
    float y = area.Min.y + pad;

    // Prev / month-year / next header.
    ImGui::SetCursorScreenPos(ImVec2(area.Min.x + pad, y));
    if (ImGui::InvisibleButton("##cal_prev", ImVec2(header_h, header_h)))
    {
        if (s.cal_month == 0) { s.cal_month = 11; --s.cal_year; }
        else --s.cal_month;
    }
    draw_arrow(dl, ImVec2(area.Min.x + pad, y), header_h, header_h, ImGui::IsItemHovered(), true);

    ImFont* hf = font_semibold(text_sm);
    char hdr[32];
    snprintf(hdr, sizeof(hdr), "%s %d", k_months_long[s.cal_month], s.cal_year);
    const float hw = text_width(hf, hdr);
    draw_text(dl, hf, ImVec2(area.Min.x + (area.GetWidth() - hw) * 0.5f,
                             y + line_top(hf, header_h)), c_foreground, hdr);

    ImGui::SetCursorScreenPos(ImVec2(area.Max.x - pad - header_h, y));
    if (ImGui::InvisibleButton("##cal_next", ImVec2(header_h, header_h)))
    {
        if (s.cal_month == 11) { s.cal_month = 0; ++s.cal_year; }
        else ++s.cal_month;
    }
    draw_arrow(dl, ImVec2(area.Max.x - pad - header_h, y), header_h, header_h,
               ImGui::IsItemHovered(), false);
    y += header_h + px(sp_2);

    dl->AddLine(ImVec2(area.Min.x + pad, y), ImVec2(area.Max.x - pad, y), c_border, px(1.f));
    y += px(sp_2);

    // Weekday row.
    ImFont* wf = font_medium(text_xs);
    for (int i = 0; i < 7; i++)
    {
        const float ww = text_width(wf, k_weekdays[i]);
        draw_text(dl, wf, ImVec2(area.Min.x + pad + cell_w * (float)i + (cell_w - ww) * 0.5f,
                                 y + line_top(wf, cell_h)), c_muted_foreground, k_weekdays[i]);
    }
    y += cell_h + px(sp_1);

    // First weekday of the month + day count.
    std::tm tm{};
    tm.tm_year = s.cal_year - 1900;
    tm.tm_mon = s.cal_month;
    tm.tm_mday = 1;
    std::mktime(&tm);
    const int first_day = tm.tm_wday; // 0 = Sunday
    int days_in_month = 31;
    if (s.cal_month == 3 || s.cal_month == 5 || s.cal_month == 8 || s.cal_month == 10)
        days_in_month = 30;
    else if (s.cal_month == 1)
        days_in_month = ((s.cal_year % 4 == 0 && s.cal_year % 100 != 0) || (s.cal_year % 400 == 0)) ? 29 : 28;

    ImFont* df = font_regular(text_sm);
    int day = 1;
    for (int row = 0; row < 6; row++)
    {
        for (int col = 0; col < 7; col++)
        {
            const int idx = row * 7 + col;
            const ImVec2 cell(area.Min.x + pad + cell_w * (float)col, y + cell_h * (float)row);
            if (idx < first_day || day > days_in_month)
                continue;

            const bool selected = (s.cal_day == day);
            char ds[8];
            snprintf(ds, sizeof(ds), "%d", day);

            ImGui::SetCursorScreenPos(cell);
            char bid[16];
            snprintf(bid, sizeof(bid), "##day%d", day);
            if (ImGui::InvisibleButton(bid, ImVec2(cell_w, cell_h)))
            {
                s.cal_day = day;
                ImGui::CloseCurrentPopup();
            }
            const bool hover = ImGui::IsItemHovered();

            const ImVec2 cbr(cell.x + cell_w, cell.y + cell_h);
            if (selected)
                rounded_panel::draw(dl, cell, cbr, c_primary, cell_h * 0.5f);
            else if (hover)
                rounded_panel::draw(dl, cell, cbr, mo::mix(c_card, c_foreground, 0.08f), cell_h * 0.5f);

            const float dw = text_width(df, ds);
            draw_text(dl, df, ImVec2(cell.x + (cell_w - dw) * 0.5f, cell.y + line_top(df, cell_h)),
                      selected ? c_primary_foreground : c_foreground, ds);
            ++day;
        }
    }
}

// The date field: a read-only, input-styled box showing the formatted expiry.
// Clicking it opens the themed calendar popup, opening upward from the field.
void date_field(ImDrawList* dl, const ImVec2& pos, float w)
{
    keygen_state& s = state();

    // Label, mirroring input_draw's layout so the field lines up with its row.
    ImFont* lf = font_medium(text_sm);
    draw_text(dl, lf, ImVec2(pos.x + px(sp_1), pos.y + line_top(lf, px(leading_sm))),
              c_foreground, "Expiry");

    const float field_top = pos.y + px(leading_sm + sp_1_5);
    const float box_h = px(sp_11);
    const ImRect box(ImVec2(pos.x, field_top), ImVec2(pos.x + w, field_top + box_h));

    ImGui::SetCursorScreenPos(box.Min);
    const bool clicked = ImGui::InvisibleButton("##expirydate", ImVec2(w, box_h));
    const bool hover = ImGui::IsItemHovered();

    rounded_panel::draw(dl, box.Min, box.Max, c_card, px(rounded_md));
    draw_border(dl, box, px(rounded_md), px(1.f), hover ? c_border_strong : c_border, c_card);

    char buf[32];
    snprintf(buf, sizeof(buf), "%s %d, %d", k_months_short[s.cal_month], s.cal_day, s.cal_year);
    ImFont* vf = font_regular(text_sm);
    draw_text(dl, vf, ImVec2(box.Min.x + px(sp_3), box.Min.y + line_top(vf, box_h)), c_foreground, buf);

    // Chevron on the right hints at the dropdown.
    icons::draw(icons::id::chevron_down, dl,
                ImVec2(box.Max.x - px(sp_3) - px(sp_4), box.Min.y + (box_h - px(sp_4)) * 0.5f),
                px(sp_4), c_muted_foreground);

    if (clicked)
        ImGui::OpenPopup("##cal");

    // Calendar popup: a transparent ImGui window carrying a themed card. It
    // opens upward from the field so it never runs off the bottom of the card.
    const ImVec2 pop_size(px(290.f), px(320.f));
    ImGui::SetNextWindowPos(ImVec2(box.Min.x + w * 0.5f, box.Min.y - px(sp_1)),
                            ImGuiCond_Appearing, ImVec2(0.5f, 1.f));
    ImGui::SetNextWindowSize(pop_size);
    ImGui::PushStyleColor(ImGuiCol_WindowBg, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleColor(ImGuiCol_Border, ImVec4(0.f, 0.f, 0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.f);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0.f, 0.f));
    ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.f);
    if (ImGui::BeginPopup("##cal",
                          ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize |
                              ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                              ImGuiWindowFlags_NoScrollbar))
    {
        ImGuiWindow* pw = ImGui::GetCurrentWindow();
        ImDrawList* pdl = pw->DrawList;
        const ImRect prect(pw->Pos, pw->Pos + pw->Size);
        rounded_panel::draw(pdl, prect.Min, prect.Max, c_card, px(rounded_md));
        draw_border(pdl, prect, px(rounded_md), px(1.f), c_border_strong, c_card);
        render_calendar(pdl, prect);
        ImGui::EndPopup();
    }
    ImGui::PopStyleVar(3);
    ImGui::PopStyleColor(2);
}

// ================================================================
//  render_keygen -- builds one frame from the card rect.
// ================================================================
void render_keygen(float dt)
{
    keygen_state& s = state();
    s.msg_time += dt;

    // The window size comes from app_config.h; the layout below adapts to
    // whatever this resolves to, so DPI scaling or a config tweak never breaks it.
    const float win_w = px(config::main_window_width);
    const float win_h = px(config::main_window_height);
    ui_runtime::host_size = ImVec2(win_w, win_h);

    ImGui::SetNextWindowSize(ImVec2(win_w, win_h));
    ImGui::SetNextWindowPos(ImVec2(0.f, 0.f));
    ImGui::Begin("##main_ui", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar |
                     ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoBringToFrontOnFocus |
                     ImGuiWindowFlags_NoFocusOnAppearing | ImGuiWindowFlags_NoSavedSettings);
    {
        ui_runtime::apply_style();

        ImGuiWindow* window = ImGui::GetCurrentWindow();
        ImDrawList* dl = window->DrawList;
        const ImRect card(window->Pos, window->Pos + window->Size);

        // The frameless window's card -- same shell as the licence screen.
        rounded_panel::draw(dl, card.Min, card.Max, c_background, px(config::window_rounding));
        draw_border(dl, card, px(config::window_rounding), px(1.f), c_border, c_background);

        if (chrome::close_button(dl, card, ui_runtime::scale, 1.f))
        {
            HWND host = static_cast<HWND>(ImGui::GetMainViewport()->PlatformHandleRaw);
            if (host) ::PostMessageW(host, WM_CLOSE, 0, 0);
        }

        // --- responsive geometry, all derived from the card rect ------------
        const float pad = px(sp_4);
        const float content_w = card.GetWidth() - pad * 2.f;
        const float x = card.Min.x + pad;
        float y = card.Min.y + px(sp_5);

        // Header.
        ImFont* title = font_semibold(text_xl);
        draw_text(dl, title, ImVec2(x, y + line_top(title, px(leading_xl))), c_foreground,
                  "VMProtect Keygen");
        y += px(leading_xl) + px(sp_1);

        ImFont* sub = font_regular(text_xs);
        draw_text(dl, sub, ImVec2(x, y + line_top(sub, px(leading_xs))), c_muted_foreground,
                  "File, Registry and Text serial generation (RSA-3072).");
        y += px(leading_xs) + px(sp_3);

        // Tab strip: three equal segments across the full content width.
        const float tab_gap = px(sp_2);
        const float tab_w = (content_w - tab_gap * 2.f) / 3.f;
        const float tab_h = px(sp_10);
        static const char* k_tabs[3] = { "File", "Registry", "Text" };
        for (int i = 0; i < 3; i++)
            tab_button(dl, i, k_tabs[i], ImVec2(x + (tab_w + tab_gap) * (float)i, y), tab_w, tab_h);
        y += tab_h + px(sp_4);

        // Two columns share the area between the tabs and the bottom row.
        const float col_gap = px(sp_4);
        const float col_w = (content_w - col_gap) * 0.5f;
        const float lx = x;
        const float rx = x + col_w + col_gap;

        // Bottom row: a centred Generate CTA with the status line beneath it.
        const float btn_h = px(sp_12);
        const float btn_y = card.Max.y - pad - px(leading_xs) - px(sp_2) - btn_h;
        const float msg_y = btn_y + btn_h + px(sp_2);

        // Secondary pill height (Get HWID / Copy).
        const float pill_h = px(36.f);

        // --- advance animated chrome for the visible native controls --------
        // Left column is shared across tabs, so it always updates.
        input_update(s.name_in, field("Name", "Customer / licence name", s.name, IM_ARRAYSIZE(s.name), icon_user), dt);
        input_update(s.hwid_in, field("HWID", "Hardware identifier", s.hwid, IM_ARRAYSIZE(s.hwid)), dt);
        input_update(s.exec_in, field("Trial minutes", "0 = unlimited", s.executions, IM_ARRAYSIZE(s.executions)), dt);

        if (s.tab == 0)
            input_update(s.file_in, field("Output file", "license.lic", s.dat_file, IM_ARRAYSIZE(s.dat_file)), dt);
        else if (s.tab == 1)
        {
            input_update(s.reg_path_in, field("Registry path", "HKEY_LOCAL_MACHINE\\...", s.reg_path, IM_ARRAYSIZE(s.reg_path)), dt);
            input_update(s.reg_value_in, field("Value name", "license", s.reg_value, IM_ARRAYSIZE(s.reg_value)), dt);
            input_update(s.reg_file_in, field("Output file", "license.reg", s.reg_file, IM_ARRAYSIZE(s.reg_file)), dt);
        }

        stateful_button_update(s.generate_btn, generate_status(s), generate_label(s), dt);

        // --- left column: license info (shared by all tabs) -----------------
        float ly = y;
        section_label(dl, "License info", lx, ly, col_w);
        ly += px(leading_xs) + px(sp_2);

        input_desc name_desc = field("Name", "Customer / licence name", s.name, IM_ARRAYSIZE(s.name), icon_user);
        input_draw("name", s.name_in, name_desc, ImVec2(lx, ly), col_w, nullptr);
        ly += input_height(s.name_in) + px(sp_3);

        // HWID field with a compact Get pill pinned to the right edge of the
        // field box, vertically centred on it.
        input_desc hwid_desc = field("HWID", "Hardware identifier", s.hwid, IM_ARRAYSIZE(s.hwid));
        const float get_w = pill_width("Get HWID");
        input_draw("hwid", s.hwid_in, hwid_desc, ImVec2(lx, ly), col_w - get_w - px(sp_3), nullptr);
        const float field_top = ly + px(leading_sm + sp_1_5);
        if (pill_button(dl, "gethwid", "Get HWID",
                        ImVec2(lx + col_w - get_w, field_top + (px(sp_11) - pill_h) * 0.5f),
                        pill_h, false))
            fetch_hwid();
        ly += input_height(s.hwid_in) + px(sp_3);

        // Expiry (calendar picker) and trial minutes sit side by side.
        const float half_w = (col_w - px(sp_2)) * 0.5f;
        date_field(dl, ImVec2(lx, ly), half_w);
        input_desc exec_desc = field("Trial minutes", "0 = unlimited", s.executions, IM_ARRAYSIZE(s.executions));
        input_draw("exec", s.exec_in, exec_desc, ImVec2(lx + half_w + px(sp_2), ly), half_w, nullptr);

        // --- right column: tab-specific output ------------------------------
        float ry = y;
        section_label(dl, s.tab == 0 ? "Output file"
                        : s.tab == 1 ? "Registry output"
                                     : "Generated text serial",
                      rx, ry, col_w);
        ry += px(leading_xs) + px(sp_2);

        if (s.tab == 0)
        {
            input_desc file_desc = field("Output file", "license.lic", s.dat_file, IM_ARRAYSIZE(s.dat_file));
            input_draw("file", s.file_in, file_desc, ImVec2(rx, ry), col_w, nullptr);
        }
        else if (s.tab == 1)
        {
            input_desc rp_desc = field("Registry path", "HKEY_LOCAL_MACHINE\\...", s.reg_path, IM_ARRAYSIZE(s.reg_path));
            input_desc rv_desc = field("Value name", "license", s.reg_value, IM_ARRAYSIZE(s.reg_value));
            input_desc rf_desc = field("Output file", "license.reg", s.reg_file, IM_ARRAYSIZE(s.reg_file));
            input_draw("regpath", s.reg_path_in, rp_desc, ImVec2(rx, ry), col_w, nullptr);
            ry += input_height(s.reg_path_in) + px(sp_2);
            input_draw("regval", s.reg_value_in, rv_desc, ImVec2(rx, ry), col_w, nullptr);
            ry += input_height(s.reg_value_in) + px(sp_2);
            input_draw("regfile", s.reg_file_in, rf_desc, ImVec2(rx, ry), col_w, nullptr);
        }
        else
        {
            // Text: a read-only card that fills the column down to the
            // button row, showing the generated serial (or a placeholder) with
            // a Copy pill anchored to its bottom-right corner.
            const char* key = s.text_key;
            const float panel_h = btn_y - ry - px(sp_2);
            const ImVec2 pmin(rx, ry);
            const ImVec2 pmax(rx + col_w, ry + panel_h);
            rounded_panel::draw(dl, pmin, pmax, c_card, px(rounded_md));
            draw_border(dl, ImRect(pmin, pmax), px(rounded_md), px(1.f), c_border, c_card);

            const float inner = px(sp_3);
            const float wrap = (pmax.x - pmin.x) - inner * 2.f;
            if (key[0])
                draw_text_wrapped(dl, font_regular(text_xs), ImVec2(pmin.x + inner, pmin.y + inner),
                                  c_foreground, key, wrap, px(leading_xs));
            else
                draw_text(dl, font_regular(text_xs),
                          ImVec2(pmin.x + inner, pmin.y + inner + line_top(font_regular(text_xs), px(leading_xs))),
                          c_muted_foreground, "No key generated yet.");

            const float copy_w = pill_width("Copy");
            if (pill_button(dl, "copy", "Copy",
                            ImVec2(pmax.x - copy_w - px(sp_3), pmax.y - pill_h - px(sp_3)),
                            pill_h, key[0] == 0))
            {
                if (key[0])
                {
                    copy_to_clipboard(key);
                    show_message("Key copied to clipboard.", true);
                }
            }
        }

        // --- bottom row: a centred Generate CTA + inline status ------------
        const float gen_w = ImMin(content_w * 0.55f, px(300.f));
        const float gen_x = x + (content_w - gen_w) * 0.5f;
        if (stateful_button_draw("generate", s.generate_btn, generate_status(s),
                                 ImVec2(gen_x, btn_y), gen_w, false))
        {
            switch (s.tab)
            {
            case 0: generate_file_key(); break;
            case 1: generate_reg_key(); break;
            case 2: generate_text_key(); break;
            default: break;
            }
        }

        if (s.msg[0] && s.msg_time < 4.f)
        {
            const ImU32 col = s.msg_success ? c_success : c_destructive;
            ImFont* f = font_regular(text_xs);
            const float mw = text_width(f, s.msg);
            draw_text(dl, f, ImVec2(x + (content_w - mw) * 0.5f, msg_y + line_top(f, px(leading_xs))),
                      col, s.msg);
        }
    }
    ImGui::End();
}

} // namespace

// ---------------------------------------------------------------------------
// Entry point -- called once per frame by app.cpp after ImGui::NewFrame().
// ---------------------------------------------------------------------------
void render()
{
    render_keygen(ImGui::GetIO().DeltaTime);
}

// Headless serial-generation entry point for testing / automation:
//   "VMP Keygen.exe" --gen <HWID> "<Name>" <YYYY> <MM> <DD> <outDir>
// Writes license.lic and license.reg into outDir; exit code 0 on success.
int generate_selftest(const char* hwid, const char* name, int year, int month, int day,
                      const char* out_dir)
{
    keygen_state s;
    strncpy_s(s.hwid, hwid ? hwid : "", _TRUNCATE);
    strncpy_s(s.name, name ? name : "", _TRUNCATE);
    s.cal_year = year;
    s.cal_month = month - 1;
    s.cal_day = day;

    std::string serial, error;
    if (!make_serial(s, serial, error))
        return 1;

    std::string dir(out_dir ? out_dir : "");
    if (!dir.empty() && dir.back() != '\\' && dir.back() != '/')
        dir.push_back('\\');

    if (!write_text_file((dir + s.dat_file).c_str(), serial))
        return 2;

    const std::string reg = make_reg_file(s, serial, error);
    if (reg.empty())
        return 3;
    if (!write_text_file((dir + s.reg_file).c_str(), reg))
        return 4;

    // Also populate the interactive state so the window shows the result.
    keygen_state& ui = state();
    ui = s;
    strncpy_s(ui.text_key, sizeof(ui.text_key), serial.c_str(), _TRUNCATE);
    return 0;
}

} // namespace solace::main_ui
