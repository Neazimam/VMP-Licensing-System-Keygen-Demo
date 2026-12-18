#pragma once

// ===========================================================================
// AppConfig - the knobs you are most likely to change.
//
// This file is deliberately standalone: it includes nothing and is included by
// nothing else's headers, so you can edit it freely without touching the rest
// of the project. Every value here is `constexpr`, so changing one is picked up
// by a plain rebuild with no other edits.
// ===========================================================================

namespace solace::config
{
// ###########################################################################
// ##                                                                       ##
// ##   1. HARDCODE THE LICENCE KEY HERE - this is the only line to edit    ##
// ##                                                                       ##
// ###########################################################################
//
// Put your key between the quotes of `license_key`, just below.
//
//   ""                         the app shows the normal licence screen, where
//                              the user types a key and presses Unlock.
//
//   "XXXX-XXXX-XXXX-XXXX"      the licence screen is SKIPPED. The app instead
//                              shows a small window with a loading circle,
//                              redeems this key automatically, and opens the
//                              main window as soon as KeyAuth accepts it.
//
// If the key is refused, that small window says "Licence rejected" together with
// the reason KeyAuth gave, instead of spinning forever.
//
// It is constexpr, so edit the string and rebuild. There is no config file to
// ship and nothing is read at run time.
//
// SECURITY NOTE: a key compiled in here can be recovered from the binary by
// anyone who has it. Keep the empty default for builds you hand out.

inline constexpr const char* license_key = "1";
//                                            ^^
//                              PUT YOUR KEY BETWEEN THESE QUOTES

// ===========================================================================
// 2. Main window size
// ===========================================================================
// Size of the window shown after a licence is accepted, in logical
// (DPI independent) pixels. The desktop_app loop resizes the real window to
// match and centres it once; after that the window can be dragged freely.
inline constexpr float main_window_width = 660.f;
inline constexpr float main_window_height = 520.f;

// ===========================================================================
// 3. Licence window size
// ===========================================================================
// Width of the licence screen and of the hardcoded-key loading window. Only the
// width is fixed: their height adapts to whatever text they need to show.
inline constexpr float licence_window_width = 400.f;

// ===========================================================================
// 4. Window appearance
// ===========================================================================
// Corner rounding applied to both windows, in logical pixels.
inline constexpr float window_rounding = 16.f;
} // namespace solace::config
