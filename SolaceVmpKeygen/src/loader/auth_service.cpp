// ===========================================================================
// auth_service.cpp - the KeyAuth session, owned by one background thread.
//
// WHY A THREAD: every KeyAuth call is a blocking HTTPS round trip that can take
// seconds. Doing that on the render thread would freeze the window, including the
// loading circle. So this module runs one worker thread that owns the KeyAuth
// client, and the render thread only ever reads a mutex guarded snapshot.
//
// HOW THE TWO THREADS TALK:
//   render thread -> worker   by setting `pending` and waking the condition
//                             variable. See start() and submit_license().
//   worker -> render thread   by writing `current` under the mutex. The UI reads
//                             it with snapshot() and authenticated().
//
// LIFECYCLE, in order:
//   1. start()            queues `initialize`
//   2. worker             calls KeyAuth init, which opens a session; when the
//                         dashboard demands a version update, the worker instead
//                         replaces this executable with the advertised build and
//                         restarts (run_self_update)
//   3. worker             if a licence was remembered in session.dat, redeems it
//                         and reports authenticated straight away, so a returning
//                         user skips the licence screen entirely
//   4. submit_license()   queues `authenticate` with the key the user typed (or
//                         the one hardcoded in app_config.h)
//   5. worker             redeems it, saves session.dat if asked, then reports
//                         authenticated so app.cpp switches to the main window
//   6. worker             every 20s it calls check() to confirm the session is
//                         still valid, but only after a successful sign-in,
//                         because KeyAuth rejects check() before one
//
// FAILURE: any rejection lands in phase::failed with the server's own wording in
// `message`. The UI decides how to present that; the hardcoded-key window shows
// it verbatim, the form shows it under the field.
// ===========================================================================

#include "loader/auth_service.h"

#include "loader/diagnostics.h"

#include "loader/keyauth_client.h"
#include "loader/session_store.h"

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

#include <windows.h>

namespace solace::security::auth_service
{
namespace
{
// What the render thread is asking the worker to do next.
enum class command
{
    none = 0,     // idle; the worker just re-checks the watchdog interval
    initialize,   // open a KeyAuth session, then try any remembered licence
    authenticate, // redeem pending_license
};

// Shared between both threads. `mutex` guards every field below it.
struct service_state
{
    std::mutex mutex;
    std::condition_variable wake;
    status current;                  // what the UI reads via snapshot()
    command pending = command::none; // what the UI wants done
    std::string pending_license;     // argument for command::authenticate
    bool remember = false;           // whether to persist the key to session.dat
    bool session_valid = false;      // the single source of truth for "signed in"
    bool worker_started = false;     // guards against starting two workers
};

// One process wide instance. A function local static is used so it is constructed
// on first use, avoiding any static initialisation order problems.
service_state& state()
{
    static service_state instance;
    return instance;
}

// All three reporters below lock the mutex, so the render thread always sees a
// consistent (state, message) pair rather than a half-updated one.

void set_phase(phase next, const std::string& message)
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.current.state = next;
    shared.current.message = message;
    if (next == phase::authenticated)
        shared.session_valid = true;
    else if (next == phase::failed || next == phase::idle)
        shared.session_valid = false;
}

void report_failure(const std::string& message)
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.current.state = phase::failed;
    shared.current.message = message;
    shared.session_valid = false;
}

void report_authenticated(const std::string& license)
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.current.state = phase::authenticated;
    shared.current.message.clear();
    shared.current.license = license;
    shared.session_valid = true;
}

void report_updating(const updater::progress& value)
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    shared.current.state = phase::updating;
    shared.current.update_percent = value.percent;
    shared.current.update_stage = value.phase;
    shared.current.message = value.detail;
}

// Runs the self-update. Only ever returns when the update failed, and the
// failure is then already reported; on success the swap script owns the rest,
// so this process leaves immediately.
void run_self_update(const std::string& download_url)
{
    if (download_url.empty())
    {
        report_failure("An update is required, but the dashboard has no download link "
                       "configured. Set it on the KeyAuth dashboard and start again.");
        return;
    }

    set_phase(phase::updating, "Preparing update...");
    const updater::replacement swap = updater::replace_self(download_url, report_updating);

    if (swap.launched)
    {
        // The swap script is now waiting for this process to leave.
        set_phase(phase::updating, "Restarting...");
        ::Sleep(1500);
        ::ExitProcess(0);
    }

    report_failure(swap.message.empty() ? "The update could not be applied." : swap.message);
}

// Runs the whole session lifecycle on one background thread.
void worker()
{
    keyauth::api client;

    bool initialised = false;
    bool finished = false;
    bool remember_license = false;
    bool signed_in = false;
    std::string license_to_try;

    ULONGLONG last_watchdog = ::GetTickCount64();

    while (!finished)
    {
        command next = command::none;
        {
            service_state& shared = state();
            std::unique_lock<std::mutex> lock(shared.mutex);
            shared.wake.wait_for(lock, std::chrono::milliseconds(250), [&shared] {
                return shared.pending != command::none;
            });
            next = shared.pending;
            shared.pending = command::none;
            license_to_try = shared.pending_license;
            remember_license = shared.remember;
        }

        if (next == command::initialize)
        {
            set_phase(phase::starting, "Connecting to the licence service...");

            keyauth::result session;
            constexpr int k_handshake_attempts = 3;
            for (int attempt = 1; attempt <= k_handshake_attempts; ++attempt)
            {
                session = client.init();
                if (session.ok || session.update_required)
                    break;
                if (attempt < k_handshake_attempts)
                    ::Sleep(1500);
            }

            if (session.update_required)
            {
                // The dashboard version differs from this build. KeyAuth refuses
                // every call until the versions match again, so the only way
                // forward is to replace this executable with the advertised
                // build and restart.
                run_self_update(session.download_url);
                continue;
            }

            if (!session.ok)
            {
                report_failure(session.message.empty() ? "Could Not Initialize The Pattern"
                                                       : session.message);
                continue;
            }

            initialised = true;

            // Restore a remembered licence and sign in automatically.
            std::string stored;
            if (session_store::load(stored) && !stored.empty())
            {
                set_phase(phase::authenticating, "Signing in...");
                const keyauth::result restored = client.license(stored);
                if (restored.ok)
                {
                    report_authenticated(stored);
                    signed_in = true;
                    continue;
                }
                session_store::erase();
            }

            set_phase(phase::idle, {});
            continue;
        }

        if (next == command::authenticate)
        {
            // The licence screen can be submitted before the background handshake
            // finishes, so wait for it rather than failing outright.
            if (!initialised)
            {
                keyauth::result session;
                constexpr int k_handshake_attempts = 4;
                for (int attempt = 1; attempt <= k_handshake_attempts; ++attempt)
                {
                    set_phase(phase::starting, "Connecting to the licence service...");
                    session = client.init();
                    if (session.ok || session.update_required)
                        break;
                    if (attempt < k_handshake_attempts)
                        ::Sleep(1500);
                }

                if (session.ok)
                {
                    initialised = true;
                }
                else if (session.update_required)
                {
                    // Version mismatch: replace this executable and restart.
                    run_self_update(session.download_url);
                    continue;
                }

                if (!initialised)
                {
                    report_failure(session.message.empty() ? "The  service is unreachable."
                                                           : session.message);
                    continue;
                }
            }
            if (license_to_try.empty())
            {
                report_failure("Enter a licence key.");
                continue;
            }

            set_phase(phase::authenticating, "Checking licence...");
            const keyauth::result check = client.license(license_to_try);
            if (check.update_required)
            {
                // Version mismatch: replace this executable and restart.
                run_self_update(check.download_url);
                continue;
            }

            if (!check.ok)
            {
                report_failure(check.message.empty() ? "Could Not Initialize The Pattern"
                                                     : check.message);
                continue;
            }

            if (remember_license)
            {
                if (!session_store::save(license_to_try))
                    session_store::erase();
            }
            else
            {
                session_store::erase();
            }

            report_authenticated(license_to_try);
            signed_in = true;
            continue;
        }

        // Periodic revalidation, mirroring the original client's watchdog.
        const ULONGLONG now = ::GetTickCount64();
        // KeyAuth rejects check() until a licence has actually been redeemed, so
        // the watchdog only runs once the user is signed in.
        if (signed_in && initialised && now - last_watchdog >= 20000)
        {
            last_watchdog = now;
            const keyauth::result alive = client.check();
            if (!alive.ok)
            {
                session_store::erase();
                report_failure(alive.message.empty() ? "The session expired. Sign in again."
                                                     : alive.message);
            }
        }
    }
}

void start_worker_once()
{
    service_state& shared = state();
    if (shared.worker_started)
        return;
    shared.worker_started = true;
    std::thread(worker).detach();
}
} // namespace

void start()
{
    start_worker_once();

    service_state& shared = state();
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.pending = command::initialize;
        shared.pending_license.clear();
    }
    shared.wake.notify_all();
}

void submit_license(const std::string& license, bool remember)
{
    start_worker_once();

    service_state& shared = state();
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.pending = command::authenticate;
        shared.pending_license = license;
        shared.remember = remember;
        shared.current.state = phase::authenticating;
        shared.current.message = "Checking licence...";
    }
    shared.wake.notify_all();
}

void sign_out()
{
    session_store::erase();
    service_state& shared = state();

    status cleared;
    cleared.state = phase::idle;
    {
        std::lock_guard<std::mutex> lock(shared.mutex);
        shared.session_valid = false;
        shared.current = cleared;
    }
}

status snapshot()
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    return shared.current;
}

void pump()
{
    (void)state();
}

bool authenticated()
{
    service_state& shared = state();
    std::lock_guard<std::mutex> lock(shared.mutex);
    return shared.session_valid;
}
} // namespace solace::security::auth_service
