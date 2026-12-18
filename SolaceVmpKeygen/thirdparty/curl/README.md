# libcurl (x64) — bundled

This folder contains an x64 static libcurl already built for this project:

    thirdparty/curl/include/curl/*.h     curl 8.11.0 public headers
    thirdparty/curl/lib/x64/libcurl.lib  static library, Schannel TLS, /MT CRT

The project links it automatically. It was produced with:

    git clone --depth 1 --branch curl-8_11_0 https://github.com/curl/curl
    cmake -B build -A x64 ^
          -DCURL_STATICLIB=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_CURL_EXE=OFF ^
          -DBUILD_EXAMPLES=OFF -DBUILD_TESTING=OFF ^
          -DCURL_USE_SCHANNEL=ON -DCURL_USE_OPENSSL=OFF ^
          -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF ^
          -DUSE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF ^
          -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_LDAPS=ON ^
          -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreaded
    cmake --build build --config Release

Schannel is used instead of OpenSSL so no CA bundle, Perl, or NASM is required.
The CRT must match the configuration: /MT for Release, /MTd for Debug.

To rebuild it yourself, repeat the commands above and copy the resulting
`lib/Release/libcurl.lib` plus `include/curl/*.h` back into this folder.
