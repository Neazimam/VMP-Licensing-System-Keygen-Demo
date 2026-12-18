# Auto update

Short answer: **the launcher updates itself.** When the KeyAuth dashboard's
version differs from the version this build reports, the launcher downloads the
build advertised in the dashboard's download link, replaces its own executable
and restarts — the same flow as the reference console updater.

## What triggers it

The KeyAuth dashboard for an app carries a **version** and a **download link**.
The launcher reports its own version on every start (`client_version` in
`src/loader/keyauth_client.h`). When the two disagree, KeyAuth answers the `init`
call with this instead of a session:

```json
{
  "success": false,
  "message": "invalidver",
  "download": "https://github.com/Neazimam/auto-update/releases/download/autoupdate/eagle.dll"
}
```

That response *is* the update signal. `keyauth_client.cpp` converts it into
`result::update_required` plus `result::download_url`, and `auth_service.cpp`
reacts by calling `updater::replace_self()` before doing anything else — the
licence is never even considered, because KeyAuth refuses every call until the
versions match again.

## What it does

Everything is in `src/loader/session.cpp` (`replace_self`):

1. **Downloads** the advertised build to `Solace.exe.new` beside the executable,
   with up to 3 attempts, 2 seconds apart. The transfer follows redirects, uses
   HTTP/1.1 with TCP keep-alive, and aborts if it stalls below 100 B/s for 30
   seconds.
2. **Sanity checks** the result: a transfer that "succeeded" but produced less
   than 1 KB is treated as an HTML error page rather than an executable, and is
   retried.
3. **Writes a swap script** to `%TEMP%\solace_update.bat`. It waits three
   seconds, deletes the old executable (retrying until this process has fully
   exited), moves the staged copy into place, restarts it and deletes itself.
4. **Launches the script hidden** — no console window flashes. The licence
   window meanwhile shows a spinner, the current stage and "Restarting..."; the
   process then exits so the swap can finish.

## Configuring it

Nothing in the code needs to change. Set the **version** and **download link**
on the KeyAuth dashboard:

| Dashboard field | Effect here |
| --- | --- |
| version | Must differ from `client_version` in `src/loader/keyauth_client.h` for an update to be offered. |
| download link | The new build of the launcher. It is downloaded and swapped in place of the running executable, so upload the complete new `Solace.exe` here. |

To change the version this build reports, edit one line in
`src/loader/keyauth_client.h`:

```cpp
inline constexpr const char* client_version = "1.1";
```

To test the flow without shipping: set the dashboard version to something other
than `1.1`, put a `Solace.exe` build behind the download link, and start the
launcher — it should show the update screen, swap itself and come back.

## The old payload deployment

`updater::deploy_payload()` (also in `session.cpp`) still exists: it downloads
the advertised file *beside* the executable without touching the launcher. It is
no longer part of the authentication flow — a mismatched version now always
means a self-update — but it remains available if you ever want to ship a side
payload. `SOLACE_FORCE_PAYLOAD=1` only affects that legacy path.

## The KeyAuth library

Authentication runs through the official compiled KeyAuth client
(`thirdparty/keyauth/auth.hpp` + `library_x64.lib`; see
`thirdparty/keyauth/lib/x64/README.md` for where the `.lib` goes). Two things in
`keyauth_client.cpp` adapt it to this launcher:

* **ShellExecuteA is patched out** before the first call, so the library can
  never open a browser when a version update is required — this launcher
  updates itself instead.
* **The download link is recovered from the raw `type=init` reply**, because the
  compiled library does not expose it in `app_data.downloadLink`.
