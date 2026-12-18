#pragma once

#include <cstddef>
#include <string>

namespace solace::security::session_store
{
// The remembered credential lives beside the executable, so signing out or
// resetting is a simple delete. The layout is a length-prefixed blob, matching
// the session.dat format used by ProjectByEagle.
inline constexpr const char* file_name = "session.dat";
inline constexpr std::size_t maximum_credential_length = 512;

// Absolute path of the session file beside the running executable.
[[nodiscard]] std::string path();

// Callers usually only want the side effect, so this is not [[nodiscard]].
bool exists();
[[nodiscard]] bool load(std::string& credential);
[[nodiscard]] bool save(const std::string& credential);
void erase();
} // namespace solace::security::session_store
