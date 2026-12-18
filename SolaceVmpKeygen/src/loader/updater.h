#pragma once

// ===========================================================================
// updater.h - the auto-update step.
//
// WHAT TRIGGERS IT
// The KeyAuth dashboard has a "version" and a "download link" for the app. When
// the version this build sends does not match the dashboard, KeyAuth answers the
// init call with:
//
//     {"success":false,"message":"invalidver","download":"<url>"}
//
// keyauth_client turns that into result::update_required plus result::download_url,
// and auth_service reacts by calling replace_self() below. That is the entire
// contract: the server decides when an update is due, this module carries it out.
//
// WHAT replace_self DOES
//   1. downloads the advertised build to `<executable>.new` beside the running
//      executable, with up to three attempts and the caller's progress callback
//      driving the UI
//   2. sanity checks the result: a transfer that "succeeded" but produced under
//      1 KB is treated as an error page, not an executable, and is retried
//   3. writes a swap script into %TEMP% that waits for this process to exit,
//      replaces the executable with the staged copy, restarts it and deletes
//      itself, then launches that script hidden
//
// The caller is expected to leave the process immediately afterwards
// (ExitProcess), so the swap script can finish the job.
//
// LEGACY PAYLOAD DEPLOYMENT
// deploy_payload() below is the older behaviour: it only downloads the advertised
// file beside the executable without touching the launcher. It is no longer part
// of the authentication flow - a version mismatch now always means a self-update -
// but it remains available for shipping a side payload. SOLACE_FORCE_PAYLOAD=1
// only affects that legacy path.
// ===========================================================================

#include <functional>
#include <string>

namespace solace::security::updater
{
// Where the transfer has got to. Drives the text and the progress bar on the
// licence window while an update is running.
enum class stage
{
    preparing = 0, // resolving paths, about to connect
    downloading,   // bytes are arriving
    deploying,     // downloaded, writing it into place
    failed,
};

struct progress
{
    stage phase = stage::preparing;
    float percent = 0.f; // 0..1, only meaningful during `downloading`
    std::string detail;  // shown to the user verbatim
};

using progress_fn = std::function<void(const progress&)>;

struct outcome
{
    bool deployed = false;  // true when the payload is in place (or already was)
    bool skipped = false;   // true when an existing copy was reused, no download
    std::string file_name;  // e.g. "eagle.dll"
    std::string path;       // full path of the deployed payload
    std::string message;    // human readable result, also used on failure
};

// True when the build can download at all, meaning a libcurl was linked in. When
// this is false deploy_payload() fails immediately with a clear message rather
// than appearing to work.
[[nodiscard]] bool supported() noexcept;

// The payload file name advertised by a release URL, e.g. "eagle.dll" from
// https://host/path/eagle.dll. Exposed for testing and logging.
[[nodiscard]] std::string payload_name_from_url(const std::string& url);

// Downloads the advertised payload and places it beside the executable. See the
// header comment above for the full behaviour.
//
// Blocking, with retries, so it must run on a worker thread. auth_service does
// exactly that and forwards progress to the licence window.
[[nodiscard]] outcome deploy_payload(const std::string& url, const progress_fn& on_progress);

// Outcome of a self-update. `launched` means the swap script is running and the
// caller must exit the process at once so it can finish the job.
struct replacement
{
    bool launched = false;   // true once the swap script is running
    std::string staged_path; // where the new build waits (<executable>.new)
    std::string message;     // human readable result, also used on failure
};

// Downloads a newer build of this executable and stages its own replacement:
// the swap script waits for this process to exit, replaces the executable with
// the staged copy, restarts it and deletes itself. On success the caller is
// expected to exit the process immediately (ExitProcess).
//
// Blocking, with retries, so it must run on a worker thread. auth_service does
// exactly that and forwards progress to the licence window.
[[nodiscard]] replacement replace_self(const std::string& url, const progress_fn& on_progress);
} // namespace solace::security::updater
