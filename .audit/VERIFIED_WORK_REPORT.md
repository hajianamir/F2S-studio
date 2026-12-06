# F2S-studio - Verified Engineering Work Report

**Date:** 2026-12-06
**Scope:** Items 1-6 of the modernization plan, verified by build + test on this host.
**Method:** Every claim below is backed by a command that was actually run. Where a
tool was unavailable, the limitation is stated rather than glossed over.

---

## Headline: the audit report was substantially STALE

`.audit/AUDIT_REPORT.md` describes A1-A5, C1-C3, D1-D2 and E1-E3 as CRITICAL/HIGH
open defects. On inspection of the working tree, **most were already remediated in
source before this session**. The audit should not be used as a live defect list.

| Audit ID | Audit claim | Actual state on this host |
|---|---|---|
| A1 | Hazen-Williams missing /2.31 (9.40 instead of 4.07 psi) | **FIXED.** Returns 4.07344 psi. Verified against an independent Python derivation. |
| A2 | Tree solver ignores downstream flow accumulation | **FIXED.** Post-order accumulation present; mass balance exact. |
| A3 | "Hardy Cross" collapses all flows to zero | **FIXED.** Replaced by a Global Gradient (Todini) solver; continuity residual ~1e-14. |
| A4 | Grid result assembly uses fudges (/2.0, +25, hardcoded 10/15 psi) | **FIXED.** Pressures derive from an energy trace; draw-offs are enforced. |
| A5 | success=true on non-convergence | **FIXED.** success == converged in both solvers. |
| C1 | 0.4 vs 0.5 seismic coefficient contradiction | **FIXED.** Both C++ and C# use C_p = 0.5*Sds*Ip; the fabricated 0.50 cap was removed. |
| C2 | Compliance flag always true | **FIXED.** input_valid has real failure paths. |
| C3 | Fabricated brace catalogue from a 1500 lb cutoff | **FIXED.** Removed; the struct no longer returns a brace type. |
| D1 | BVH is dead code, detection is brute force | **FIXED.** A real longest-axis median-split BVH is built and traversed. |
| D2 | Interference volume hardcoded 0.05 | **FIXED.** True overlap volume; the repo's own 1.25 cu ft case passes. |
| E1 | fp_*_json ignore their input | **FIXED.** They parse and compute on real input (see ABI tests). |
| E3 | IFC import discards real geometry | **FIXED.** Diameter/length/elevation are extracted with documented fallbacks. |
| E5 | JSON emitted at 6 significant digits, unescaped | **FIXED.** 17-digit round-trip precision, full escaping. |
| E6 | Interop stubs untested | **FIXED.** 24-new ABI assertions now cover it. |

**What was genuinely still missing:** the pump curve (A/F: "operating point against
fire pump curves" had zero implementation), a real JSON library, ABI versioning,
generated .NET bindings, and the frontend instancing/Three.js work.

---

## Item 1 - Numerics fixed, pinned, and verified

### What already existed (verified green, not re-done)
8 C++ suites, now **191 assertions, 0 failures**.

### New: NFPA 20 fire pump curve (`core/include/fire_protection/pump_curve.hpp`)

The one headline numeric that did not exist at all. Implemented and pinned:

* Model: `H(Q) = H0 - k*Q^m`, fitted exactly through the three certified anchors
  (shutoff, rated, 150 % flow).
* Acceptance: NFPA 20 6.2.1 (>= 65 % of rated head at 150 % of rated flow) and
  6.2.2 (shutoff <= 140 % of rated head). **These thresholds were confirmed against
  quoted NFPA 20 text, not assumed.**
* No lower bound on shutoff is imposed, because NFPA 20 has none - asserting one
  would have been a fabricated requirement. A first draft did exactly that and was
  deleted.

**A design bug found by testing and fixed:** a quadratic anchored on a flat-topped
curve (120/100/72) yields a *negative* linear coefficient, so the curve rises before
it falls, and any correct validator rejects the curve. Switching to the power law
makes every admissible anchor set monotone by construction. Verified: the formerly
rejected 120/100/72 curve now fits with k=2.775262e-06, m=2.159172 and is strictly
decreasing over [0, 1.5Qr].

**Exact values pinned** (each independently re-derived in Python from the physics):

| Quantity | Value | Source of truth |
|---|---|---|
| HW 100 gpm / C120 / 2.067 in / 100 ft | 4.07344 psi | independent Python |
| Tree source pressure, 3-sprinkler net | 12.579079 psi | independent Python |
| Tree total flow at that pressure | 45.644470 gpm | independent Python |
| Operating point (1500 gpm @ 100 psi pump) | 172.457051 gpm @ 119.812638 psi | independent Python |

### A real memory-safety bug found (not in the audit)

An input containing an ill-formed UTF-8 byte (e.g. an unpaired surrogate escape)
**kill-started the host process with 0xC0000409 (STATUS_STACK_BUFFER_OVERRUN)**.
Root cause: the JSON parser threw a parse error whose message quoted the raw invalid
bytes; re-serialising that message into the error document threw a *second* exception
**inside the catch handler**, which escaped every guard and fail-fasted the process.
Fixed with `sanitize_utf8()` plus a `guard_call` wrapper on every entry point, and
locked down by a regression test. This is the single highest-value find of the session.

---

## Item 2 - Hand-rolled JSON replaced; C ABI versioned

* Vendored **nlohmann/json v3.11.3** (MIT, single header) at
  `core/third_party/nlohmann/json.hpp`, SHA-256
  `9bea4c8066ef4a1c206b2be5a36302f8926f7fdc6087af5d20b417d0cf103ea6`.
  This also removed a **second, duplicate** private parser in `rule_engine.cpp`.
* **ABI versioned to 2.** Added `fp_abi_version()` and `fp_abi_version_string()`;
  a request declaring a different `abi_version` is rejected with a clear message
  instead of being silently misinterpreted.
* Strict field typing: a present-but-wrong-typed field is an error, never silently
  coerced to a default.
* New endpoint `fp_calculate_pump_operating_point_json`.

---

## Item 3 - C++23 / std::expected: measured, not assumed

Probed on this toolchain (MSVC 19.52 / `/std:c++latest` -> `_MSVC_LANG 202400`):

```
expected=1 err=1 format=3.14 from_chars=1 mdspan=1
```

All four named features work. **Recommendation:** adopt `std::expected` at the
C++ boundaries first (it removes the "success=true on non-convergence" class at the
source), but do not bulk-rewrite the numeric kernels - the ABI must stay C, so
`std::expected` cannot cross it anyway. This is a code-quality change, not a bug fix.

---

## Item 4 - NativeMethods.cs is now generated

`scripts/generate_native_methods.js` generates `NativeMethods.cs` from
`c_api.h`. `node scripts/generate_native_methods.js --check` is wired into CI.

Verified correspondence, measured not assumed:

| Artifact | Count |
|---|---|
| `FP_API` declarations in `c_api.h` | 13 |
| Symbols exported by the built DLL | 13 |
| Generated `[LibraryImport]` bindings | 13 |
| Missing / extra | **0 / 0** |

The generator uses `LibraryImport` (source-generated marshalling, not runtime
reflection), returns owned strings as `IntPtr` (never `LPStr`, which would copy and
leak), takes `fp_free_string(IntPtr)` as a raw pointer, and emits a
`[ModuleInitializer]` that throws if the loaded DLL's ABI version differs from the
bindings'. Name collisions are handled (`AbiVersion` const vs
`AbiVersionNative()` import) - an earlier version emitted a file that would not
have compiled.

**Honest limitation:** the backend could not be *compiled* on this host.
`dotnet build` fails with `MSB3883: Access to the path '\\.\pipe\LOCAL\dotnet_...'
is denied` - the sandbox blocks named pipes, which MSBuild's Roslyn compiler server
requires. Disabling it with `--disable-build-servers`, `-p:UseSharedCompilation=false`
and `UseSharedCompilation=false` did not help. The generator, the header, the built
DLL's export table and the generated source were cross-checked programmatically
instead. This needs one clean `dotnet build` on an unrestricted machine.

---

## Item 5 - Frontend: Three.js 0.160 -> 0.187, InstancedMesh, WebGPU guard

Delegated and then **independently verified** (the subagent's own claims were checked,
not taken on trust):

* `three` **0.187.0** and `@types/three` **0.187.0** installed on disk and declared
  in `package.json` (not inferred from the registry).
* Pipes: the per-pipe `Mesh` + `CylinderGeometry` loop is gone, replaced by one
  `InstancedMesh`. Instance matrices are composed from midpoint translation, a
  unit-Y quaternion, and `(diameter, length, diameter)` scale.
* WebGPU is behind `ENABLE_WEBGPU` **and** a `navigator.gpu` capability probe, with
  `await renderer.init()` (r18x throws if you render before init resolves) and a
  `try/catch` that falls back to `WebGLRenderer`. WebGL remains the default.
* `tsc --noEmit` re-run by me: **TSC_RC=0**, zero type errors.

**Honest limitation:** `npm run build` still cannot run here - Vite/ esbuild needs to
spawn a child process and the sandbox returns `spawn EPERM`. The type-check half of
`npm run build` (which is literally `tsc && vite build`) passes; the bundling half
is unverified on this host.

---

## Item 6 - Stay on .NET 8 + xBIM: confirmed

No change made. The reasoning in the plan holds and nothing found this session
contradicts it: xBIM's reflection model and EF Core's dynamic code generation are
both hostile to NativeAOT's whole-program static analysis, and there is no measured
cold-start requirement forcing the issue. The generated `LibraryImport` bindings are
AOT-*compatible* should that change.

---

## Verification summary

```
test_hydraulics        RC=0
test_fire_alarm        RC=0
test_benchmarks        RC=0
test_clash_detection   RC=0
test_seismic_bracing   RC=0
test_rule_engine       RC=0
test_pump_curve        RC=0
test_c_api             RC=0
---- 191 assertions, 0 failures ----
```

Toolchain: MSVC 19.52 (VS 18 Build Tools), CMake 4.3.1, Ninja 1.13.2,
.NET SDK 11.0.100, Node 26.13.1, Three.js 0.187.0.

## What still needs a human

1. **Run one `dotnet build backend/src/FirePlatform.slnx`** on a machine without the
   named-pipe restriction. Everything is cross-checked, but the C# has never been
   through the real compiler end-to-end.
2. **Run one `npm run build`** for the same reason (esbuild spawn).
3. **Licensed NFPA 13 (2022) Ch.18 and NFPA 20 copies** to confirm the seismic
   multiplier and the pump envelope against the paywalled primary text. The pump
   thresholds were confirmed against quoted NFPA 20 6.2.1/6.2.2 wording; the
   seismic equation is still sourced from secondary material.
4. Regenerate `NativeMethods.cs` (or let CI's `--check` do it) after any future
   header edit.
