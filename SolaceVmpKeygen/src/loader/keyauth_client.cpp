#include "loader/keyauth_client.h"

#include "loader/diagnostics.h"
#include "loader/http.h"
#include "thirdparty/keyauth/auth.hpp"
#include "thirdparty/keyauth/json.hpp"
#include "thirdparty/keyauth/skStr.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include <windows.h>

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "rpcrt4.lib")

// ---------------------------------------------------------------------------
// Transport (consolidated from the former http.cpp)
// ---------------------------------------------------------------------------

// The x64 libcurl is supplied by the developer in thirdparty/curl. The project
// defines SOLACE_ENABLE_LIBCURL only when thirdparty/curl/include/curl/curl.h
// exists, so the rest of the application still builds and runs without it:
// authentication and the updater then report that networking is unavailable.
#if defined(SOLACE_ENABLE_LIBCURL) && defined(__has_include)
#if __has_include(<curl/curl.h>)
#define SOLACE_HAS_CURL 1
#endif
#endif
#ifndef SOLACE_HAS_CURL
#define SOLACE_HAS_CURL 0
#endif

#if SOLACE_HAS_CURL
#include <curl/curl.h>
#endif

namespace solace::security::http
{
namespace
{
constexpr const char* k_user_agent = "Solace/0.1";

#if SOLACE_HAS_CURL
std::size_t write_to_string(char* data, std::size_t size, std::size_t count, void* user)
{
    auto* out = static_cast<std::string*>(user);
    out->append(data, size * count);
    return size * count;
}

std::size_t write_to_file(char* data, std::size_t size, std::size_t count, void* user)
{
    auto* out = static_cast<std::FILE*>(user);
    return std::fwrite(data, size, count, out);
}

std::size_t capture_signature(char* buffer, std::size_t size, std::size_t count, void* user)
{
    auto* signature = static_cast<std::string*>(user);
    const std::size_t total = size * count;
    const std::string line(buffer, total);

    constexpr const char* key = "signature:";
    constexpr std::size_t key_length = 10;
    if (line.size() > key_length)
    {
        // Header names are case-insensitive; compare lowered.
        std::string head = line.substr(0, key_length);
        for (char& c : head)
            c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

        if (head == key)
        {
            std::size_t begin = key_length;
            while (begin < line.size() && (line[begin] == ' ' || line[begin] == '\t'))
                ++begin;
            std::size_t end = line.find_first_of("\r\n", begin);
            if (end == std::string::npos)
                end = line.size();
            if (end > begin)
                *signature = line.substr(begin, end - begin);
        }
    }
    return total;
}

struct progress_bridge
{
    const progress_fn* callback = nullptr;
};

int on_progress(void* user, curl_off_t total, curl_off_t now, curl_off_t, curl_off_t)
{
    const auto* bridge = static_cast<const progress_bridge*>(user);
    if (bridge && bridge->callback && *bridge->callback)
        (*bridge->callback)(static_cast<long long>(total), static_cast<long long>(now));
    return 0;
}

// curl_easy_setopt is variadic, so passing a std::function through it trips
// C4840 under /WX. The transfer callback is therefore the plain C function below,
// with the std::function reached through CURLOPT_XFERINFODATA.
//
// The callback must be the FUNCTION `on_progress`, not the std::function object:
// libcurl calls this pointer as code, so passing `&callback` (a data pointer)
// would jump into the object's bytes and crash the process. The parameter is
// named `callback` rather than `on_progress` so the function is not shadowed.
void set_transfer_callback(CURL* handle, const progress_fn& callback, progress_bridge& bridge)
{
    bridge.callback = &callback;
    curl_easy_setopt(handle, CURLOPT_XFERINFOFUNCTION, &on_progress);
    curl_easy_setopt(handle, CURLOPT_XFERINFODATA, &bridge);
    curl_easy_setopt(handle, CURLOPT_NOPROGRESS, 0L);
}

void apply_common(CURL* handle)
{
    curl_easy_setopt(handle, CURLOPT_FOLLOWLOCATION, 1L);
    curl_easy_setopt(handle, CURLOPT_MAXREDIRS, 10L);
    curl_easy_setopt(handle, CURLOPT_CONNECTTIMEOUT, 30L);
    curl_easy_setopt(handle, CURLOPT_TIMEOUT, 600L);
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_LIMIT, 100L);
    curl_easy_setopt(handle, CURLOPT_LOW_SPEED_TIME, 30L);
    curl_easy_setopt(handle, CURLOPT_USERAGENT, k_user_agent);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle, CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(handle, CURLOPT_HTTP_VERSION, CURL_HTTP_VERSION_1_1);
    curl_easy_setopt(handle, CURLOPT_TCP_KEEPALIVE, 1L);
}

class global_init
{
  public:
    global_init()
    {
        curl_global_init(CURL_GLOBAL_DEFAULT);
    }
    ~global_init()
    {
        curl_global_cleanup();
    }
};

void ensure_global_init()
{
    static global_init once;
    (void)once;
}
#endif // SOLACE_HAS_CURL
} // namespace

bool available() noexcept
{
    return SOLACE_HAS_CURL != 0;
}

std::string url_encode(const std::string& value)
{
#if SOLACE_HAS_CURL
    ensure_global_init();
    CURL* handle = curl_easy_init();
    if (handle)
    {
        char* escaped = curl_easy_escape(handle, value.c_str(), static_cast<int>(value.size()));
        std::string result = escaped ? escaped : std::string{};
        if (escaped)
            curl_free(escaped);
        curl_easy_cleanup(handle);
        return result;
    }
#endif
    // Minimal fallback: escape only what breaks a form body.
    std::string out;
    out.reserve(value.size());
    for (const char c : value)
    {
        const bool unreserved = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                                (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' ||
                                c == '~';
        if (unreserved)
        {
            out.push_back(c);
        }
        else
        {
            char buffer[4]{};
            std::snprintf(buffer, sizeof(buffer), "%%%02X", static_cast<unsigned char>(c));
            out += buffer;
        }
    }
    return out;
}

response post_form(const std::string& url, const std::string& body)
{
    response result;
#if SOLACE_HAS_CURL
    ensure_global_init();

    CURL* handle = curl_easy_init();
    if (!handle)
    {
        result.error = "curl initialisation failed";
        return result;
    }

    apply_common(handle);
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_POST, 1L);
    curl_easy_setopt(handle, CURLOPT_POSTFIELDS, body.c_str());
    curl_easy_setopt(handle, CURLOPT_POSTFIELDSIZE, static_cast<long>(body.size()));
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_to_string);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &result.body);
    curl_easy_setopt(handle, CURLOPT_HEADERFUNCTION, capture_signature);
    curl_easy_setopt(handle, CURLOPT_HEADERDATA, &result.signature);

    const CURLcode code = curl_easy_perform(handle);
    if (code != CURLE_OK)
    {
        result.error = curl_easy_strerror(code);
        curl_easy_cleanup(handle);
        return result;
    }

    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &result.status);
    curl_easy_cleanup(handle);

    result.ok = result.status >= 200 && result.status < 300 && !result.body.empty();
    if (!result.ok && result.error.empty())
        result.error = "HTTP " + std::to_string(result.status);
#else
    (void)url;
    (void)body;
    result.error = "libcurl is not available in this build";
#endif
    return result;
}

bool download_to_file(const std::string& url, const std::string& destination,
                      const progress_fn& on_progress, std::string& error)
{
#if SOLACE_HAS_CURL
    ensure_global_init();

    std::FILE* file = nullptr;
    if (fopen_s(&file, destination.c_str(), "wb") != 0 || !file)
    {
        error = "cannot open the download destination";
        return false;
    }

    CURL* handle = curl_easy_init();
    if (!handle)
    {
        std::fclose(file);
        error = "curl initialisation failed";
        return false;
    }

    apply_common(handle);
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_to_file);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, file);

    progress_bridge bridge;
    set_transfer_callback(handle, on_progress, bridge);

    const CURLcode code = curl_easy_perform(handle);
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(handle);
    std::fclose(file);

    if (code != CURLE_OK)
    {
        error = curl_easy_strerror(code);
        std::remove(destination.c_str());
        return false;
    }
    if (status < 200 || status >= 300)
    {
        error = "HTTP " + std::to_string(status);
        std::remove(destination.c_str());
        return false;
    }
    return true;
#else
    (void)url;
    (void)destination;
    (void)on_progress;
    error = "libcurl is not available in this build";
    return false;
#endif
}

bool download(const std::string& url, std::vector<unsigned char>& out,
              const progress_fn& on_progress, std::string& error)
{
#if SOLACE_HAS_CURL
    ensure_global_init();

    CURL* handle = curl_easy_init();
    if (!handle)
    {
        error = "curl initialisation failed";
        return false;
    }

    std::string buffer;
    apply_common(handle);
    curl_easy_setopt(handle, CURLOPT_URL, url.c_str());
    curl_easy_setopt(handle, CURLOPT_WRITEFUNCTION, write_to_string);
    curl_easy_setopt(handle, CURLOPT_WRITEDATA, &buffer);

    progress_bridge bridge;
    set_transfer_callback(handle, on_progress, bridge);

    const CURLcode code = curl_easy_perform(handle);
    long status = 0;
    curl_easy_getinfo(handle, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(handle);

    if (code != CURLE_OK)
    {
        error = curl_easy_strerror(code);
        return false;
    }
    if (status < 200 || status >= 300)
    {
        error = "HTTP " + std::to_string(status);
        return false;
    }

    out.assign(buffer.begin(), buffer.end());
    return true;
#else
    (void)url;
    (void)out;
    (void)on_progress;
    error = "libcurl is not available in this build";
    return false;
#endif
}
} // namespace solace::security::http

namespace solace::security::keyauth
{
namespace
{
using json = nlohmann::json;

constexpr const char* k_endpoint = "https://keyauth.win/api/1.3/";

std::string trim(std::string value)
{
    const auto not_space = [](unsigned char c) { return !std::isspace(c); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), not_space));
    value.erase(std::find_if(value.rbegin(), value.rend(), not_space).base(), value.end());
    return value;
}

std::string read_string(const json& node, const char* key)
{
    if (!node.is_object())
        return {};

    const auto found = node.find(key);
    if (found == node.end() || found->is_null())
        return {};
    if (found->is_string())
        return found->get<std::string>();
    return {};
}

// ---------------------------------------------------------------------------
// ShellExecuteA guard
//
// The official client opens the KeyAuth website in a browser when the
// dashboard demands a version update. This launcher updates itself instead, so
// the ShellExecuteA import is replaced with a no-op before the first library
// call. When the import is absent the patch is simply a no-op.
// ---------------------------------------------------------------------------

HINSTANCE WINAPI noop_shell_execute_a(HWND, LPCSTR, LPCSTR, LPCSTR, LPCSTR, INT)
{
    return reinterpret_cast<HINSTANCE>(static_cast<LONG_PTR>(33));
}

void patch_shell_execute()
{
    HMODULE module = ::GetModuleHandleA(nullptr);
    if (!module)
        return;

    auto* dos = reinterpret_cast<PIMAGE_DOS_HEADER>(module);
    auto* nt = reinterpret_cast<PIMAGE_NT_HEADERS>(reinterpret_cast<BYTE*>(module) +
                                                   dos->e_lfanew);
    const DWORD table =
        nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!table)
        return;

    auto* entry = reinterpret_cast<PIMAGE_IMPORT_DESCRIPTOR>(reinterpret_cast<BYTE*>(module) +
                                                             table);
    for (; entry->Name; ++entry)
    {
        const char* library = reinterpret_cast<const char*>(reinterpret_cast<BYTE*>(module) +
                                                            entry->Name);
        if (_stricmp(library, "shell32.dll") != 0)
            continue;

        auto* original = reinterpret_cast<PIMAGE_THUNK_DATA>(
            reinterpret_cast<BYTE*>(module) + entry->OriginalFirstThunk);
        auto* thunk = reinterpret_cast<PIMAGE_THUNK_DATA>(reinterpret_cast<BYTE*>(module) +
                                                          entry->FirstThunk);
        for (; original->u1.AddressOfData; ++original, ++thunk)
        {
            if (original->u1.Ordinal & IMAGE_ORDINAL_FLAG)
                continue;

            const auto* by_name = reinterpret_cast<PIMAGE_IMPORT_BY_NAME>(
                reinterpret_cast<BYTE*>(module) + original->u1.AddressOfData);
            if (_stricmp(reinterpret_cast<const char*>(by_name->Name), "ShellExecuteA") != 0)
                continue;

            DWORD old = 0;
            if (::VirtualProtect(&thunk->u1.Function, sizeof(ULONG_PTR), PAGE_READWRITE, &old))
            {
                thunk->u1.Function = reinterpret_cast<ULONG_PTR>(&noop_shell_execute_a);
                ::VirtualProtect(&thunk->u1.Function, sizeof(ULONG_PTR), old, &old);
            }
            return;
        }
    }
}

// ---------------------------------------------------------------------------
// Download-link recovery
//
// On "invalidver" the raw init reply carries the dashboard's download link,
// but the compiled library does not expose it in app_data.downloadLink. This
// repeats the init request and reads the "download" field straight from the
// JSON, exactly like the reference updater.
// ---------------------------------------------------------------------------

std::string fetch_download_url(const std::string& name, const std::string& owner,
                               const std::string& version)
{
    std::string body = "type=init";
    body += "&ver=" + http::url_encode(version);
    body += "&name=" + http::url_encode(name);
    body += "&ownerid=" + http::url_encode(owner);
    body += "&hash=&sessid=";

    const http::response reply = http::post_form(k_endpoint, body);
    if (!reply.ok)
        return {};

    try
    {
        const json document = json::parse(reply.body);
        return trim(read_string(document, "download"));
    }
    catch (const json::exception&)
    {
        return {};
    }
}
} // namespace

api::api()
{
    // Credentials from the KeyAuth dashboard, obfuscated with skCrypt exactly as
    // the original ProjectByEagle build did.
    //
    // skCrypt derives its key from __TIME__, so (a) it must wrap a string
    // literal rather than a pointer, and (b) MSVC warns that the build is not
    // reproducible from it. That warning is expected here and is scoped away.
#pragma warning(push)
#pragma warning(disable : 5048)
    owner_id_ = skCrypt("i7qfRYSEu2").decrypt();
    application_name_ = skCrypt("EAGLE").decrypt();
#pragma warning(pop)

    application_version_ = client_version;

    // The official client opens the dashboard website when a version update is
    // required; this launcher updates itself instead, so the browser call is
    // neutralised before the library is first used.
    patch_shell_execute();

    library_ = std::make_unique<KeyAuth::api>(application_name_, owner_id_, application_version_,
                                               std::string(k_endpoint), std::string());
}

api::~api() = default;

result api::translate()
{
    result outcome;
    outcome.ok = library_->response.success;
    outcome.message = trim(library_->response.message);

    // The dashboard's "invalidver" answer is the sole update trigger, matching
    // the official client. The compiled library does not fill
    // app_data.downloadLink, so the raw init reply is asked for the link.
    if (!outcome.ok && outcome.message == "invalidver")
    {
        outcome.update_required = true;
        outcome.download_url =
            fetch_download_url(application_name_, owner_id_, application_version_);
        if (outcome.download_url.empty())
            outcome.download_url = trim(library_->app_data.downloadLink);
    }

    user_.username = library_->user_data.username;
    user_.ip = library_->user_data.ip;
    user_.hwid = library_->user_data.hwid;
    user_.created_at = library_->user_data.createdate;
    user_.last_login = library_->user_data.lastlogin;

    return outcome;
}

result api::init()
{
    result outcome;

    if (owner_id_.size() != 10)
    {
        outcome.message = "KeyAuth owner id is not configured correctly.";
        return outcome;
    }

    library_->init();
    outcome = translate();
    if (outcome.ok)
        initialized_ = true;
    return outcome;
}

result api::license(const std::string& key)
{
    result outcome;
    if (!initialized_)
    {
        outcome.message = "The session has not been initialised.";
        return outcome;
    }
    if (key.empty())
    {
        outcome.message = "Enter a license key.";
        return outcome;
    }

    library_->license(key);
    return translate();
}

result api::check()
{
    result outcome;
    if (!initialized_)
    {
        outcome.message = "The session has not been initialised.";
        return outcome;
    }

    library_->check();
    return translate();
}

void api::logout()
{
    library_->logout();
    initialized_ = false;
    user_ = {};
}
} // namespace solace::security::keyauth
