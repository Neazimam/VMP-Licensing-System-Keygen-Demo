// Test.cpp - PC information console app.
//
// Prints system / firmware / hardware / identifier / software details for the
// local machine. Also prints the VMProtect Hardware ID: an UNPROTECTED build
// returns the placeholder "myhwid"; protect this EXE with VMProtect (like
// HwidFetcher) to get the real HWID.
//
// Usage:
//   Test.exe                    prints everything, waits for Enter at the end;
//                               when no valid licence is present it prompts for
//                               this machine's HWID + a licence key, then saves it
//   Test.exe --no-pause         no activation prompt and no final pause (scripts)
//   Test.exe --no-pause --time  also prints license-gate/startup timings

#define _WIN32_WINNT 0x0A00
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX

#include <winsock2.h>
#include <windows.h>
#include <winioctl.h>
#include <iphlpapi.h>
#include <ws2tcpip.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "VMProtectSDK.h"
#include "FastLicense.h"

#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "iphlpapi.lib")
#pragma comment(lib, "ws2_32.lib")

namespace
{

std::string W2U(const std::wstring& w)
{
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string s((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), s.data(), n, nullptr, nullptr);
    return s;
}

std::wstring U2W(const std::string& s)
{
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), nullptr, 0);
    if (n <= 0) return {};
    std::wstring w((size_t)n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), (int)s.size(), w.data(), n);
    return w;
}

std::wstring Trim(std::wstring s)
{
    while (!s.empty() && (s.back() == L' ' || s.back() == L'\t' || s.back() == L'\r' || s.back() == L'\n'))
        s.pop_back();
    while (!s.empty() && (s.front() == L' ' || s.front() == L'\t'))
        s.erase(s.begin());
    return s;
}

std::wstring RegStr(HKEY root, const std::wstring& sub, const wchar_t* name, REGSAM view = KEY_WOW64_64KEY)
{
    HKEY h = nullptr;
    if (RegOpenKeyExW(root, sub.c_str(), 0, KEY_READ | view, &h) != ERROR_SUCCESS)
        return {};
    DWORD type = 0, cb = 0;
    std::wstring out;
    if (RegQueryValueExW(h, name, nullptr, &type, nullptr, &cb) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
    {
        std::vector<wchar_t> buf(cb / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(h, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &cb) == ERROR_SUCCESS)
        {
            out.assign(buf.data());
            if (type == REG_EXPAND_SZ)
            {
                wchar_t exp[MAX_PATH * 2] = {};
                DWORD n = ExpandEnvironmentStringsW(out.c_str(), exp, ARRAYSIZE(exp));
                if (n > 0 && n <= ARRAYSIZE(exp)) out.assign(exp);
            }
        }
    }
    RegCloseKey(h);
    return Trim(out);
}

bool RegDword(HKEY root, const std::wstring& sub, const wchar_t* name, DWORD& value, REGSAM view = KEY_WOW64_64KEY)
{
    HKEY h = nullptr;
    if (RegOpenKeyExW(root, sub.c_str(), 0, KEY_READ | view, &h) != ERROR_SUCCESS)
        return false;
    DWORD type = 0, cb = sizeof(DWORD), v = 0;
    bool ok = RegQueryValueExW(h, name, nullptr, &type, reinterpret_cast<LPBYTE>(&v), &cb) == ERROR_SUCCESS && type == REG_DWORD;
    RegCloseKey(h);
    if (ok) value = v;
    return ok;
}

std::wstring RegStrDirect(HKEY h, const wchar_t* name)
{
    DWORD type = 0, cb = 0;
    std::wstring out;
    if (RegQueryValueExW(h, name, nullptr, &type, nullptr, &cb) == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
    {
        std::vector<wchar_t> buf(cb / sizeof(wchar_t) + 1, L'\0');
        if (RegQueryValueExW(h, name, nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &cb) == ERROR_SUCCESS)
            out.assign(buf.data());
    }
    return Trim(out);
}

void Line(const char* key, const std::string& value, const char* note = nullptr)
{
    if (value.empty())
    {
        std::printf("  %-20s: (not available)\n", key);
        return;
    }
    if (note)
        std::printf("  %-20s: %s  %s\n", key, value.c_str(), note);
    else
        std::printf("  %-20s: %s\n", key, value.c_str());
}

void Section(const char* title)
{
    std::printf("\n[%s]\n", title);
}

std::string FormatBytes(unsigned long long bytes)
{
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%.1f GB", (double)bytes / (1024.0 * 1024.0 * 1024.0));
    return buf;
}

std::string OsVersion()
{
    const std::wstring cv = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    std::wstring name = RegStr(HKEY_LOCAL_MACHINE, cv, L"ProductName");
    std::wstring disp = RegStr(HKEY_LOCAL_MACHINE, cv, L"DisplayVersion");
    std::wstring build = RegStr(HKEY_LOCAL_MACHINE, cv, L"CurrentBuildNumber");
    DWORD ubr = 0;
    RegDword(HKEY_LOCAL_MACHINE, cv, L"UBR", ubr);

    std::string s = W2U(name);
    if (!disp.empty()) s += " " + W2U(disp);
    if (!build.empty())
    {
        s += " (build " + W2U(build);
        if (ubr) s += "." + std::to_string(ubr);
        s += ")";
    }
    return s;
}

std::string Uptime()
{
    ULONGLONG ms = GetTickCount64();
    ULONGLONG sec = ms / 1000;
    ULONGLONG d = sec / 86400, h = (sec % 86400) / 3600, m = (sec % 3600) / 60;
    char buf[64];
    std::snprintf(buf, sizeof(buf), "%llud %02lluh %02llum", d, h, m);
    return buf;
}

std::string FirmwareType()
{
    FIRMWARE_TYPE ft = FirmwareTypeUnknown;
    if (!GetFirmwareType(&ft)) return "Unknown";
    switch (ft)
    {
    case FirmwareTypeBios:   return "Legacy BIOS";
    case FirmwareTypeUefi:   return "UEFI";
    case FirmwareTypeMax:    break;
    default:                 break;
    }
    return "Unknown";
}

std::string SecureBootState()
{
    DWORD v = 0;
    if (RegDword(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Control\\SecureBoot\\State", L"UEFISecureBootEnabled", v))
        return v ? "Enabled" : "Disabled";
    return "Not available (legacy BIOS or unsupported)";
}

std::string CpuName()
{
    return W2U(RegStr(HKEY_LOCAL_MACHINE, L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString"));
}

unsigned PhysicalCoreCount()
{
    DWORD len = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &len);
    if (len == 0) return 0;
    std::vector<BYTE> buf(len);
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data()), &len))
        return 0;
    unsigned count = 0;
    DWORD off = 0;
    while (off < len)
    {
        auto* e = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(buf.data() + off);
        ++count;
        off += e->Size;
    }
    return count;
}

std::vector<std::wstring> GpuNames()
{
    std::vector<std::wstring> out;
    const std::wstring cls = L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}";
    HKEY h = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, cls.c_str(), 0, KEY_READ | KEY_WOW64_64KEY, &h) != ERROR_SUCCESS)
        return out;

    for (DWORD i = 0;; ++i)
    {
        wchar_t subName[64] = {};
        DWORD cch = ARRAYSIZE(subName);
        if (RegEnumKeyExW(h, i, subName, &cch, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
            break;
        HKEY sh = nullptr;
        if (RegOpenKeyExW(h, subName, 0, KEY_READ, &sh) == ERROR_SUCCESS)
        {
            std::wstring desc = RegStrDirect(sh, L"DriverDesc");
            RegCloseKey(sh);
            if (!desc.empty() && std::find(out.begin(), out.end(), desc) == out.end())
                out.push_back(desc);
        }
    }
    RegCloseKey(h);
    return out;
}

std::wstring DiskModel(wchar_t letter)
{
    wchar_t vol[8] = { L'\\', L'\\', L'.', L'\\', letter, L':', 0, 0 };
    HANDLE h = CreateFileW(vol, 0, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE)
        return {};

    std::vector<BYTE> buf(1024, 0);
    STORAGE_PROPERTY_QUERY q = {};
    q.PropertyId = StorageDeviceProperty;
    q.QueryType = PropertyStandardQuery;
    DWORD ret = 0;
    std::wstring model;
    if (DeviceIoControl(h, IOCTL_STORAGE_QUERY_PROPERTY, &q, sizeof(q), buf.data(), (DWORD)buf.size(), &ret, nullptr))
    {
        auto* d = reinterpret_cast<STORAGE_DEVICE_DESCRIPTOR*>(buf.data());
        if (d->ProductIdOffset && d->ProductIdOffset < buf.size())
        {
            const char* p = reinterpret_cast<const char*>(buf.data() + d->ProductIdOffset);
            int n = MultiByteToWideChar(CP_ACP, 0, p, -1, nullptr, 0);
            if (n > 1)
            {
                model.resize((size_t)n);
                MultiByteToWideChar(CP_ACP, 0, p, -1, model.data(), n); // n includes NUL
                model.resize((size_t)n - 1);
            }
        }
    }
    CloseHandle(h);
    return Trim(model);
}

void PrintDisks()
{
    DWORD mask = GetLogicalDrives();
    bool any = false;
    for (wchar_t letter = L'A'; letter <= L'Z'; ++letter)
    {
        if (!(mask & (1u << (letter - L'A')))) continue;
        wchar_t root[4] = { letter, L':', L'\\', 0 };
        if (GetDriveTypeW(root) != DRIVE_FIXED) continue;

        wchar_t label[MAX_PATH + 1] = {};
        DWORD serial = 0;
        GetVolumeInformationW(root, label, ARRAYSIZE(label), &serial, nullptr, nullptr, nullptr, 0);

        std::wstring model = DiskModel(letter);
        std::string line = W2U(model.empty() ? L"(unknown model)" : model);
        char tail[128];
        std::snprintf(tail, sizeof(tail), "  [%c: | label: %s | vol serial: %04X-%04X]",
                      (wchar_t)letter, W2U(label).empty() ? "-" : W2U(label).c_str(),
                      (unsigned)(serial >> 16), (unsigned)(serial & 0xFFFF));
        line += tail;
        char key[8];
        std::snprintf(key, sizeof(key), "Disk %c:", (char)letter);
        Line(key, line);
        any = true;
    }
    if (!any) Line("Disks", "");
}

std::vector<std::wstring> MacAddresses()
{
    std::vector<std::wstring> out;
    ULONG len = 0;
    const ULONG flags = GAA_FLAG_SKIP_UNICAST | GAA_FLAG_SKIP_ANYCAST | GAA_FLAG_SKIP_MULTICAST | GAA_FLAG_SKIP_DNS_SERVER;
    if (GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, nullptr, &len) != ERROR_BUFFER_OVERFLOW || len == 0)
        return out;
    std::vector<BYTE> buf(len);
    auto* addrs = reinterpret_cast<PIP_ADAPTER_ADDRESSES>(buf.data());
    if (GetAdaptersAddresses(AF_UNSPEC, flags, nullptr, addrs, &len) != NO_ERROR)
        return out;

    for (auto* a = addrs; a; a = a->Next)
    {
        if (a->IfType == IF_TYPE_SOFTWARE_LOOPBACK) continue;
        if (a->PhysicalAddressLength == 0) continue;
        std::wstring mac;
        wchar_t part[8];
        for (ULONG i = 0; i < a->PhysicalAddressLength; ++i)
        {
            std::swprintf(part, ARRAYSIZE(part), L"%02X", (unsigned)a->PhysicalAddress[i]);
            if (i) mac += L"-";
            mac += part;
        }
        if (mac == L"00-00-00-00-00-00") continue;
        std::wstring desc = a->Description ? a->Description : L"";
        out.push_back(desc + L" -> " + mac);
    }
    return out;
}

std::string VmProtectHwid()
{
    int len = VMProtectGetCurrentHWID(nullptr, 0);
    if (len <= 0) return "(failed to read)";
    std::vector<char> buf((size_t)len + 1, 0);
    if (VMProtectGetCurrentHWID(buf.data(), (int)buf.size()) <= 0) return "(failed to read)";
    return std::string(buf.data());
}

void PrintInstalledSoftware()
{
    struct App { std::wstring name, version, publisher; };
    std::vector<App> apps;

    struct Root { HKEY root; const wchar_t* key; REGSAM view; };
    const Root roots[] = {
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", KEY_WOW64_64KEY },
        { HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Microsoft\\Windows\\CurrentVersion\\Uninstall", KEY_WOW64_64KEY },
        { HKEY_CURRENT_USER,  L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\Uninstall", KEY_WOW64_64KEY },
    };

    for (const auto& r : roots)
    {
        HKEY h = nullptr;
        if (RegOpenKeyExW(r.root, r.key, 0, KEY_READ | r.view, &h) != ERROR_SUCCESS)
            continue;
        for (DWORD i = 0;; ++i)
        {
            wchar_t subName[256] = {};
            DWORD cch = ARRAYSIZE(subName);
            if (RegEnumKeyExW(h, i, subName, &cch, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS)
                break;
            HKEY sh = nullptr;
            if (RegOpenKeyExW(h, subName, 0, KEY_READ, &sh) != ERROR_SUCCESS)
                continue;

            DWORD sysComp = 0;
            bool isSysComp = false;
            {
                DWORD type = 0, cb = sizeof(DWORD), v = 0;
                if (RegQueryValueExW(sh, L"SystemComponent", nullptr, &type, reinterpret_cast<LPBYTE>(&v), &cb) == ERROR_SUCCESS && type == REG_DWORD)
                {
                    sysComp = v;
                    isSysComp = (v == 1);
                }
            }
            (void)isSysComp;

            std::wstring name = RegStrDirect(sh, L"DisplayName");
            std::wstring ver = RegStrDirect(sh, L"DisplayVersion");
            std::wstring pub = RegStrDirect(sh, L"Publisher");
            RegCloseKey(sh);

            if (name.empty() || sysComp == 1) continue;

            auto it = std::find_if(apps.begin(), apps.end(), [&](const App& a) { return a.name == name && a.version == ver; });
            if (it == apps.end()) apps.push_back({ name, ver, pub });
        }
        RegCloseKey(h);
    }

    std::sort(apps.begin(), apps.end(), [](const App& a, const App& b) { return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0; });

    std::printf("  %zu program(s) found:\n", apps.size());
    for (const auto& a : apps)
    {
        std::string line = W2U(a.name);
        if (!a.version.empty()) line += "  (" + W2U(a.version) + ")";
        if (!a.publisher.empty()) line += "  - " + W2U(a.publisher);
        std::printf("  - %s\n", line.c_str());
    }
}

// ===========================================================================
//  Licensing (VMProtect serial: HWID + expiry + customer name)
//
//  The serial is looked up in this order:
//    1. registry  HKCU\Software\VMPResearch\Test   value "License" (REG_SZ)
//    2. file      license.lic next to this EXE
//
//  The serial is verified by FastLicense.h (embedded RSA-3072 public key,
//  PKCS#1 block, SHA-1 checksum, VMProtectGetCurrentHWID(), expiry date).
//  The RSA arithmetic takes well under a millisecond; the protected build's
//  whole license gate is ~0.1s (mostly VMProtectGetCurrentHWID). VMProtect's
//  VMProtectSetSerialNumber() is NOT used: it took ~2-2.6 seconds per check.
// ===========================================================================
constexpr wchar_t kRegSubKey[] = L"Software\\VMPResearch\\Test";
constexpr wchar_t kRegValue[]  = L"License";

std::wstring ExeDir()
{
    wchar_t path[MAX_PATH] = {};
    DWORD n = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (n == 0) return {};
    std::wstring s(path, n);
    const size_t slash = s.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring() : s.substr(0, slash + 1);
}

std::string ReadSerialFile(const std::wstring& path)
{
    std::ifstream f(path, std::ios::binary);
    if (!f) return {};
    std::string s((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
    const size_t b = s.find_first_not_of(" \t\r\n");
    if (b == std::string::npos) return {};
    const size_t e = s.find_last_not_of(" \t\r\n");
    return s.substr(b, e - b + 1);
}

// Reads this machine's VMProtect HWID as the base64 string that the keygen
// expects (empty when unavailable, e.g. in an unprotected development build
// that returns the placeholder "myhwid").
std::string RawVmProtectHwid()
{
    int len = VMProtectGetCurrentHWID(nullptr, 0);
    if (len <= 0) return {};
    std::vector<char> buf((size_t)len + 1, 0);
    if (VMProtectGetCurrentHWID(buf.data(), (int)buf.size()) <= 0) return {};
    std::string s(buf.data());
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r' || s.back() == ' ' || s.back() == '\t'))
        s.pop_back();
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t'))
        s.erase(s.begin());
    return s;
}

double NowMs()
{
    using namespace std::chrono;
    return duration<double, std::milli>(steady_clock::now().time_since_epoch()).count();
}

struct LicenseResult
{
    bool ok = false;
    std::string source;
    std::string reason;
    std::string name;
    unsigned year = 0, month = 0, day = 0;
    double readMs = 0;
    double verifyMs = 0;
};

// Removes line wrapping / spaces from a pasted serial so the registry value is
// always one clean base64 string.
std::string CleanSerial(const std::string& s)
{
    std::string out;
    out.reserve(s.size());
    for (char c : s)
    {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        out.push_back(c);
    }
    return out;
}

// Stores the activated serial where CheckLicense() reads it on the next start.
bool SaveLicenseToRegistry(const std::string& serial, std::string& error)
{
    HKEY key = nullptr;
    LSTATUS st = RegCreateKeyExW(HKEY_CURRENT_USER, kRegSubKey, 0, nullptr, 0, KEY_SET_VALUE,
                                 nullptr, &key, nullptr);
    if (st != ERROR_SUCCESS)
    {
        error = "RegCreateKeyEx failed (error " + std::to_string(st) + ").";
        return false;
    }

    const std::wstring w = U2W(serial);
    st = RegSetValueExW(key, kRegValue, 0, REG_SZ,
                        reinterpret_cast<const BYTE*>(w.c_str()),
                        static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t)));
    RegCloseKey(key);
    if (st != ERROR_SUCCESS)
    {
        error = "RegSetValueEx failed (error " + std::to_string(st) + ").";
        return false;
    }
    return true;
}

std::string LicenseReason(fastlic::Status st, bool hwidUnavailable)
{
    switch (st)
    {
    case fastlic::Status::Ok:
        return {};
    case fastlic::Status::Corrupted:
        return "License is corrupted.";
    case fastlic::Status::HwidMismatch:
        return hwidUnavailable
            ? "VMProtect HWID unavailable (this build is not VMProtect-protected), so the license cannot match this computer."
            : "License is for a different computer (HWID mismatch).";
    case fastlic::Status::Expired:
        return "License has expired.";
    case fastlic::Status::TimeLimitUnsupported:
        return "License has a running-time limit (trial minutes), which the fast verifier does not support; generate it with trial minutes = 0.";
    case fastlic::Status::Invalid:
    default:
        return "License is invalid (bad signature or wrong product code).";
    }
}

fastlic::Status VerifyForThisMachine(const std::string& serial, const std::string& hwid,
                                     LicenseResult& result, bool& hwidUnavailable,
                                     double& verifyMs)
{
    const double tVerify = NowMs();
    hwidUnavailable = hwid.empty() || hwid == "myhwid";

    fastlic::Result parsed = {};
    SYSTEMTIME now = {};
    GetLocalTime(&now);
    const fastlic::Status st = hwidUnavailable
        ? fastlic::Status::HwidMismatch
        : fastlic::VerifySerial(serial, hwid, now, parsed);
    verifyMs = NowMs() - tVerify;

    if (st == fastlic::Status::Ok)
    {
        result.ok = true;
        result.name = parsed.name;
        result.year = parsed.year;
        result.month = parsed.month;
        result.day = parsed.day;
    }
    return st;
}

LicenseResult CheckLicense()
{
    LicenseResult r;
    const double tRead = NowMs();

    // 1. Registry (preferred - activation stores the pasted key here).
    std::string serial = W2U(RegStr(HKEY_CURRENT_USER, kRegSubKey, kRegValue, 0));
    std::string source = "registry HKCU\\Software\\VMPResearch\\Test";

    // 2. File fallback: license.lic next to the EXE.
    if (serial.empty())
    {
        serial = ReadSerialFile(ExeDir() + L"license.lic");
        source = "license.lic";
    }
    r.readMs = NowMs() - tRead;

    if (serial.empty())
    {
        r.reason = "No license found in registry (HKCU\\Software\\VMPResearch\\Test) and no license.lic next to the EXE.";
        return r;
    }

    const std::string hwid = RawVmProtectHwid();
    bool hwidUnavailable = false;
    const fastlic::Status st = VerifyForThisMachine(serial, hwid, r, hwidUnavailable, r.verifyMs);
    r.source = source;
    if (st != fastlic::Status::Ok)
    {
        r.ok = false;
        r.reason = LicenseReason(st, hwidUnavailable);
    }
    return r;
}

// Runs when the app has no valid license and is allowed to be interactive.
// Shows this machine's HWID, accepts a pasted key, validates it, and saves it
// to HKCU\Software\VMPResearch\Test. Returns a valid LicenseResult on success.
LicenseResult ActivateInteractive(const LicenseResult& failed)
{
    LicenseResult r = failed;

    std::printf("No valid license found.\n");
    if (!failed.reason.empty()) std::printf("Reason: %s\n", failed.reason.c_str());
    std::printf("\n");

    const std::string hwid = RawVmProtectHwid();
    if (hwid.empty() || hwid == "myhwid")
    {
        std::printf("VMProtect HWID unavailable. This build is not VMProtect-protected, so activation cannot work.\n");
        return r;
    }

    std::printf("Hardware ID (send this to the vendor to get a license key):\n\n  %s\n\n", hwid.c_str());
    std::printf("Paste the license key and press Enter (empty to cancel):\n> ");
    std::fflush(stdout);

    char buf[4096] = {};
    if (!std::fgets(buf, sizeof(buf), stdin))
        return r;

    const std::string key = CleanSerial(buf);
    if (key.empty())
    {
        std::printf("\nActivation cancelled.\n");
        return r;
    }

    LicenseResult activated;
    activated.source = "registry HKCU\\Software\\VMPResearch\\Test";
    bool hwidUnavailable = false;
    const fastlic::Status st = VerifyForThisMachine(key, hwid, activated, hwidUnavailable, activated.verifyMs);
    if (st != fastlic::Status::Ok)
    {
        activated.ok = false;
        activated.reason = LicenseReason(st, hwidUnavailable);
        std::printf("\nActivation failed: %s\n", activated.reason.c_str());
        return activated;
    }

    std::string saveError;
    if (SaveLicenseToRegistry(key, saveError))
        std::printf("\nLicense activated and saved to HKCU\\Software\\VMPResearch\\Test.\n\n");
    else
        std::printf("\nLicense activated for this session, but it could not be saved: %s\n\n", saveError.c_str());

    return activated;
}

} // namespace

// Timing diagnostics for the license gate: Test.exe --no-pause --time
bool g_time = false;

int main(int argc, char** argv)
{
    bool pause = true;
    for (int i = 1; i < argc; ++i)
    {
        if (std::strcmp(argv[i], "--no-pause") == 0) pause = false;
        if (std::strcmp(argv[i], "--time") == 0) g_time = true;
    }
    const double tStart = NowMs();

    SetConsoleOutputCP(CP_UTF8);

    std::printf("================================================================\n");
    std::printf("  PC Information - Test\n");
    std::printf("================================================================\n\n");

    // --- License gate ---------------------------------------------------
    LicenseResult lic = CheckLicense();
    if (g_time)
    {
        std::printf("[time] read serial: %.2f ms, fast license verify: %.2f ms (startup+gate %.2f ms)\n",
                    lic.readMs, lic.verifyMs, NowMs() - tStart);
    }
    if (!lic.ok && pause)
        lic = ActivateInteractive(lic);
    if (!lic.ok)
    {
        std::printf("LICENSE CHECK FAILED.\n");
        std::printf("Reason: %s\n", lic.reason.c_str());
        if (pause)
        {
            std::printf("\nPress Enter to exit...");
            std::getchar();
        }
        return 1;
    }

    std::printf("License OK (source: %s)\n", lic.source.c_str());
    if (!lic.name.empty()) std::printf("Licensed to: %s\n", lic.name.c_str());
    if (lic.year) std::printf("Expires: %04u-%02u-%02u\n", lic.year, lic.month, lic.day);
    std::printf("\n");
    // --- System ---------------------------------------------------------
    Section("System");
    {
        wchar_t comp[256] = {}, user[256] = {};
        DWORD nc = ARRAYSIZE(comp), nu = ARRAYSIZE(user);
        GetComputerNameW(comp, &nc);
        GetUserNameW(user, &nu);
        Line("Computer name", W2U(comp));
        Line("User name", W2U(user));
        Line("OS", OsVersion());
        Line("Architecture", sizeof(void*) == 8 ? "x64" : "x86");
        Line("Uptime", Uptime());

        const std::wstring bios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
        Line("System model", W2U(Trim(RegStr(HKEY_LOCAL_MACHINE, bios, L"SystemManufacturer") + L" " + RegStr(HKEY_LOCAL_MACHINE, bios, L"SystemProductName"))));
        Line("System family", W2U(RegStr(HKEY_LOCAL_MACHINE, bios, L"SystemFamily")));
    }

    // --- Firmware / BIOS ------------------------------------------------
    Section("Firmware / BIOS");
    {
        const std::wstring bios = L"HARDWARE\\DESCRIPTION\\System\\BIOS";
        Line("Firmware type", FirmwareType());
        Line("Secure Boot", SecureBootState());
        Line("BIOS vendor", W2U(RegStr(HKEY_LOCAL_MACHINE, bios, L"BIOSVendor")));
        Line("BIOS version", W2U(RegStr(HKEY_LOCAL_MACHINE, bios, L"BIOSVersion")));
        Line("BIOS date", W2U(RegStr(HKEY_LOCAL_MACHINE, bios, L"BIOSReleaseDate")));
        Line("Baseboard", W2U(Trim(RegStr(HKEY_LOCAL_MACHINE, bios, L"BaseBoardManufacturer") + L" " + RegStr(HKEY_LOCAL_MACHINE, bios, L"BaseBoardProduct"))));
    }

    if (g_time) std::printf("[time] license gate total: %.1f ms\n", NowMs() - tStart);

    // --- Hardware -------------------------------------------------------
    Section("Hardware");
    {
        SYSTEM_INFO si = {};
        GetSystemInfo(&si);
        unsigned physical = PhysicalCoreCount();
        std::string cores = std::to_string(si.dwNumberOfProcessors) + " logical";
        if (physical) cores = std::to_string(physical) + " physical / " + cores;
        Line("CPU", CpuName());
        Line("CPU cores", cores);

        MEMORYSTATUSEX ms = {};
        ms.dwLength = sizeof(ms);
        if (GlobalMemoryStatusEx(&ms))
            Line("Memory (RAM)", FormatBytes(ms.ullTotalPhys));

        auto gpus = GpuNames();
        if (gpus.empty())
            Line("GPU", "");
        else
            for (size_t i = 0; i < gpus.size(); ++i)
                Line(i == 0 ? "GPU" : "", W2U(gpus[i]));

        PrintDisks();

        auto macs = MacAddresses();
        if (macs.empty())
            Line("Network MAC", "");
        else
            for (size_t i = 0; i < macs.size(); ++i)
                Line(i == 0 ? "Network MAC" : "", W2U(macs[i]));
    }

    if (g_time) std::printf("[time] hardware: %.1f ms\n", NowMs() - tStart);

    // --- Identifiers ----------------------------------------------------
    Section("Identifiers");
    {
        std::string hwid = VmProtectHwid();
        const char* note = (hwid == "myhwid") ? "(unprotected placeholder - protect Test.exe with VMProtect for the real HWID)" : "";
        Line("VMProtect HWID", hwid, note);
        Line("Machine GUID", W2U(RegStr(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Cryptography", L"MachineGuid")));

        wchar_t root[4] = { L'C', L':', L'\\', 0 };
        DWORD serial = 0;
        if (GetVolumeInformationW(root, nullptr, 0, &serial, nullptr, nullptr, nullptr, 0))
        {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "%04X-%04X", (unsigned)(serial >> 16), (unsigned)(serial & 0xFFFF));
            Line("Volume serial C:", buf);
        }
        else
            Line("Volume serial C:", "");
    }

    if (g_time) std::printf("[time] identifiers: %.1f ms\n", NowMs() - tStart);

    // --- Installed software ---------------------------------------------
    Section("Installed software");
    PrintInstalledSoftware();
    if (g_time) std::printf("[time] installed software done: %.1f ms total\n", NowMs() - tStart);

    std::printf("\n");
    if (pause)
    {
        std::printf("Press Enter to exit...");
        std::getchar();
    }
    return 0;
}
