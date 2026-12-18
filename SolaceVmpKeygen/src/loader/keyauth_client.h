#pragma once

#include <memory>
#include <string>

// The official KeyAuth client, defined in thirdparty/keyauth/auth.hpp and
// implemented in library_x64.lib (see thirdparty/keyauth/lib/x64/README.md).
namespace KeyAuth
{
class api;
}

namespace solace::security::keyauth
{
// Version this build reports to the KeyAuth dashboard. When it differs from the
// version configured on the dashboard, the server answers "invalidver" and the
// launcher replaces itself with the build advertised in the dashboard's
// download link. The two values must differ for an update to be offered.
inline constexpr const char* client_version = "1.0";

struct result
{
    bool ok = false;
    std::string message;
    bool update_required = false;
    std::string download_url;
};

struct user_info
{
    std::string username;
    std::string ip;
    std::string hwid;
    std::string created_at;
    std::string last_login;
};

// A thin adapter around the official KeyAuth client. The public surface mirrors
// the previous hand-written client, so callers keep working unchanged.
//
// On top of the library this adds two things:
//   * the ShellExecuteA import is patched out before the first call, so the
//     library can never open a browser when the dashboard demands an update —
//     this launcher updates itself instead
//   * the download link of a required update is recovered from the raw
//     "type=init" reply, because the compiled library does not expose it in
//     app_data.downloadLink
//
// Every call is blocking and must be driven from a worker thread.
class api
{
  public:
    // Credentials are compiled in, obfuscated with skCrypt.
    api();
    ~api();

    api(const api&) = delete;
    api& operator=(const api&) = delete;

    // Creates a session. On success fills app_name() and app_version().
    // If the dashboard version differs, update_required is set and
    // download_url carries the link from the dashboard.
    result init();

    // Redeems a license key; the library binds the session to this machine.
    result license(const std::string& key);

    // Revalidates the session; used by the periodic watchdog.
    result check();

    void logout();

    [[nodiscard]] bool initialized() const
    {
        return initialized_;
    }

    [[nodiscard]] const std::string& application_name() const
    {
        return application_name_;
    }

    [[nodiscard]] const std::string& application_version() const
    {
        return application_version_;
    }

    [[nodiscard]] const user_info& user() const
    {
        return user_;
    }

  private:
    // Maps the official library's last response into `result` and refreshes
    // the cached user data.
    [[nodiscard]] result translate();

    std::string owner_id_;
    std::string application_name_;
    std::string application_version_;
    user_info user_;
    std::unique_ptr<KeyAuth::api> library_;
    bool initialized_ = false;
};
} // namespace solace::security::keyauth
