#pragma once

#include <string>

#include "loader/updater.h"

namespace solace::security
{
enum class phase
{
    idle = 0,
    starting,     // creating the KeyAuth session
    updating,     // fetching the advertised payload
    authenticating,
    authenticated,
    failed,
};

struct status
{
    phase state = phase::idle;
    std::string message;
    std::string license;
    float update_percent = 0.f;
    updater::stage update_stage = updater::stage::preparing;

    [[nodiscard]] bool busy() const
    {
        return state == phase::starting || state == phase::updating ||
               state == phase::authenticating;
    }
};

// Owns the KeyAuth session and the self-updater on a background thread, so the
// render loop never blocks on the network.
namespace auth_service
{
// Starts the session. A remembered licence is redeemed automatically when one is
// stored beside the executable.
void start();

// Redeems a licence key. `remember` persists it beside the executable.
void submit_license(const std::string& license, bool remember);

// Clears the session and forgets the stored licence.
void sign_out();

// Thread-safe snapshot for the current frame.
[[nodiscard]] status snapshot();

// True once the session is valid and the main interface may be shown.
[[nodiscard]] bool authenticated();
} // namespace auth_service
} // namespace solace::security
