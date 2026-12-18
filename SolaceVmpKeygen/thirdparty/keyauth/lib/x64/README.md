# KeyAuth compiled library

Put your `library_x64.lib` in this folder. The project links it from here (see
the `library_x64.lib` entry in `Solace.vcxproj`), so the build works on any
machine without hardcoded paths.

## Where to get it

- The official KeyAuth C++ example ships the compiled library:
  https://github.com/KeyAuth/KeyAuth-CPP-Example (the `.lib` is in the `x64/lib`
  folder of that repository).
- Its source lives at https://github.com/KeyAuth/keyauth-cpp-library if you
  prefer to build your own.

If you already have the "Keyauth SDK" folder (for example `D:\Keyauth SDK\x64`),
just copy `library_x64.lib` from there into this folder.

## Notes

- The header that goes with the library is already vendored at
  `thirdparty/keyauth/auth.hpp`; nothing else is needed.
- The official library is built against the release CRT (`/MT`). This project's
  Release configuration also uses `/MT`, so they match. A Debug build (`/MTd`)
  can fail with LNK2038 ("Mismatch detected for RuntimeLibrary") — if that
  happens, build Release, or switch the Debug runtime library to
  MultiThreaded (`/MT`) under Properties, C/C++, Code Generation.
- The library expects statically linked libcurl with `CURL_STATICLIB` defined —
  both are already configured in this project (`thirdparty/curl`).
