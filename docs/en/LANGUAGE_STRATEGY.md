# Language & Runtime Assessment — F2S-studio

**Status:** internal language-option notes; not a specialist engineering review
**Date:** 2026-12-06

> **Currency note:** Several implementation descriptions and benchmark references from the original draft were stale. This revision corrects the renderer/BVH descriptions; all performance targets remain hypotheses unless a reproducible report says otherwise. No PE, NFPA, or independent specialist review is claimed.
**Question:** what languages is the platform written in today, and which other languages could replace them with better capability *and* low implementation effort?

---

## 1. What is actually in the repository

Measured from the working tree (excluding `node_modules`, `core/build`, `bin`, `obj`):

| Language | Where | Files | ~Lines | Role today |
|---|---|---|---|---|
| **C++20** | `core/src`, `core/include`, `core/tests` | repository count varies as tests are added | — | Native computation library: hydraulics, fire alarm, seismic bracing, clash detection (median-split BVH; not LBVH), pump curves, rule engine, and JSON C API. Engineering validity is not independently certified. |
| **C# (.NET 8)** | `backend/src`, `backend/tests` | 11 `.cs`, 6 `.csproj` | ~760 | ASP.NET Core Minimal API, CQRS/Clean Architecture shells, P/Invoke to the C++ DLL, IFC4 import via xBIM |
| **TypeScript / TSX** | `web/src` | source layout may change | — | React 18 + Three.js 0.187 demo: WebGL mock scene, local annotation state, EN/FA RTL. WebGPU is disabled; no production-scale BIM/BCF renderer is verified. |
| **CMake** | `core/CMakeLists.txt` | 1 | — | Native build and CTest registration |
| **YAML** | `.github/workflows/ci.yml`, `infra/*.yml` | 2 | ~60 | CI and docker-compose |
| **Python** | `scripts/*.py`, `scripts/tests` | 6 top-level scripts + integrity tests | — | Readiness/test/report tooling; CI runs the report-integrity regression suite |
| **Batch** | `start.bat` (+ `.t_*.bat` scratch files) | 6 | ~250 | Windows one-click launcher |
| **JSON** | `core/rules/*.json`, `backend/src/Domain/network.schema.json`, benchmark fixtures | 29 | ~1,500 | Declarative NFPA 13/72 rule sets and benchmark networks (**data, not code**) |

Boundary facts that constrain any language decision:

1. **The C ABI in `core/include/fire_protection/c_api.h` is the real contract.** C# never sees C++; it sees 10 flat `extern "C"` symbols returning `const char*` JSON, freed with `fp_free_string`. Any replacement core language that can emit a C ABI is a drop-in for the backend.
2. **Interop is JSON-over-char\*, not a typed FFI.** That means the marshalling cost is serialisation, not call overhead — and it also means the core currently ships a ~250-line hand-rolled JSON parser (`c_api.cpp:fpjson`) that any of the candidate languages would replace with a mature library for free.
3. **The only genuinely hard external dependency is IFC.** `Ifc4BimAdapter.cs` is built on **xBIM** (C#, reflection/metadata-heavy, best-in-class typed IFC4 model). Every alternative stack pays for this either in money or in a hand-written STEP parser.
4. **The 3D layer is a small Three.js demo** (`WebGLRenderer`, `MeshStandardMaterial`, and one `InstancedMesh` for the hard-coded mock pipes). The optional WebGPU branch is behind `ENABLE_WEBGPU = false`; no large-model renderer or performance result is established.

> `.audit/AUDIT_REPORT.md` is now explicitly labeled a historical, unverified document; it is not independent review evidence. Language migration decisions should be based on reproducible tests and current source inspection, not on that legacy audit.

---

## 2. Scoring model

"Best abilities" and "easy to implement" pull in opposite directions, so each candidate is scored on six axes and then weighted for *this* codebase (small team, ~3k-line core, regulated-domain correctness, browser rendering, Windows-first dev, Linux CI):

| Axis | Weight | Why |
|---|---|---|
| Correctness & memory safety | 25% | Fire-protection numbers are safety-relevant; silent UB is the current top risk |
| Numeric performance | 20% | Prospective grid/BVH scale target (500k–1M elements); current large-model performance is unmeasured |
| Interop to .NET **and** WebAssembly | 20% | .NET interop is present; an in-browser solver is a prospective requirement, not an implemented capability |
| Ecosystem fit (sparse LA, JSON, IFC) | 15% | Sparse LU/Cholesky, serde-class JSON, IFC4 STEP parsing |
| Migration effort for a small team | 15% | ~3k lines to rewrite *and re-validate* |
| Build/CI/tooling simplicity | 5% | Windows dev + Linux CI + CMake already in place |

---

## 3. Part A — the native compute core

| Candidate | Correctness | Perf | .NET / WASM interop | Ecosystem fit | Effort | **Weighted** | Verdict |
|---|---|---|---|---|---|---|---|
| **C++23 (stay, modernise)** | 2/5 | 5/5 | 5/5 *(already solved)* | 5/5 *(Eigen, SuiteSparse, IfcOpenShell)* | 5/5 *(zero)* | **4.25** | **Recommended default** |
| **Rust** (`extern "C"` + csbindgen + wasm-bindgen) | 5/5 | 4.5/5 | 4.5/5 | 3/5 *(faer/sprs good, IFC weak)* | 2.5/5 | **4.10** | **Recommended if you want memory safety**; strong #2 |
| **Zig** | 3/5 *(safety only in ReleaseSafe)* | 5/5 | 4/5 *(C ABI trivial, no C# tooling)* | 1.5/5 | 2.5/5 | **3.05** | No — pre-1.0, ecosystem too thin |
| **Fortran 2018** | 3/5 | 5/5 | 2/5 | 2/5 *(LAPACK only)* | 1.5/5 | **2.85** | No — talent pool, C shim required |
| **Go** | 4/5 | 3/5 | 1.5/5 *(cgo, no C-ABI export)* | 2/5 | 2.5/5 | **2.70** | No — wrong tool for a numerics DLL |
| **Julia** | 4/5 | 4/5 | 1.5/5 *(libjulia, `juliac` AOT still experimental)* | 5/5 | 2/5 | **3.25** | No as shipping core; **excellent as a reference oracle** |
| **Java / Kotlin (Panama FFM)** | 4.5/5 | 4/5 | 2/5 | 2/5 | 2/5 | **3.05** | No — Vector API still incubator (JEP 508) |
| **C# + NativeAOT as the core** | 4/5 | 3.5/5 | 5/5 *(no P/Invoke at all)* | 3.5/5 *(MathNet, xBIM in-process)* | 3.5/5 | **3.75** | Tempting "one language" play — see §5 |
| **Ada / SPARK** | 5/5 | 4/5 | 2/5 | 1/5 | 1/5 | **2.85** | No — formal proof is not on the critical path |
| **Python / NumPy / Mojo** | 3/5 | 1–2/5 | 1/5 | 4/5 | 2/5 | **2.05** | No as core |

### The evidence that actually decides it

- **Rust really is C++-class on numeric kernels.** Benchmarks Game 25.03: n-body 2.15 s (C++ g++) vs 2.19 s (Rust); fannkuch-redux 3.33 s vs 3.81 s — a ~14% gap that closes entirely with hand-vectorisation. ([benchmarksgame](https://benchmarksgame-team.pages.debian.net/benchmarksgame/fastest/rust-gpp.html))
- **The .NET bridge is already a solved, tooled problem in Rust.** `#[no_mangle] extern "C"` + [csbindgen](https://github.com/Cysharp/csbindgen) emits the exact `DllImport`/`LibraryImport` declarations you already hand-write in `NativeMethods.cs`. Your C# does not change.
- **Rust owns the browser story.** `wasm-bindgen` is the only mature path to running the *solver* (not just the renderer) client-side; Zig and Go can technically emit wasm32 but with far less tooling.
- **Rust's IFC story does not exist.** `ifc_rs` is `0.1.0-alpha.9` (last published 2024-12-04, ~12k lifetime downloads) — ([crates.io](https://crates.io/api/v1/crates/ifc_rs)). You would keep IFC in C#/IfcOpenShell regardless of core language. This is the single biggest argument *against* a full-stack Rust plan.
- **Sparse-LA licensing bit you must plan for:** `sprs`' sparse Cholesky is LGPL and opt-in (`sprs-ldl`); `faer` targets *dense* medium/large matrices. For the Global Gradient Algorithm you need sparse LU/Cholesky + your own preconditioner — i.e. wrap SuiteSparse or write it, in *any* language. ([sprs](https://github.com/sparsemat/sprs), [faer](https://docs.rs/faer/latest/faer/))
- **Zig is explicitly pre-1.0.** Latest stable 0.17.1 (2026-11-02) landed with "~25 accepted and ~125 rejected language proposals, 23+61 undecided", and 0.17 *removed* syntax that existed before. That churn rate is incompatible with regulated software. ([ziglang release notes](https://ziglang.org/download/0.17.0/release-notes.html))
- **Staying on C++ has real, cheap wins you have not taken:** `std::expected` for solver convergence/error paths (replaces the `success=true`-on-non-convergence bug class), `std::mdspan` for CSR views over the GGA matrix, `std::format` over `std::ostringstream`, and `<charconv>`/`std::from_chars`. None of these change the C ABI.
- **Do not build the JSON layer by hand in any language.** Whatever you pick, replacing `fpjson` (~250 lines of parser with a BMP-only `\\u` decoder and no surrogate-pair handling) with serde / `System.Text.Json` / RapidJSON is a same-week win independent of the migration decision.

---

## 4. Part B — backend and 3D frontend

| Candidate | IFC/BIM ecosystem | Native FFI → C++ core | Velocity | Ops footprint | Verdict |
|---|---|---|---|---|---|
| **.NET 8/10 + ASP.NET Core (JIT) — current** | **Best in class**: xBIM Essentials 6.1.605 + Geometry 6.3.891, "Support for Net10 added" | `LibraryImport` source-gen, unchanged | High | ~80–220 MB image *(unverified)* | **Keep** |
| **.NET + NativeAOT** | same source, but xBIM is reflection/metadata-heavy → unproven under trimming | fine | Medium | ~10–15 MB *(unverified)* | Only if cold start actually hurts |
| **Python + FastAPI** | **Very strong but different**: IfcOpenShell (LGPL, IFC2x3/4/4x1/4x2/4x3) | PyO3; double hop through IfcOpenShell's own C++ | High for glue, lower for typed CQRS | ~150–400 MB *(unverified)* | Viable #2 for an *IFC batch service* |
| **TypeScript/Node (Fastify/NestJS)** | `web-ifc` (WASM, 2.2 M downloads/mo) is real | **napi-rs** (8.2 k★) mature | High — one language for API + 3D | ~120–200 MB *(unverified)* | Strong #3 |
| **Go (chi/Fiber)** | weakest — no maintained IFC library | cgo: no cross-compile, poor as a native-core host ([cgo is not Go](https://dave.cheney.net/2016/01/18/cgo-is-not-go)) | High for plain HTTP | ~15–30 MB static | No, unless Rust/C++ owns all IFC |
| **Rust (axum/actix)** | immature — `ifc` crate is a 0.1.0 stub | best-in-class | Low (steep + BIM FFI surface) | ~10–40 MB | No — you would rewrite xBIM |
| **Java/Kotlin (Spring/Quarkus/Ktor)** | weak OSS IFC (BIMserver is a server, not a toolkit) | JNI mature, Panama FFM final in JDK 22 | Medium, verbose | ~150–300 MB | No — worst effort/reward |
| **Elixir/Phoenix** | none | Rustler NIFs (VM-level segfault risk) | High for jobs, low for BIM | ~40–80 MB release | No (though Oban is the best queue of the lot) |

**NativeAOT reality check.** ASP.NET Core supports NativeAOT since .NET 8, but the official compatibility table marks MVC, OData, Session, SPA and Blazor Server **not supported**, Minimal APIs **partial**, and it requires `System.Text.Json` source generation — which `Program.cs` already does via `AppJsonSerializerContext`. EF Core has **no** NativeAOT support, and xBIM publishes nothing about trimming/AOT. So AOT is a deployment optimisation, never an architecture argument. ([ASP.NET Core AOT doc](https://learn.microsoft.com/en-us/aspnet/core/fundamentals/native-aot))

**Frontend / 3D.**

| Option | WebGPU | Fit for a pipe-network viewer | Persian/RTL | Verdict |
|---|---|---|---|---|
| **TS + Three.js (current)** | Three.js 0.187 is installed; the app defaults to `WebGLRenderer` and keeps optional WebGPU disabled | Native fit for a viewer | Full control (CSS direction/RTL) | **Stay for the demo**; measure and validate any future production renderer before claiming scale |
| **react-three-fiber** (34.2 k★) | inherits Three | Declarative scene graph, but a reconciler over 100 k+ pipes needs instancing anyway | via react-i18next | Optional ergonomics win |
| **Babylon.js** (26.6 k★, 180 k dl/mo) | native `WebGPUEngine` in core | Heavier (~1 MB gz, *unverified*), stronger built-ins (picking, gizmos, inspector, glTF) | canvas GUI → manual bidi | Only if you outgrow Three's tooling |
| **SvelteKit + Threlte** | via Three | Clean, small bundle | fine | Viable rewrite, low payoff |
| **Blazor WASM (one language, C# everywhere)** | no | multi-MB runtime + JS-interop per draw call; still needs a JS 3D lib | good (`CultureInfo`, RTL) | No — worst of both worlds |
| **Unity / Godot / Flutter** | heavy web exports | wrong tool for a browser BIM widget | varies | No |
| **ReScript / Elm** | hand-written Three bindings / none | no | no | No |

**WebGPU reality (caniuse, fetched 2026-12-06):** 86.5% full + 3.3% partial. Chrome/Edge 113+, Android Chrome, iOS Safari 26+, **Firefox still flag-only**, not default on Linux. Keep WebGL as the default path in both Three and Babylon; treat WebGPU as progressive enhancement.

---

## 5. Recommendations

### Primary recommendation — *do not migrate; upgrade in place*

The stack is not the bottleneck. 760 lines of C# and 410 lines of TSX are a rounding error next to the IFC + native-core integration cost, and a rewrite would have to re-establish every NFPA reference value from scratch. Concrete, high-leverage work that needs no language change:

| # | Action | Why | Effort |
|---|---|---|---|
| 1 | **Fix and pin the numerics first** (Hazen-Williams /2.31, tree flow accumulation, real GGA, pump curve) with **exact-value regression tests** | `.audit/AUDIT_REPORT.md` findings A1–A5 are the actual risk; tests are also the migration contract if you migrate later | days–weeks |
| 2 | **Delete `fpjson`; adopt a real JSON library in the core** (RapidJSON/nlohmann, or serde if Rust) and version the C ABI contract | ~250 lines of hand-rolled parser with a BMP-only `\\u` decoder is the single most fragile interop surface | hours–days |
| 3 | **Move to C++23** (`expected`, `mdspan`, `format`, `from_chars`) and replace the "success=true on non-convergence" pattern with `std::expected` | Free ergonomics + kills a whole bug class; no ABI change | days |
| 4 | **Source-generate `NativeMethods.cs`** (`LibraryImport` + `csbindgen`-style generation) instead of hand-maintaining 10 `DllImport` declarations | Removes a whole class of signature-drift bugs across the C ABI | hours |
| 5 | **Frontend: replace mock geometry with real model data and add renderer-scale instrumentation** | The current demo uses a small hard-coded scene; WebGPU is disabled and the historical 1M-primitive FPS report is `NOT_RUN` | TBD |
| 6 | **Keep .NET 8 JIT + xBIM.** Do not adopt NativeAOT until you actually need <100 ms cold start | AOT is incompatible with xBIM's reflection model and with EF Core | — |

### If you *do* migrate the core: **Rust**, behind the existing C ABI

Rust is the only candidate that improves both dimensions at once — memory safety in a safety-critical codebase *and* a zero-cost C ABI your C# backend consumes unchanged, plus the only serious WASM path if the solver ever moves into the browser. It scores 4.10 vs C++'s 4.25, i.e. it is a genuine trade, not a clear win.

Suggested sequence, deliberately incremental:
1. Keep C++ as the authority; add **Rust as an isolated module behind the same C ABI** for the highest-risk, lowest-coupling piece first — the JSON rule engine or the IFC/STEP reader (both are parsing-heavy, safety-sensitive, and have no performance criticality).
2. Once that boundary is proven in CI (same golden outputs, bit-for-bit), port `fire_alarm` (pure scalar math, ~1 file), then `seismic_bracing`, then `hydraulics`, then `clash_detection`.
3. Only after the numeric regression suite is green on both implementations do you flip the authority.
4. Keep `c_api.h` byte-identical throughout; `csbindgen` regenerates `NativeMethods.cs`.

### Explicitly rejected, with the reason

- **Zig** — pre-1.0 (0.17 removed syntax), thin numerics/IFC ecosystem; revisit after 1.0.
- **Go** — cgo is a poor host for a numerics DLL, and there is no C-ABI export; no IFC library.
- **Java/Kotlin** — Vector API still incubating (JEP 508); weak IFC; no upside over .NET here.
- **Julia** — AOT (`juliac --trim`) shipped in 1.12 but is unusable if anything reachable does dynamic dispatch; keep it as a **reference oracle** for validating GGA results, not as a shipping core.
- **Mojo** — 1.2.0, Apache-2.0, but conda-only distribution (`rattler-build` + `mojo precompile`) and vendor-stated perf; too young.
- **Ada/SPARK, Fortran** — formal proof and LAPACK are not on this project's critical path; the talent pool cost outweighs a 3k-line core.
- **Blazor WASM / Unity / Godot / Flutter** — a browser BIM viewer needs WebGL/WebGPU and a thin JS layer; multi-MB runtimes and per-draw-call interop are strictly worse.
- **Rust for the *backend*** — you would rewrite xBIM. Rust belongs in the core, behind the ABI, not in the API tier.

### Secondary option, if IFC becomes a bottleneck: **Python + IfcOpenShell as a sidecar**

If IFC import/export grows beyond what xBIM comfortably handles (large Revit exports, IFC4x3, geometry healing), add a **Python FastAPI sidecar using IfcOpenShell** rather than replacing the .NET API. That keeps the typed C# domain model and the existing P/Invoke path, and puts the one capability Python genuinely owns in its own process. ([IfcOpenShell](https://ifcopenshell.org/))

---

## 6. What was *not* verified

- No benchmark was executed on this host. Its toolchain is **.NET SDK 11.0.100 + Node 26.13** and nothing else: `cmake`, `cl`, `clang`, `g++`, `rustc`, `cargo`, `go`, `java`, `zig`, `julia` and `python` are all absent from PATH (`py.exe` is the only Python launcher, and `core/build` is a stale artifact from another machine). The C++ core therefore **cannot be built or run here**, and all performance claims are sourced from published benchmarks rather than measured.
- faer-vs-Eigen sparse timings, any Rust-vs-C++ sparse-solver microbenchmark, and Zig's 1.0 timeline could not be confirmed.
- `learn.microsoft.com` was unreachable during research; NativeAOT claims were cross-checked against the dotnet docs mirror and the ASP.NET Core AOT compatibility table via the research agent.
- Container image sizes and cold-start times are marked *(unverified)* throughout — no `docker build` or `dotnet publish` was run.
- xBIM's behaviour under `PublishAot=true`/trimming is inferred from its reflection-based design, not from a published statement.
