# .NET SDK Compatibility Change - Any SDK >= 8

## Requirement
The program must build and run with **any installed .NET SDK greater than or equal to 8**,
not only .NET 8.

## Implementation

### 1. `backend/global.json` (new)
```json
{
  "sdk": {
    "version": "8.0.100",
    "rollForward": "latestMajor",
    "allowPrerelease": true
  }
}
```
- `version: 8.0.100` is a **floor**, not a pin.
- `rollForward: latestMajor` makes `dotnet` select the **newest installed SDK** at or
  above the floor - so SDK 8, 9, 10, 11 ... are all accepted automatically.
- `allowPrerelease: true` also accepts preview SDKs.

### 2. `backend/Directory.Build.props` (new)
Applies to every project under `backend/`:
| Property | Value | Purpose |
|---|---|---|
| `RollForward` | `LatestMajor` | The built app may RUN on a newer runtime |
| `LangVersion` | `latest` | Compile with the newest C# the installed SDK supports |
| `CheckEolTargetFramework` | `false` | EOL warnings don't fail the build |

### 3. TargetFramework stays `net8.0` (deliberate)
`net8.0` is the **widest runtime target**: a net8.0 assembly runs unchanged on the
.NET 8, 9, 10 and later runtimes. Newer SDKs compile older TFMs natively, so building
with SDK 9/10 targeting net8.0 is fully supported. To opt into a newer target:
```
dotnet build backend/src/FirePlatform.slnx -p:TargetFramework=net10.0
```
(MSBuild global properties override the per-project value.)

### 4. `start.bat` - SDK detection relaxed
Before: `dotnet --list-sdks | findstr /b "8."` -> accepted **only 8.x**.
After: `findstr /r /c:"^8\." /c:"^9\." /c:"^1[0-9]\."` -> accepts **8, 9, 10+**.
The success message now prints the actual version it found:
```
  [OK] .NET SDK 9.0.200 is installed (>= 8 required).
```
And the missing-SDK path installs `Microsoft.DotNet.SDK.8` only as a fallback when no
SDK >= 8 is present, then re-checks with the relaxed rule.

## Verification performed

| Check | Result |
|---|---|
| `backend/global.json` parses as JSON | **VALID**, version=8.0.100 rollForward=latestMajor |
| `backend/Directory.Build.props` parses as XML | **VALID** |
| Its properties read back | RollForward=LatestMajor, LangVersion=latest, CheckEolTargetFramework=false |
| SDK-detection regex accepts 8/9/10 | **PASS** (8.0.100, 9.0.200, 10.0.100 matched) |
| SDK-detection regex rejects 6/7 | **PASS** (6.0.100, 7.0.400 not matched) |
| All 6 `.csproj` files parse as XML | **PASS** |
| `FirePlatform.slnx` parses as XML | **PASS** |
| `start.bat` paren balance | **64/64 OK**, 238 lines |
| `NativeMethods.cs` parses with `#if WINDOWS` | **exit 0** |
| C++ test suites still green | **6/6** |

## Bug found and fixed along the way

### XML comment contained illegal `--`
The first draft of `Directory.Build.props` had a row of dashes (`-------`) inside an XML
comment. XML forbids `--` inside comments, so the file **failed to parse**:
```
An XML comment cannot contain '--'. Line 7, position 5.
```
This would have broken every build. Replaced with `===` and re-validated as XML.

### Windows native library name was wrong (pre-existing, runtime-fatal)
`NativeMethods.cs` declared `LibName = "libfire_protection_core"` on all platforms,
but CMake produces **`fire_protection_core.dll`** on Windows. The P/Invoke would have
failed at runtime with a DllNotFoundException. Fixed with a platform switch:
```csharp
#if WINDOWS
        private const string LibName = "fire_protection_core";
#else
        private const string LibName = "libfire_protection_core";
#endif
```
Verified: CMake output is `fire_protection_core.dll`, matching the Windows branch.

## Honest limitation

This host has **no .NET SDK installed** (only runtimes 6.0/7.0), so I could not run
`dotnet build` to prove a specific SDK 9 or 10 compiles the solution. What was verified
is: the configuration files are valid and semantically correct, the SDK-selection rules
accept >= 8 and reject < 8, the project files parse, the C# parses, and the C++ core
still builds with 6/6 suites green. A `dotnet build` on a machine with SDK 9 or 10 is
the final confirmation step.
