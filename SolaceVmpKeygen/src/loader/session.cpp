// Consolidated loader storage: session persistence, machine identity, and the
// payload updater. All three share the "files and identity beside the
// executable" concern, so they live together.

#include "loader/session_store.h"
#include "loader/updater.h"

#include "loader/diagnostics.h"
#include "loader/http.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#include <windows.h>
#include <wincrypt.h>

#pragma comment(lib, "advapi32.lib")



namespace solace::security::session_store
{
namespace
{
std::string directory_of_executable()
{
    char path[MAX_PATH]{};
    const DWORD length = ::GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};

    std::string full(path, length);
    const std::size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? std::string{} : full.substr(0, slash + 1);
}
} // namespace

std::string path()
{
    return directory_of_executable() + file_name;
}

bool exists()
{
    const std::string file = path();
    if (file.empty())
        return false;
    return ::GetFileAttributesA(file.c_str()) != INVALID_FILE_ATTRIBUTES;
}

bool load(std::string& credential)
{
    const std::string file = path();
    if (file.empty())
        return false;

    std::ifstream stream(file, std::ios::binary);
    if (!stream)
        return false;

    std::size_t length = 0;
    stream.read(reinterpret_cast<char*>(&length), sizeof(length));
    if (!stream || length == 0 || length > maximum_credential_length)
        return false;

    credential.resize(length);
    stream.read(credential.data(), static_cast<std::streamsize>(length));
    if (!stream)
    {
        credential.clear();
        return false;
    }
    return true;
}

bool save(const std::string& credential)
{
    const std::string file = path();
    if (file.empty() || credential.empty() || credential.size() > maximum_credential_length)
        return false;

    std::ofstream stream(file, std::ios::binary | std::ios::trunc);
    if (!stream)
        return false;

    const std::size_t length = credential.size();
    stream.write(reinterpret_cast<const char*>(&length), sizeof(length));
    stream.write(credential.data(), static_cast<std::streamsize>(length));
    return stream.good();
}

void erase()
{
    const std::string file = path();
    if (!file.empty())
        std::remove(file.c_str());
}
} // namespace solace::security::session_store








namespace solace::security::updater
{
namespace
{
constexpr int k_max_attempts = 3;
constexpr long long k_minimum_payload_bytes = 64 * 1024;
constexpr long long k_minimum_update_bytes = 1024; // matches the reference updater

std::string executable_directory()
{
    char path[MAX_PATH]{};
    const DWORD length = ::GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};

    std::string full(path, length);
    const std::size_t slash = full.find_last_of("\\/");
    return slash == std::string::npos ? std::string{} : full.substr(0, slash + 1);
}

std::string executable_path()
{
    char path[MAX_PATH]{};
    const DWORD length = ::GetModuleFileNameA(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH)
        return {};
    return std::string(path, length);
}

long long file_size(const std::string& path)
{
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream)
        return -1;
    return static_cast<long long>(stream.tellg());
}

bool force_requested()
{
    char* value = nullptr;
    std::size_t length = 0;
    if (_dupenv_s(&value, &length, "SOLACE_FORCE_PAYLOAD") != 0 || !value)
        return false;

    const bool set = value[0] == '1';
    std::free(value);
    return set;
}

// Only letters, digits, dot, dash and underscore survive; everything else
// becomes an underscore. This stops a hostile link from steering the write path.
std::string sanitise_file_name(const std::string& name)
{
    if (name.empty())
        return {};

    std::string out;
    out.reserve(name.size());
    for (const char c : name)
    {
        const bool safe = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                          (c >= '0' && c <= '9') || c == '.' || c == '-' || c == '_';
        out.push_back(safe ? c : '_');
    }

    // Reject a name that is nothing but dots, which would mean "." or "..".
    if (out.find_first_not_of('.') == std::string::npos)
        return {};
    return out;
}
} // namespace

bool supported() noexcept
{
    return http::available();
}

std::string payload_name_from_url(const std::string& url)
{
    // Drop the query string and fragment, then take the last path segment.
    std::string trimmed = url;
    const std::size_t cut = trimmed.find_first_of("?#");
    if (cut != std::string::npos)
        trimmed.erase(cut);

    const std::size_t slash = trimmed.find_last_of('/');
    if (slash == std::string::npos)
        return {};

    return sanitise_file_name(trimmed.substr(slash + 1));
}

outcome deploy_payload(const std::string& url, const progress_fn& on_progress)
{
    const auto report = [&on_progress](stage phase, float percent, const std::string& detail) {
        if (on_progress)
            on_progress(progress{phase, percent, detail});
    };

    outcome result;

    if (!supported())
    {
        result.message = "This build cannot download updates.";
        report(stage::failed, 0.f, result.message);
        return result;
    }

    const std::string name = payload_name_from_url(url);
    if (name.empty())
    {
        result.message = "The update link does not name a payload file.";
        report(stage::failed, 0.f, result.message);
        return result;
    }
    result.file_name = name;

    const std::string directory = executable_directory();
    if (directory.empty())
    {
        result.message = "The executable path could not be resolved.";
        report(stage::failed, 0.f, result.message);
        return result;
    }

    const std::string destination = directory + name;
    result.path = destination;
    diagnostics::info("updater", "payload target: " + destination);

    // An already-deployed payload is left alone unless a refresh was forced, which
    // keeps ordinary launches offline apart from the KeyAuth handshake.
    if (!force_requested())
    {
        const long long existing = file_size(destination);
        if (existing >= k_minimum_payload_bytes)
        {
            result.deployed = true;
            result.skipped = true;
            result.message = name + " is already present.";
            report(stage::deploying, 1.f, result.message);
            return result;
        }
    }

    const std::string partial = destination + ".download";
    std::string last_error;
    bool downloaded = false;

    for (int attempt = 1; attempt <= k_max_attempts && !downloaded; ++attempt)
    {
        if (attempt > 1)
        {
            report(stage::preparing, 0.f,
                   "Retrying (" + std::to_string(attempt) + "/" +
                       std::to_string(k_max_attempts) + ")...");
            ::Sleep(2000);
        }
        else
        {
            report(stage::preparing, 0.f, "Connecting...");
        }

        std::remove(partial.c_str());

        const bool ok = http::download_to_file(
            url, partial,
            [&report](long long total, long long now) {
                if (total > 0)
                    report(stage::downloading,
                           static_cast<float>(static_cast<double>(now) /
                                              static_cast<double>(total)),
                           "Downloading...");
            },
            last_error);

        if (!ok)
            continue;

        // Guard against an HTML error page being saved as the payload.
        if (file_size(partial) < k_minimum_payload_bytes)
        {
            last_error = "The downloaded file was unexpectedly small.";
            std::remove(partial.c_str());
            continue;
        }

        downloaded = true;
    }

    if (!downloaded)
    {
        result.message = last_error.empty() ? "The update could not be downloaded." : last_error;
        diagnostics::warning("updater", "download failed: " + result.message);
        report(stage::failed, 0.f, result.message);
        return result;
    }

    report(stage::deploying, 1.f, "Installing " + name + "...");

    // MoveFileEx replaces the destination atomically. If an older payload is
    // mapped into a running process, the replace is deferred until it exits.
    if (!::MoveFileExA(partial.c_str(), destination.c_str(),
                       MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED))
    {
        const DWORD error = ::GetLastError();
        std::remove(partial.c_str());
        result.message = "Could not install " + name + " (error " + std::to_string(error) + ").";
        report(stage::failed, 0.f, result.message);
        return result;
    }

    result.deployed = true;
    result.message = name + " deployed.";
    report(stage::deploying, 1.f, result.message);
    return result;
}

replacement replace_self(const std::string& url, const progress_fn& on_progress)
{
    const auto report = [&on_progress](stage phase, float percent, const std::string& detail) {
        if (on_progress)
            on_progress(progress{phase, percent, detail});
    };

    replacement result;

    if (!supported())
    {
        result.message = "This build cannot download updates.";
        report(stage::failed, 0.f, result.message);
        return result;
    }

    const std::string current = executable_path();
    if (current.empty())
    {
        result.message = "The executable path could not be resolved.";
        report(stage::failed, 0.f, result.message);
        return result;
    }
    const std::string staged = current + ".new";

    // Download the advertised build, with retries. A transfer that reports
    // success but produces a file under the minimum size is treated as an
    // HTML error page rather than an executable.
    std::string last_error;
    bool downloaded = false;

    for (int attempt = 1; attempt <= k_max_attempts && !downloaded; ++attempt)
    {
        if (attempt > 1)
        {
            report(stage::preparing, 0.f,
                   "Retrying (" + std::to_string(attempt) + "/" +
                       std::to_string(k_max_attempts) + ")...");
            ::Sleep(2000);
        }
        else
        {
            report(stage::preparing, 0.f, "Connecting...");
        }

        std::remove(staged.c_str());

        if (!http::download_to_file(
                url, staged,
                [&report](long long total, long long now) {
                    if (total > 0)
                        report(stage::downloading,
                               static_cast<float>(static_cast<double>(now) /
                                                  static_cast<double>(total)),
                               "Downloading update...");
                },
                last_error))
            continue;

        if (file_size(staged) < k_minimum_update_bytes)
        {
            last_error = "The downloaded file was unexpectedly small.";
            std::remove(staged.c_str());
            continue;
        }

        downloaded = true;
    }

    if (!downloaded)
    {
        result.message = last_error.empty() ? "The update could not be downloaded." : last_error;
        diagnostics::warning("updater", "download failed: " + result.message);
        report(stage::failed, 0.f, result.message);
        return result;
    }

    report(stage::deploying, 1.f, "Applying update...");

    // Write the swap script. Once this process has exited it replaces the
    // executable with the staged copy, restarts it and deletes itself.
    char temporary_directory[MAX_PATH]{};
    if (::GetTempPathA(MAX_PATH, temporary_directory) == 0)
    {
        std::remove(staged.c_str());
        result.message = "Could not resolve the temporary directory.";
        report(stage::failed, 0.f, result.message);
        return result;
    }
    const std::string script = std::string(temporary_directory) + "solace_update.bat";

    {
        std::ofstream out(script, std::ios::binary | std::ios::trunc);
        if (!out)
        {
            std::remove(staged.c_str());
            result.message = "Could not write the update script.";
            report(stage::failed, 0.f, result.message);
            return result;
        }

        out << "@echo off\r\n";
        out << "setlocal\r\n";
        out << "timeout /t 3 /nobreak >nul\r\n";
        out << ":waitloop\r\n";
        out << "del /f /q \"" << current << "\" >nul 2>&1\r\n";
        out << "if exist \"" << current << "\" (timeout /t 1 /nobreak >nul & goto waitloop)\r\n";
        out << "move /y \"" << staged << "\" \"" << current << "\" >nul 2>&1\r\n";
        out << "if not exist \"" << current << "\" (exit /b 1)\r\n";
        out << "start \"\" \"" << current << "\"\r\n";
        out << "endlocal\r\n";
        out << "del /f /q \"%~f0\" >nul 2>&1\r\n";
    }

    // Launch the script hidden. It waits for this process to leave, so the
    // caller exits as soon as it sees `launched`.
    STARTUPINFOA info{};
    info.cb = sizeof(info);
    info.dwFlags = STARTF_USESHOWWINDOW;
    info.wShowWindow = SW_HIDE;
    PROCESS_INFORMATION process{};

    std::string command = "cmd.exe /c \"" + script + "\"";
    if (!::CreateProcessA(nullptr, &command[0], nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                          nullptr, &info, &process))
    {
        const DWORD error = ::GetLastError();
        std::remove(staged.c_str());
        result.message = "Could not start the update script (error " + std::to_string(error) + ").";
        report(stage::failed, 0.f, result.message);
        return result;
    }

    if (process.hProcess)
        ::CloseHandle(process.hProcess);
    if (process.hThread)
        ::CloseHandle(process.hThread);

    result.launched = true;
    result.staged_path = staged;
    result.message = "Update staged. Restarting...";
    report(stage::deploying, 1.f, result.message);
    return result;
}
} // namespace solace::security::updater
