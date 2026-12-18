// FastLicense.h - fast native verifier for VMProtect RSA-3072 licensing serials.
//
// A VMProtect serial is a base64-encoded RSA-3072 signature (PKCS#1 v1.5 block
// type 1: 00 02 <nonzero padding> 00 <payload>) over a block-structured payload:
//   block 1    version         1 byte (must be 1)
//   block 2    user name       len + bytes
//   block 3    e-mail          len + bytes
//   block 4    hardware id     len + raw HWID bytes (VMProtectGetCurrentHWID is base64)
//   block 5    expiry date     day, month, year_lo, year_hi
//   block 6    time limit      1 byte minutes (not supported by this verifier)
//   block 7    product code    8 bytes
//   block 8    user data       len + bytes
//   block 9    max build       4 bytes
//   block 255  checksum        4 bytes = SHA-1(payload so far)[0..3] reversed
//
// The public RSA operation is done with Montgomery arithmetic (e = 65537) and
// the checksum with CNG SHA-1. That takes well under a millisecond, unlike
// VMProtectSetSerialNumber() which runs inside the protector's VM (~2 seconds
// for RSA-3072).
//
// The key material below must match the <LicenseManager> element in
// Test.exe.vmp (product code + RSA modulus); the serials are produced by
// "VMP Keygen.exe" or the VMProtect web license manager.
#pragma once

#include <windows.h>
#include <bcrypt.h>

#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace fastlic
{

enum class Status
{
    Ok,
    Invalid,               // bad base64/size, bad RSA block, or wrong product code
    Corrupted,             // malformed payload blocks or checksum mismatch
    HwidMismatch,          // serial is for another computer
    Expired,               // expiry date is before today
    TimeLimitUnsupported,  // serial carries a running-time (trial minutes) limit
};

struct Result
{
    Status status = Status::Invalid;
    std::string name;
    std::uint16_t year = 0;
    std::uint8_t month = 0;
    std::uint8_t day = 0;
    bool hasTimeLimit = false;
};

namespace detail
{

constexpr int kRsaBytes = 384;
constexpr int kLimbs = kRsaBytes / 4;
using u32 = std::uint32_t;
using u64 = std::uint64_t;

// RSA-3072 public modulus (big-endian), from Test.exe.vmp <LicenseManager Modulus="...">
static const unsigned char kRsaModulus[kRsaBytes] = {
    0xd8, 0x31, 0xd1, 0x1d, 0x25, 0xe7, 0x4a, 0xbb, 0xb4, 0x27, 0xfc, 0x25, 0xdf, 0x16, 0xa5, 0x32,
    0xbe, 0xf4, 0x68, 0x84, 0x8b, 0x24, 0xea, 0xc1, 0x33, 0x22, 0xc7, 0x10, 0x1c, 0x52, 0x85, 0xed,
    0xb2, 0x6b, 0x32, 0xc6, 0x84, 0x8f, 0x9a, 0x57, 0xcd, 0xa7, 0x8c, 0x0f, 0xda, 0x69, 0xa9, 0xca,
    0xac, 0x98, 0xbf, 0xdc, 0x7e, 0x93, 0x15, 0xd5, 0x54, 0xdc, 0xb7, 0x54, 0xbc, 0xe4, 0x06, 0x5c,
    0xe4, 0x36, 0x32, 0x00, 0x82, 0x68, 0x5f, 0x09, 0x90, 0x07, 0xf3, 0x20, 0x31, 0x43, 0x83, 0x7a,
    0x01, 0x94, 0xe3, 0xd5, 0xb8, 0xb5, 0x06, 0x13, 0x6f, 0x20, 0x23, 0xe9, 0x25, 0xa6, 0x41, 0x82,
    0x7a, 0xb4, 0x1c, 0x9b, 0x28, 0xf7, 0xd0, 0xfd, 0x65, 0xa5, 0xdc, 0x5b, 0x49, 0x5a, 0x0a, 0xf1,
    0x04, 0x5d, 0xf5, 0x5c, 0x68, 0x71, 0x3a, 0xf5, 0xca, 0xc8, 0x7c, 0xec, 0x60, 0x93, 0xdb, 0x99,
    0x01, 0x2e, 0x0e, 0x5e, 0x55, 0xec, 0x2e, 0x50, 0xf4, 0xbf, 0x8e, 0xfe, 0x24, 0xd8, 0x95, 0xf0,
    0x13, 0x5c, 0x5b, 0x29, 0xea, 0xa4, 0xc4, 0x33, 0x0f, 0x3f, 0x4d, 0xfb, 0x70, 0xd8, 0x85, 0x5e,
    0x73, 0xcb, 0xc5, 0x35, 0xa1, 0x5e, 0xa7, 0x8b, 0xd5, 0xbd, 0x9b, 0xad, 0x5f, 0x5d, 0xc4, 0xc6,
    0xe1, 0x06, 0x06, 0xa7, 0xbd, 0x64, 0x29, 0x28, 0x1a, 0x07, 0x7a, 0x13, 0x46, 0xe2, 0x66, 0x60,
    0x5b, 0x26, 0x92, 0x48, 0xfd, 0xf4, 0xe5, 0x7c, 0xcc, 0x41, 0x88, 0x9e, 0x58, 0x91, 0xcf, 0x6e,
    0x57, 0xd4, 0x74, 0xc9, 0x07, 0x2d, 0x86, 0x9f, 0x25, 0x0e, 0x07, 0xd4, 0xde, 0x54, 0x92, 0x61,
    0x94, 0x58, 0x0f, 0x18, 0x36, 0xc3, 0x0f, 0x49, 0x48, 0xee, 0x27, 0x6f, 0x2f, 0xf2, 0x06, 0x20,
    0x68, 0xfb, 0xe3, 0xe9, 0x93, 0xd0, 0x56, 0x18, 0x0e, 0x6d, 0x9c, 0x69, 0x27, 0x43, 0x0b, 0xec,
    0x48, 0xa9, 0xff, 0x1b, 0x61, 0x68, 0x72, 0x18, 0x56, 0xeb, 0x9e, 0xa3, 0xe0, 0xa0, 0x60, 0x22,
    0xbe, 0x6e, 0x11, 0xd7, 0x55, 0x01, 0x04, 0x7b, 0x1b, 0xf3, 0x80, 0xe1, 0x85, 0xe2, 0x0c, 0xb6,
    0x4c, 0xfc, 0x91, 0x60, 0xbd, 0x0c, 0xc6, 0xab, 0x73, 0x0e, 0x2e, 0x8f, 0x2b, 0xc1, 0x2b, 0x88,
    0xc4, 0x4a, 0x5d, 0x0d, 0x45, 0xbd, 0xf3, 0xe8, 0x92, 0x32, 0x44, 0xfc, 0xca, 0xd9, 0x23, 0x6c,
    0xec, 0xd2, 0xbd, 0x4c, 0xd2, 0x0c, 0x4d, 0x24, 0xaf, 0xa9, 0x09, 0x25, 0x8a, 0x07, 0x65, 0xf6,
    0x98, 0x88, 0x30, 0x67, 0x2d, 0xb3, 0x8b, 0x51, 0x17, 0xed, 0xbb, 0xbe, 0x89, 0x07, 0x51, 0x81,
    0x33, 0x91, 0xb0, 0x2d, 0xe4, 0x9c, 0xd0, 0xcb, 0x26, 0x46, 0xb5, 0xb7, 0xe6, 0xb1, 0xdd, 0x0b,
    0x31, 0xae, 0x65, 0x2b, 0xdd, 0x3c, 0xa9, 0x70, 0xa3, 0xb1, 0x03, 0x51, 0x58, 0xe7, 0x7c, 0xe9
};

// Product code bytes (base64 "vau7piKNt2Q="), from <LicenseManager ProductCode="...">
static const unsigned char kProductCode[8] = { 0xbd, 0xab, 0xbb, 0xa6, 0x22, 0x8d, 0xb7, 0x64 };

inline bool Sha1(const std::uint8_t* data, std::size_t len, std::uint8_t out[20])
{
    BCRYPT_ALG_HANDLE alg = nullptr;
    if (!BCRYPT_SUCCESS(BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA1_ALGORITHM, nullptr, 0)))
        return false;
    DWORD objLen = 0, cb = 0;
    bool ok = BCRYPT_SUCCESS(BCryptGetProperty(alg, BCRYPT_OBJECT_LENGTH, reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen), &cb, 0));
    std::vector<std::uint8_t> obj(ok ? objLen : 0);
    BCRYPT_HASH_HANDLE hash = nullptr;
    if (ok) ok = BCRYPT_SUCCESS(BCryptCreateHash(alg, &hash, obj.data(), objLen, nullptr, 0, 0));
    if (ok) ok = BCRYPT_SUCCESS(BCryptHashData(hash, const_cast<PUCHAR>(data), static_cast<ULONG>(len), 0));
    if (ok) ok = BCRYPT_SUCCESS(BCryptFinishHash(hash, out, 20, 0));
    if (hash) BCryptDestroyHash(hash);
    BCryptCloseAlgorithmProvider(alg, 0);
    return ok;
}

inline bool Base64Decode(const std::string& in, std::vector<std::uint8_t>& out)
{
    out.clear();
    u32 acc = 0;
    int bits = 0;
    bool pad = false;
    for (char ch : in)
    {
        if (ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n') continue;
        if (ch == '=') { pad = true; continue; }
        int v;
        if (ch >= 'A' && ch <= 'Z') v = ch - 'A';
        else if (ch >= 'a' && ch <= 'z') v = ch - 'a' + 26;
        else if (ch >= '0' && ch <= '9') v = ch - '0' + 52;
        else if (ch == '+') v = 62;
        else if (ch == '/') v = 63;
        else return false;
        if (pad) return false;
        acc = (acc << 6) | static_cast<u32>(v);
        bits += 6;
        if (bits >= 8)
        {
            bits -= 8;
            out.push_back(static_cast<std::uint8_t>(acc >> bits));
        }
    }
    if (bits > 0 && (acc & ((1u << bits) - 1u)) != 0) return false;
    return true;
}

struct Mont
{
    u32 mod[kLimbs];
    u32 r2[kLimbs];
    u32 n0inv;
};

inline Mont MakeMont()
{
    Mont c{};
    // Modulus is big-endian; limb 0 is the least significant 32-bit word.
    for (int i = 0; i < kLimbs; ++i)
    {
        const unsigned char* p = kRsaModulus + kRsaBytes - 4 - 4 * i;
        c.mod[i] = (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) |
                   (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }
    // n0inv = -mod[0]^-1 mod 2^32 (mod is odd)
    u32 inv = 1;
    for (int k = 0; k < 5; ++k)
        inv *= 2u - c.mod[0] * inv;
    c.n0inv = 0u - inv;

    // R2 = 2^(2 * 32 * kLimbs) mod n, by repeated modular doubling.
    u32 v[kLimbs] = {};
    v[0] = 1;
    for (int step = 0; step < 2 * 32 * kLimbs; ++step)
    {
        u32 carry = 0;
        for (int j = 0; j < kLimbs; ++j)
        {
            const u32 nv = (v[j] << 1) | carry;
            carry = v[j] >> 31;
            v[j] = nv;
        }
        bool ge = carry != 0;
        if (!ge)
        {
            ge = true;
            for (int j = kLimbs - 1; j >= 0; --j)
            {
                if (v[j] != c.mod[j]) { ge = v[j] > c.mod[j]; break; }
            }
        }
        if (ge)
        {
            u64 borrow = 0;
            for (int j = 0; j < kLimbs; ++j)
            {
                const u64 d = static_cast<u64>(v[j]) - c.mod[j] - borrow;
                v[j] = static_cast<u32>(d);
                borrow = (d >> 63) & 1u;
            }
        }
    }
    std::memcpy(c.r2, v, sizeof(v));
    return c;
}

inline const Mont& Ctx()
{
    static const Mont ctx = MakeMont();
    return ctx;
}

// r = a * b * R^-1 mod n (CIOS Montgomery multiplication), a, b < n.
inline void MontMul(const Mont& c, const u32* a, const u32* b, u32* r)
{
    u32 t[kLimbs + 2] = {};
    for (int i = 0; i < kLimbs; ++i)
    {
        u64 carry = 0;
        for (int j = 0; j < kLimbs; ++j)
        {
            const u64 uv = static_cast<u64>(t[j]) + static_cast<u64>(a[j]) * b[i] + carry;
            t[j] = static_cast<u32>(uv);
            carry = uv >> 32;
        }
        u64 uv = static_cast<u64>(t[kLimbs]) + carry;
        t[kLimbs] = static_cast<u32>(uv);
        t[kLimbs + 1] = static_cast<u32>(uv >> 32);

        const u32 m = t[0] * c.n0inv;
        uv = static_cast<u64>(t[0]) + static_cast<u64>(m) * c.mod[0];
        u64 carry2 = uv >> 32;
        for (int j = 1; j < kLimbs; ++j)
        {
            uv = static_cast<u64>(t[j]) + static_cast<u64>(m) * c.mod[j] + carry2;
            t[j - 1] = static_cast<u32>(uv);
            carry2 = uv >> 32;
        }
        uv = static_cast<u64>(t[kLimbs]) + carry2;
        t[kLimbs - 1] = static_cast<u32>(uv);
        t[kLimbs] = t[kLimbs + 1] + static_cast<u32>(uv >> 32);
        t[kLimbs + 1] = 0;
    }
    // t may be in [n, 2n): subtract n once if t >= n.
    bool ge = t[kLimbs] != 0;
    if (!ge)
    {
        ge = true;
        for (int j = kLimbs - 1; j >= 0; --j)
        {
            if (t[j] != c.mod[j]) { ge = t[j] > c.mod[j]; break; }
        }
    }
    if (ge)
    {
        u64 borrow = 0;
        for (int j = 0; j < kLimbs; ++j)
        {
            const u64 d = static_cast<u64>(t[j]) - c.mod[j] - borrow;
            t[j] = static_cast<u32>(d);
            borrow = (d >> 63) & 1u;
        }
    }
    std::memcpy(r, t, kLimbs * sizeof(u32));
}

// out = sig^65537 mod n (big-endian, kRsaBytes each). sig must be < n.
inline bool RsaPublic(const std::uint8_t* sig, std::uint8_t* out)
{
    const Mont& c = Ctx();
    u32 x[kLimbs];
    for (int i = 0; i < kLimbs; ++i)
    {
        const std::uint8_t* p = sig + kRsaBytes - 4 - 4 * i;
        x[i] = (static_cast<u32>(p[0]) << 24) | (static_cast<u32>(p[1]) << 16) |
               (static_cast<u32>(p[2]) << 8) | static_cast<u32>(p[3]);
    }
    bool less = false;
    for (int i = kLimbs - 1; i >= 0; --i)
    {
        if (x[i] != c.mod[i]) { less = x[i] < c.mod[i]; break; }
    }
    if (!less) return false;

    u32 xm[kLimbs], acc[kLimbs], one[kLimbs] = {};
    one[0] = 1;
    MontMul(c, x, c.r2, xm);    // x in Montgomery form
    MontMul(c, one, c.r2, acc); // 1 in Montgomery form
    for (int bit = 16; bit >= 0; --bit)
    {
        u32 tmp[kLimbs];
        MontMul(c, acc, acc, tmp);
        std::memcpy(acc, tmp, sizeof(tmp));
        if ((65537u >> bit) & 1u)
        {
            MontMul(c, acc, xm, tmp);
            std::memcpy(acc, tmp, sizeof(tmp));
        }
    }
    u32 plain[kLimbs];
    MontMul(c, acc, one, plain);
    for (int i = 0; i < kLimbs; ++i)
    {
        std::uint8_t* p = out + kRsaBytes - 4 - 4 * i;
        p[0] = static_cast<std::uint8_t>(plain[i] >> 24);
        p[1] = static_cast<std::uint8_t>(plain[i] >> 16);
        p[2] = static_cast<std::uint8_t>(plain[i] >> 8);
        p[3] = static_cast<std::uint8_t>(plain[i]);
    }
    return true;
}

} // namespace detail

// Verifies a base64 VMProtect serial against the embedded product key and
// public modulus, the machine HWID (VMProtectGetCurrentHWID base64 string) and
// today's local date.
inline Status VerifySerial(const std::string& serialB64, const std::string& hwidB64,
                           const SYSTEMTIME& now, Result& res)
{
    using namespace detail;
    res = Result{};

    std::vector<std::uint8_t> sig;
    if (!Base64Decode(serialB64, sig) || static_cast<int>(sig.size()) != kRsaBytes)
        return Status::Invalid;

    std::uint8_t block[kRsaBytes];
    if (!RsaPublic(sig.data(), block)) return Status::Invalid;
    // PKCS#1 v1.5 block type 1: 00 02 <at least 8 nonzero bytes> 00 <payload>
    if (block[0] != 0x00 || block[1] != 0x02) return Status::Invalid;
    int sep = -1;
    for (int i = 2; i < kRsaBytes; ++i)
    {
        if (block[i] == 0x00) { sep = i; break; }
    }
    if (sep < 10) return Status::Invalid;

    const std::uint8_t* data = block + sep + 1;
    const int dataLen = kRsaBytes - sep - 1;

    bool gotChecksum = false, checksumOk = false, productOk = false, versionOk = false;
    std::vector<std::uint8_t> hwid;
    int i = 0;
    while (i < dataLen)
    {
        const std::uint8_t id = data[i++];
        if (id == 1)
        {
            if (i >= dataLen) return Status::Corrupted;
            versionOk = data[i++] == 1;
        }
        else if (id == 2 || id == 3 || id == 4 || id == 8)
        {
            if (i >= dataLen) return Status::Corrupted;
            const int len = data[i++];
            if (i + len > dataLen) return Status::Corrupted;
            if (id == 2) res.name.assign(reinterpret_cast<const char*>(data + i), static_cast<std::size_t>(len));
            else if (id == 4) hwid.assign(data + i, data + i + len);
            i += len;
        }
        else if (id == 5)
        {
            if (i + 4 > dataLen) return Status::Corrupted;
            res.day = data[i];
            res.month = data[i + 1];
            res.year = static_cast<std::uint16_t>(data[i + 2] | (data[i + 3] << 8));
            i += 4;
            if (res.month < 1 || res.month > 12 || res.day < 1 || res.day > 31)
                return Status::Corrupted;
        }
        else if (id == 6)
        {
            if (i >= dataLen) return Status::Corrupted;
            ++i; // running-time limit in minutes
            res.hasTimeLimit = true;
        }
        else if (id == 7)
        {
            if (i + 8 > dataLen) return Status::Corrupted;
            productOk = std::memcmp(data + i, kProductCode, 8) == 0;
            i += 8;
        }
        else if (id == 9)
        {
            if (i + 4 > dataLen) return Status::Corrupted;
            i += 4;
        }
        else if (id == 255)
        {
            if (i + 4 > dataLen) return Status::Corrupted;
            std::uint8_t dig[20];
            if (!Sha1(data, static_cast<std::size_t>(i - 1), dig)) return Status::Corrupted;
            // stored reversed: h[3], h[2], h[1], h[0]
            checksumOk = data[i] == dig[3] && data[i + 1] == dig[2] &&
                         data[i + 2] == dig[1] && data[i + 3] == dig[0];
            gotChecksum = true;
            break;
        }
        else
        {
            return Status::Corrupted;
        }
    }
    if (!gotChecksum) return Status::Corrupted;
    if (!checksumOk) return Status::Corrupted;
    if (!versionOk || !productOk || hwid.empty()) return Status::Invalid;

    // HWID: serial stores raw bytes; VMProtectGetCurrentHWID() returns base64.
    std::vector<std::uint8_t> cur;
    if (!Base64Decode(hwidB64, cur) || cur != hwid) return Status::HwidMismatch;

    if (res.hasTimeLimit) return Status::TimeLimitUnsupported;

    // Valid through the expiry date (inclusive).
    if (res.year < now.wYear ||
        (res.year == now.wYear && (res.month < now.wMonth ||
        (res.month == now.wMonth && res.day < now.wDay))))
        return Status::Expired;

    res.status = Status::Ok;
    return Status::Ok;
}

} // namespace fastlic
