# Solace

A frameless Windows launcher built with C++20, Dear ImGui, and DirectX 11. It verifies
a KeyAuth licence, keeps the dashboard's advertised payload current, and then shows a
main window.

## Configuration first

Almost everything you would want to change is in one file:

**`src/loader/app_config.h`**

| Setting | What it does |
| --- | --- |
| `license_key` | Leave `""` to show the licence screen. Put a key here to skip the screen entirely: the app shows a loading circle, redeems the key automatically, and opens the main window on success. |
| `main_window_width` / `_height` | Size of the main window in logical pixels. Currently 400 × 250. |
| `licence_window_width` | Width of the licence screen and the loading window. |
| `window_rounding` | Corner rounding of both windows. |

## The two screens

Both are always centred on the monitor they are on, and both can be dragged by an
empty part of the window and closed with the **X** in the top-right corner.

| File | Screen |
| --- | --- |
| `src/loader/auth_gate.cpp` | The licence screen, and the loading window used when a key is hardcoded |
| **`src/loader/mainui.cpp`** | **The main window. Edit this file to build your interface.** |

`mainui.cpp` is standalone on purpose: `px()` for DPI scaling, every theme colour, the
font accessors, `draw_text`/`draw_text_wrapped`, `rounded_panel::draw`, `icons::draw`
and the `mo::` animation helpers are all already in scope, and its header comment lists
them.

## Project layout

```text
src/loader/            application and platform
  app_config.h           <- the settings above
  app.cpp/.h             frame entry: picks the licence screen or the main window
  auth_gate.cpp/.h       the licence screen and the hardcoded-key loading window
  mainui.cpp/.h          the main window  <- edit this
  chrome.cpp/.h          the frameless close button and the loading spinner
  auth_service.cpp/.h    the KeyAuth session, on a worker thread
  keyauth_client.cpp/.h  the official KeyAuth client (auth.hpp + library_x64.lib)
  session.cpp            session file and the updater
  session_store.h        session file API
  updater.h              auto-update API
  desktop_app.cpp/.h     the bootstrap and the frame loop
  win32_window.cpp/.h    the frameless Win32 window (and centring)
  d3d11_renderer.cpp/.h  the Direct3D 11 device and swap chain
  diagnostics / environment / product_info / brand
  assets (asset_io, avatars, images), dx11_helpers, snapshot
  geist_data.cpp/.h      embedded font byte array
src/ui/                the drawing foundation
  controls/              caret, form controls
  foundation/            primitives, theme, icons, SVG, typography, motion
docs/auto-update.md    how the auto-update step works
scripts/               build and verification tools
thirdparty/            bundled dependencies, including a ready-built x64 libcurl
```

## Build

Requirements: Windows 10 or 11 and Visual Studio 2022 with Desktop development with C++.

```powershell
.\scripts\build.ps1 -Configuration Release
```

or open `Solace.sln`. The executable lands in `Release/Solace.exe`.

`scripts/verify-source-layout.ps1` runs first and checks that every file on disk is
listed in both `Solace.vcxproj` and `Solace.vcxproj.filters`, and that every quoted
include resolves.

## Behaviour

- **Close**: the **X** in the top-right corner closes either window. Drag an empty part
  of a window to move it. `Escape` exits once signed in.
- **Centring**: both windows are re-centred every frame on the monitor they occupy,
  using that monitor's work area so they clear the taskbar.
- **Licence**: the client sends version `1.1` to KeyAuth. It must match the dashboard,
  or the server answers `invalidver` and the launcher treats that as a mandatory update.
- **Hardware id**: computed by the official KeyAuth client library, so keys stay
  bound to a machine.
- **Session**: the licence is validated once, then re-checked every 20 seconds. The
  watchdog only runs after a successful sign-in, because KeyAuth rejects `check`
  beforehand. Deleting `session.dat` beside the executable signs the user out.
- **Auto update**: see [docs/auto-update.md](docs/auto-update.md). In short, the
  dashboard's `invalidver` reply triggers a self-update: the advertised build is
  downloaded, the launcher executable is replaced by a hidden swap script and the
  app restarts.

### Environment variables

| Variable | Effect |
| --- | --- |
| `SOLACE_FORCE_PAYLOAD=1` | Re-download the payload even if one is present. |
| `SOLACE_VERBOSE=1` | Log raw KeyAuth replies. They carry session and account details, so they are off by default. |
| `THEME=light` | Start in the light theme. |

## Dependencies

Everything needed to build is vendored, including an x64 static libcurl (8.11.0,
Schannel TLS, `/MT`) in `thirdparty/curl`. See `THIRD_PARTY_NOTICES.md` for licences.

Authentication runs through the official compiled KeyAuth client: the class is declared
in `thirdparty/keyauth/auth.hpp` and implemented in `library_x64.lib`, which you place
in `thirdparty/keyauth/lib/x64` (see that folder's README). Credentials live in
`keyauth_client.cpp` as `skCrypt`-obfuscated literals. Obfuscation is not encryption:
anyone holding the binary can recover them.

## Credits

Created by [Pondot](https://github.com/poncippg-spec). MIT License, see [LICENSE](LICENSE).
