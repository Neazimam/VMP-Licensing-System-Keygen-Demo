#pragma once

namespace solace::auth_gate
{
// Draws the licence screen until the KeyAuth session is valid.
// Returns true when the caller may render the main interface.
[[nodiscard]] bool render();

// True while the licence screen owns the window (no session yet).
[[nodiscard]] bool active();

// Forgets the stored licence and returns to the licence screen.
void sign_out();
} // namespace solace::auth_gate
