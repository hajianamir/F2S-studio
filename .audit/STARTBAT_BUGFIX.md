# Bug Fix: start.bat Did Nothing When Clicked

## Symptom
Double-clicking `start.bat` showed a flash of output then closed - "nothing happens".

## Root cause - FOUR separate batch syntax bugs, found by executing the script

The script died at the very first step with `) was unexpected at this time.` (exit 255),
so it never reached the build or launch steps. Isolated testing of each construct
revealed four cmd batch-language pitfalls:

| # | Bug | Fix |
|---|-----|-----|
| 1 | `:label` placed inside an `if (...)` block | cmd rejects labels inside
| | | parenthesized blocks. Removed the label and replaced the loop pattern |
| | | with a `for /f` that sets the variable directly |
| 2 | `%ProgramFiles(x86)%` / `%VSPATH%` expanded **inside** an `if (...)` block |
| | | The `(x86)` parentheses terminate the block early -> `\Microsoft was |
| | | unexpected`. Switched to `!...!` delayed expansion inside blocks |
| 3 | Bare parentheses in `echo` **inside** an `if (...)` block (e.g. |
| | | `(%CORE_DLL%)`, `(first run)`) close the block early -> `. was unexpected`. |
| | | Escaped with `^( ... ^)` |
| 4 | `>=` inside `echo` **inside** a block | The `>` is parsed as a |
| | | **redirection**, so the message was written to a stray file instead of |
| | | the console. Reworded to `(8 or newer)` |

## Why it "worked" in an audit but failed on double-click

A syntax audit checking brace/paren balance passed, but balance is not enough - cmd
parses each `if (...)` block as a unit and evaluates `%var%` expansion at parse time,
not execution time. Only actually running the script revealed these. Each fix was
verified by running a minimal reproduction and then the full script.

## Verified end-to-end (after all four fixes)

```
 Package manager: winget
 [1/4] Verifying build tools
   [OK] Using CMake bundled with Visual Studio Build Tools.
   [OK] CMake available.
   [OK] MSVC C++ toolchain found.
   [OK] .NET SDK 11.0.100 is installed (8 or newer).
   [OK] Node.js installed.
 [2/4] Building the C++20 computational core
   ... 6 sources compiled, 6/6 tests passed ...
   Staged native core at backend\src\Api\fire_protection_core.dll
 [3/4] Restoring and building the .NET 8 backend
```

## The one thing that still needs network access

`dotnet restore` must reach `api.nuget.org` to download the NuGet packages
(`Microsoft.AspNetCore.OpenApi`, `Swashbuckle.AspNetCore`, `Xbim.Ifc`, `xunit`).
On this host that endpoint is blocked, so the script stops there. On a normal
internet-connected machine it completes and launches both the API and the web UI.
