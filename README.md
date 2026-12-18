# Final - VMProtect HWID-Locked Licensing Kit

Single-app activation: the customer opens one protected EXE, sees this machine's
Hardware ID, sends it to the vendor, receives a license key, pastes that key
into the same EXE, and the app saves it and works.

| Component | Source | Built output |
|---|---|---|
| **Test** - customer app with built-in activation (PC info plus license gate) | `Test\Test.cpp`, `Test\FastLicense.h` | `release\customer\Test.exe` (VMProtect-protected) |
| **VMP Keygen** - internal GUI keygen (Text / File / Registry tabs) | `SolaceVmpKeygen\` | `release\internal\VMP Keygen.exe` + `KeyGen64.dll` |
| **HwidFetcher** - optional diagnostic ID tool, not needed for activation | `HwidFetcher\HwidFetcher.cpp` | `release\tools\HwidFetcher.exe` (VMProtect-protected) |

> Protected EXEs must be protected with VMProtect before shipping. Unprotected
> development builds return the placeholder HWID `myhwid`.

## Customer activation flow (single app + license key)

1. Customer runs `release\customer\Test.exe`.
2. With no valid license it prints:
   - `No valid license found.`
   - `Hardware ID (send this to the vendor ...): <HWID>`
   - `Paste the license key and press Enter ... >`
3. Customer sends the Hardware ID to the vendor.
4. Vendor runs `release\internal\VMP Keygen.exe`, enters that HWID, customer
   name and expiry date (leave Trial minutes at `0`), opens **Text**, copies the
   license key, and sends the key to the customer.
5. Customer pastes the key into the waiting app and presses Enter.
6. The app validates the key (`License OK`, `Licensed to`, `Expires`), saves it
   to `HKCU\Software\VMPResearch\Test`, value `License`, and continues into the
   PC info output. Later launches start directly with no prompt.

The same protected `Test.exe` is given to every customer. Activation is
per-customer only through the key; you do **not** rebuild or resend the EXE/DLL
for each order. No separate `HwidFetcher`, no `.reg` import and no `license.lic`
copy is needed in this flow.

`license.reg` and `license.lic` output from the keygen are still available as
optional delivery formats; `license.lic` remains a fallback next to the EXE.

## Layout

```
Final\
  Final.slnx                     VS 2026 solution (x64, toolset v145)
  build.ps1                      build + protect + assemble release\
  Dependencies\
    VMProtectSDK\
      Include\VMProtectSDK.h
      Lib\x64\VMProtectSDK64.lib          (link-time import lib only; no runtime DLL)
    KeyGen\
      Include\KeyGenAPI.h
      Lib\x64\KeyGen64.lib
      Bin\x64\KeyGen64.dll
  HwidFetcher\                   optional ID tool (not needed for activation)
    HwidFetcher.cpp
    HwidFetcher.vmp              VMProtect project (fast Options=458752, VMComplexity=0)
  SolaceVmpKeygen\               VMProtect GUI keygen (Solace UI, no WinLicense SDK)
  Test\                          customer app source + built protected Test.exe
    Test.cpp
    FastLicense.h                fast RSA-3072 serial verifier (embedded public key)
    Test.exe.vmp                 VMProtect project (key pair + fast Options=458752)
  release\
    customer\Test.exe            single customer app (built-in activation)
    tools\HwidFetcher.exe        optional diagnostic ID utility
    internal\VMP Keygen.exe, KeyGen64.dll
```

All SDK include/lib paths are bundled under `Dependencies\` - no external
paths are needed to build `Final.slnx`. No `VMProtectSDK64.dll` is needed
or shipped: VMProtect internalizes the SDK imports of the protected EXEs, and
the keygen no longer imports the SDK.

## Rebuild everything

```powershell
powershell -ExecutionPolicy Bypass -File "C:\Users\vdjim\Desktop\VMP Research\Final\build.ps1"
```

Builds `Final.slnx` (x64 Release) with MSBuild, protects `HwidFetcher.exe` and
`Test.exe` with `VMProtect_Con.exe` using their `.vmp` projects, then assembles
`release\customer` (`Test.exe`), `release\tools` (`HwidFetcher.exe`),
`release\internal` and `Test\Test.exe`. Protection takes about a minute per
binary.

## Test (customer app + license gate)

`Test\Test.exe` and `release\customer\Test.exe` are protected with
`Test\Test.exe.vmp`, which embeds the RSA-3072 licensing key pair + product
code. On start it loads the serial from:

1. Registry `HKCU\Software\VMPResearch\Test`, value `License` (REG_SZ)
2. Fallback: `license.lic` next to the EXE

If no valid serial is found and the app is interactive (the default), it shows
the HWID and asks for a license key as described above. A valid pasted key is
saved to the registry. A wrong pasted key prints `Activation failed: <reason>`;
empty input cancels; after that `LICENSE CHECK FAILED.` is printed and the app
exits 1.

The serial is verified locally by `Test\FastLicense.h` (not by
`VMProtectSetSerialNumber()`):

- base64 decode -> 384-byte RSA-3072 signature -> PKCS#1 v1.5 block check with
  the embedded public key (`e = 65537`)
- payload checks: version = 1, product code matches, SHA-1 payload checksum,
  customer name, expiry date, and HWID
- HWID comes from `VMProtectGetCurrentHWID()` and must match the serial
- expiry is inclusive: a serial expiring today is valid, yesterday's is expired

`VMProtectSetSerialNumber()` is no longer called because it ran inside
VMProtect's VM and cost ~2-2.6 seconds per check. The fast verifier does the
RSA arithmetic in under a millisecond; in the protected build the whole
licence gate (including `VMProtectGetCurrentHWID`) measures ~0.10-0.15 s.

On a valid license the app prints `License OK`, `Licensed to: <name>`,
`Expires: YYYY-MM-DD`, then the PC info: computer/user name, OS version,
architecture, uptime, system model; firmware type / Secure Boot / BIOS /
baseboard; CPU (physical/logical cores), RAM, GPUs, fixed disks (model, label,
volume serial), network MACs; VMProtect HWID, Machine GUID, C: volume serial;
and the installed software list.

Flags:

- `--no-pause` - no activation prompt and no final Enter prompt (for scripts/tests)
- `--time` - print `[time]` diagnostics for the licence gate and each section

Speed (this machine, warm runs):

| Binary | Startup / run | Licence gate |
|---|---|---|
| `release\customer\Test.exe` (full PC info, valid licence) | ~0.50-0.55 s median | ~0.10-0.15 s |
| `release\tools\HwidFetcher.exe` (optional) | ~0.47 s median | n/a |
| Old `Options=466688` / complexity 20 build | ~2.6-2.8 s every run | ~2.3-2.7 s |

Both `.vmp` projects use `Options="458752"` and `VMComplexity="0"` for fast
startup. Raising these options/complexity brings the multi-second startup back.

Fast-verifier limitations:

- Serials with a running-time limit ("Trial minutes" > 0) are rejected with a
  clear reason; generate licences with trial minutes = `0`.
- VMProtect blacklists and max-build limits are not checked. The keygen and
  web license manager produce HWID + expiry + name (+ product code) serials,
  which are fully verified.
- If the product key pair ever changes, update `kRsaModulus` and
  `kProductCode` in `Test\FastLicense.h` to match the new `<LicenseManager>`
  in `Test.exe.vmp`.

## License manager (web UI, optional)

The attached `VMProtect-license-manager-main.zip` is a Next.js 14 + Supabase web
app (admin/seller accounts, credits, bulk generation, renewals, HWID changes)
that signs VMProtect serials with the same RSA key material. Its
`src/lib/license-generator.ts` builds a VMProtect serial (version, name, HWID,
expiry, product code, SHA-1 checksum, PKCS#1 v1.5) and encrypts it with the
private exponent - serials generated with the `Test.exe.vmp` key pair are
accepted by `Test.exe` (leave any time-limit feature unset, see limitations
above). Customers paste the generated key into `Test.exe` exactly like a
keygen-produced key.

Setup: Node 18+, a Supabase project, run `supabase/schema.sql`, create
`.env.local` with `NEXT_PUBLIC_SUPABASE_URL` + `SUPABASE_SERVICE_ROLE_KEY`,
`npm install`, `npm run dev`, open `http://localhost:3000` (`admin` / `admin`).
Add the product by pasting the `<LicenseManager .../>` XML from
`Test.exe.vmp` into Products -> Parse XML, then generate licenses from the
seller/admin UI (single or CSV import).

## Keygen usage

Run `release\internal\VMP Keygen.exe`:

1. Take the HWID shown by `Test.exe` when it asks for activation (or from the
   optional `release\tools\HwidFetcher.exe`) and paste it into the keygen.
   Enter the customer name.
2. Pick the expiry date on the calendar; leave trial minutes at `0` (unlimited).
3. Use a tab:
   - **Text** - primary flow: copy the license key and send it to the customer,
     who pastes it into the waiting `Test.exe` prompt.
   - **File** - optional: writes `license.lic` (fallback next to the EXE).
   - **Registry** - optional: writes `license.reg`; customer double-clicks it to
     import `HKCU\Software\VMPResearch\Test`, value `License`.

Scripted mode:

```powershell
.\internal\"VMP Keygen.exe" --gen "<HWID>" "John Doe" 2027 12 31 <outputDir>
```

writes `license.lic` and `license.reg` into `<outputDir>`.

The keygen uses VMProtect's `KeyGen64.dll` (`KeyGenAPI.h`, RSA-3072) with the
same key pair that must be configured in the protected app's VMProtect project
(Licensing section). It only needs `KeyGen64.dll`; no `VMProtectSDK64.dll`.
The `Get HWID` pill only reminds you to use the customer's HWID from the
activation prompt (or optional `HwidFetcher.exe`).

## Security notes

- `release\internal\` embeds the RSA private key (`VMP Keygen.exe`). **Never ship
  the internal folder.**
- The protected `Test.exe` and optional `HwidFetcher.exe` need **no DLL** beside
  them at runtime (`Test.exe` imports `bcrypt.dll` for SHA-1, a standard
  Windows DLL).
- `release\internal` needs only `KeyGen64.dll` next to `VMP Keygen.exe`.
- The activated serial is stored in `HKCU\Software\VMPResearch\Test`, value
  `License`; `license.lic` next to the EXE is only a fallback.
- Intermediate builds under `bin\x64\Release` are unprotected inputs to
  `build.ps1`, not deliverables; running one directly would require
  `VMProtectSDK64.dll` (not shipped).
- Signed serials can differ between runs (VMProtect randomizes padding); validate
  them in the protected app, not by comparing bytes.
