#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace solace::security::http
{
// True when the project was compiled against a usable libcurl.
[[nodiscard]] bool available() noexcept;

struct response
{
    bool ok = false;
    long status = 0;
    std::string body;
    std::string signature; // KeyAuth returns this in a response header
    std::string error;
};

// Percent-encodes a value for application/x-www-form-urlencoded bodies.
[[nodiscard]] std::string url_encode(const std::string& value);

// POSTs a form-encoded body. Blocking; call from a worker thread.
[[nodiscard]] response post_form(const std::string& url, const std::string& body);

using progress_fn = std::function<void(long long total, long long now)>;

// Streams a URL straight to a file. Blocking; call from a worker thread.
[[nodiscard]] bool download_to_file(const std::string& url, const std::string& destination,
                                    const progress_fn& on_progress, std::string& error);

// Streams a URL into memory. Blocking; call from a worker thread.
[[nodiscard]] bool download(const std::string& url, std::vector<unsigned char>& out,
                            const progress_fn& on_progress, std::string& error);
} // namespace solace::security::http
