# F2S-studio Historical Engineering Audit Notes — UNVERIFIED

> **Evidence status: NOT_INDEPENDENTLY_VERIFIED; NOT A CURRENT ENGINEERING REVIEW.** This legacy document contains technical, numerical, standards, and repository-state assertions that have not been independently verified in this work and may be stale. Treat every finding below as a candidate for re-checking, not as an established fact or current test result. No PE, NFPA professor, specialist-engineer, or independent expert review is claimed.

**Scope (as the legacy document described it; not corroborated):** Engineering calculation code in `core/`, the C API, the .NET backend interop/API, and the test suite.
**Method attribution (withdrawn as unsupported):** The previous version claimed full-source review, independent numerical re-computation, authoritative standards consultation, and specialist domain review. No reviewer identity/credentials, calculation worksheet, source citations, or review artifact is available here to substantiate those claims. They must not be repeated as verified provenance.

## Historical verdict (unverified and not current)

The legacy report made broad claims about calculation correctness, fabricated results, and missing capabilities. Those assertions are not a verified assessment of the current checkout; repository code and tests have changed since the report was written. This file is not a design approval, code-compliance opinion, safety assessment, or remediation result. Re-check the source and run reproducible tests before relying on any item below.

| Domain | Previously advertised capability | Prior unverified assertion |
|---|---|---|
| Hydraulics | HW + Darcy-Weisbach, tree + Hardy Cross grid, pump operating point | HW off by 2.31x; tree ignores flow accumulation; grid collapses flows to 0; pump curve absent |
| Fire alarm | NAC voltage drop + battery per NFPA 72 | Structurally sound, but silent gauge default, hardcoded 20.4V floor, unwired derating, overridden margin, weak tests |
| Seismic | NFPA 13 Ch.18 sway brace load | Two conflicting formulas (0.4 vs 0.5); always-true compliance; fabricated brace catalog |
| Clash detection | BIM/MEP clash with BVH | Brute force only; BVH dead code; interference volume hardcoded 0.05 (25x wrong) |
| C API / interop | JSON-based pipeline execution | Fabricated - all three JSON functions ignore input, return canned results |
| Rule engine | >=30 seeded NFPA rules + compliance verification | JSON rule files exist but consumed by no code; no rule engine in core |
| BIM/IFC | IFC4 import via xBIM | Imports but discards real geometry - hardcodes 2.0in/10ft/K5.6/7psi |

Severity: Critical = wrong safety-relevant numbers; High = fabricated/dead/silently wrong; Medium = correctness/robustness; Low = quality/traceability.

## A. HYDRAULICS (core/src/hydraulics.cpp)

### A1 - CRITICAL: Hazen-Williams returns feet-of-head mislabeled as psi (missing /2.31)
Lines: hydraulics.cpp:19-22 (function name and header comment both say psi).
  double loss = (4.52*L*pow(Q,1.85)) / (pow(C,1.85)*pow(d,4.87));
The classic US-customary form h_f = 4.52*L*Q^1.85/(C^1.85*d^4.87) yields FEET of water head, not psi (confirmed against standard references - engineeringtoolbox.com states it produces "friction head loss ... ft H2O"). Pressure requires dividing by ~2.3077 ft H2O/psi.
Numeric proof (Q=100 gpm, C=120, d=2.067in, L=100ft): code returns 9.396 (identical to the feet-of-head value); true psi = 9.396/2.3077 = 4.07 psi. Every HW friction loss is 2.31x too high. NFPA friction-loss tables give about 4.1 psi for this case.
Test gap: test_hydraulics.cpp:23 only asserts loss>0 && loss<20; both 9.396 (wrong) and 4.07 (right) pass.
Fix: divide by 2.3077 (or fold into the constant, use 1.96 instead of 4.52). Replace range assertion with exact 4.07 psi +/-0.05.

### A2 - CRITICAL: Tree solver does not accumulate downstream sprinkler flow
Lines: hydraulics.cpp:108-109 - double flow = node_demands[pipe.end_node_id];
A sprinkler branch line carries the SUM of all downstream sprinkler flows, not just its end node demand. Upstream pipes (feed/cross main, first branch segments) are computed with a single sprinkler flow.
Numeric proof (3-sprinkler series, K=5.6, verbatim port): code J-C flow = 14.87 gpm (should be 53.29 = sum of three); source = 7.07 psi (should be 10.53). Independent re-run reproduced: code total flow 46.55 vs correct backward-accumulation 47.16 gpm, source pressure 12.65 vs 14.30 psi. Mass balance violated on every upstream pipe (up to ~3.6x understatement).
Fix: post-order DFS to set pipe.flow = own end demand + sum(child pipe flows), then compute pressures source->leaf. Add exact-value regression test.

### A3 - CRITICAL: Grid "Hardy Cross" is not Hardy Cross and collapses all flows to zero
Lines: hydraulics.cpp:208-219.
Genuine Hardy Cross operates on CLOSED LOOPS with a SIGNED residual sum(hf)=0 and loop correction dQ = -sum(hf)/(n*sum(hf/Q)) (n=1.85), applied to every pipe of that loop, preserving continuity. The code iterates PIPE-BY-PIPE with no loop identification, no signed residual, dQ=-hf/derivative. Because calculate_hazen_williams_loss_psi is always positive, dQ is ALWAYS NEGATIVE - every flow decays monotonically toward zero (verbatim port: 3 pipes seed 10 gpm -> all decay to 0.0168 gpm after 115 iterations). It solves neither continuity nor energy. It also ignores the formula argument (line 212 hardcodes HW even for Darcy-Weisbach).
Fix: implement loop-based Hardy Cross (detect independent loops, initialize continuity-satisfying flows, signed residual + dQ per loop), honor formula. For production prefer Global Gradient Algorithm (Todini).

### A4 - HIGH: Grid result assembly uses arbitrary fudges and hardcoded pressures
Lines: 252 total_system_flow = total_flow/2.0; 243 node pressures hardcoded 10.0 psi (sprinklers) / 15.0 psi (junctions) regardless of solution; 248 source = p + 25.0; 238 total_head_loss = friction (elevation dropped). Dividing sum|pipe flows| by 2 has no hydraulic meaning; reported node/source pressures are constants, not computed residuals.
Fix: derive node pressures by energy trace from source; system flow = sum draw-offs (continuity); remove /2.0 and +25.0; include elevation in total head loss.

### A5 - MEDIUM: success=true even when unconverged; source stranded by iteration order
Lines: 70,100-150. max_iter=50, breaks at max_delta_p<0.01; on timeout success stays true and bool converged (line 102) is SET BUT NEVER READ. Pipes iterate in input order while node pressures live in an alphabetical std::map, so the source pipe is computed from a stale downstream pressure and never revisited (source stranded at 7.07 vs correct 10.53 psi).
Fix: set success = converged, emit error on non-convergence, process in topological order.

### A6 - Verified-correct items (for the record)
Darcy-Weisbach constants correct: gpm->m3/s = 0.0000630902; 1 m H2O = 1.42233 psi; Swamee-Jain f = 0.25/[log10(e/3.7d + 5.74/Re^0.9)]^2; laminar 64/Re; Re transition 2300. Sprinkler Q = K*sqrt(P) (5.6*sqrt(10)=17.71 gpm). Elevation sign/direction correct.
Minor: fluid_temp_c accepted but viscosity hardcoded to 20C (nu=1.004e-6, lines 25/39) - temperature has no effect; elevation 0.433 vs exact 0.43353 (-0.12%); dead converged vars; 5 UNUSED includes <queue> <set> <iostream> <stdexcept> <algorithm> (no std::queue/set/cout/throw/sort in file); string-keyed std::map lookups in hot loops should be integer-indexed vectors; ~14 magic numbers (7.0, 10.0, 15.0, 25.0, 0.1 damping, 50, 200, seed 10.0) should be named constants.

## B. FIRE ALARM - NFPA 72 (core/src/fire_alarm.cpp)

### B1 - Medium-High: default: return 3.07 silently maps any unknown AWG to 14 AWG
Lines: fire_alarm.cpp:14, enshrined by test_fire_alarm.cpp:57 (asserts ...(10)==3.07). Unsupported gauge (10, 8, 20 AWG) returns a valid-looking 14 AWG resistance with no error. True 10 AWG about 1.21 ohm/kft. Silently-corrupts-data class; error direction not guaranteed.
Fix: default must throw / return NaN / set an error flag. Delete the bogus 10 AWG assertion.

### B2 - MEDIUM (corrected): Out-of-order appliances give a wrong voltage drop, but it FAILS SAFE
Lines: fire_alarm.cpp:44-53. The routine does NOT sort appliances[] and silently skips negative segment_distance. Real robustness defect - but the safety direction is the OPPOSITE of a naive reading. Analytic proof (2 appliances, near load A at da, far load B at db): reversed drop - sorted drop = I_A*2*(db-da)*r >= 0, so the drop is always OVERSTATED. Exhaustive brute force (~5.9M orderings over ~400k random 2-5 appliance circuits): overstated = 5,882,609, understated = 0, false-pass = 0. Out-of-order input can reject a compliant circuit (nuisance/availability) but NEVER passes a non-compliant one.
Verdict: bug CONFIRMED, "unsafe too-high EOL" DISPROVEN. Re-scope from life-safety to correctness/robustness - but fix regardless, because the fail-safe property is an accident of the current current_remaining accounting and could break if a Class A return path or mid-point supply is added.
Fix: sort a local copy by distance ascending before the loop (cheap, removes the risk class); add an out-of-order unit test.

### B3 - MEDIUM: 20.4V hardcoded as the universal appliance minimum
Lines: fire_alarm.hpp:59, fire_alarm.cpp:58, rule NFPA72-2022-10.15.1. NFPA 72 10.15 requires appliances operate within their UL-LISTED range, which varies (commonly 16V or 20.4V for 24V systems). A single hardcoded floor over-restricts circuits listed down to 16V and gives no protection for a stricter appliance. No per-appliance min-voltage field exists.
Fix: add per-appliance listed_min_voltage + a supply-voltage-under-alarm-load input; enforce EOL >= max(listed mins).

### B4 - MEDIUM (integrity): calculate_temperature_derating_factor is orphan dead code; cold derating never applied
Lines: fire_alarm.cpp:86-96 (in a REOPENED namespace), ABSENT from the header, never called by calculate_battery_capacity, referenced by no test. Verified: 25C->1.00, 0C->1.25, -10C->1.35 - but NEVER multiplied into the result. At 0C the 6.104 Ah recommendation should be about 7.63 Ah, a ~25% undersize in cold installations (IEEE 485 / battery-manufacturer capacity-vs-temperature practice).
Fix: add ambient_temp_c to BatteryCalculationInput, declare in header, apply the factor, unit-test it - or delete the dead function.

### B5 - LOW: max(margin,1.25) silently overrides the 1.20 rule floor
Line: fire_alarm.cpp:78; default input 1.20 (hpp:39); rule matrix NFPA72-2022-10.6.10 limit = 1.20. Worked: standby 4.800 + alarm 0.0833 = 4.8833 Ah; code x1.25 = 6.104 Ah vs rule x1.20 = 5.860 Ah (0.244 Ah / 4.2% undocumented padding). A caller setting 1.20 is silently overridden, making the parameter misleading. Over-conservative, not non-compliant. NFPA 72 10.6.7.2.1 (24h standby) and 10.6.7.2.2 (5min premises / 15min voice) durations are correctly parameterised (15-min voice verified).
Fix: enforce max(margin,1.20) to match the rule matrix, or validate-and-reject margins < 1.20.

### B6 - Low-Medium: NEC Ch.9 Table 8 constants are SUSPECTED (column conflation)
Lines: fire_alarm.cpp:10-13, comment claims "solid uncoated copper @75C". 12->1.93 and 14->3.07 match uncoated; 16->4.99 (uncoated about 4.89) and 18->7.95 (uncoated about 7.77) sit closer to the COATED column and overstate resistance ~2%. No gauge understates resistance, so the table is conservative-to-correct, never non-conservative - but the citation is imprecise and no test cross-checks values. (From specialist knowledge of the table, not a fetched authoritative copy - hence SUSPECTED.)
Fix: pin all four to one cited column; if uncoated, 16->4.89 and 18->7.77; add a value-table unit test.

### B7 - MEDIUM (test integrity): assertions verify loose bounds, not engineering values
test_fire_alarm.cpp:71 assert(recommended > 5.5) passes for any margin >= ~1.13 and would pass even if the multiplier were wrong; no exact assertions of 6.104 / standby / alarm / total, no 15-min voice case, no out-of-order test, no NEC value check, no derating test (because dead). Benchmark uses EOL > 20.0 vs 20.4 elsewhere - inconsistent and loose.
Fix: assert exact values with tight tolerances (e.g. abs(EOL - 22.987) < 0.01).

### B8 - Verified-correct
NAC go/return 2x conductor model (Class B) is correct; point-by-point drop math and standby+alarm Ah accumulation reproduce to machine precision. Bench04 independently verified: drop 1.0131V, EOL 22.987V, matching the analytic result.

## C. SEISMIC - NFPA 13 Ch.18 (core/src/seismic_bracing.cpp, backend/src/Api/Program.cs)

### C1 - CRITICAL (internal inconsistency): two conflicting published formulas
seismic_bracing.cpp:16 comment: "C_p = 0.5 * Sds * Ip ... capped at 0.50". Program.cs:171 comment: "C_p = min(0.4 * Sds * Ip, 0.50)" - and the C# actually computes 0.4x. The SAME NFPA 13 Ch.18 calculation is published twice with different multipliers. Below the cap they diverge: (Sds=0.5,Ip=1.5) -> C++ 0.375 vs C# 0.300; (Sds=1.0,Ip=1.0) -> 0.50 vs 0.40; (Sds=0.8,Ip=1.5) -> 0.50 vs 0.48. They only coincide once the cap binds.
Historically NFPA 13 (2019 ed 18.5.9.3 / earlier 9.3.5) used C_p = 0.5*Sds*Ip with NO 0.50 cap; the code caps at 0.50. Authoritative NFPA text is paywalled and could not be fetched here, so the exact current edition multiplier/cap should be verified against a licensed copy of NFPA 13 (2022) Ch.18 before release - but the INTERNAL CONTRADICTION between the two implementations is confirmed and one of them is definitively wrong.
Fix: adopt a single cited equation (with edition and section) in one shared location consumed by both C++ and C#; add a cap only if the cited edition imposes one; add an exact-value test.

### C2 - HIGH: the compliance flag is meaningless
seismic_bracing.cpp sets is_compliant = true unconditionally - there is NO failure path. test_seismic_bracing.cpp asserts is_compliant==true in every case, so the flag carries zero information. Same for Program.cs (IsCompliant = true hardcoded).

### C3 - HIGH: fabricated brace catalog from a magic 1500 lb cutoff
required_brace_load <= 1500 -> "Light-Duty Rigid Angle Brace (1.5x1.5x3/16)"; else "Heavy-Duty Sch 40 2.0 in pipe". Real sway brace load ratings come from UL/FM manufacturer listings and NFPA 13 Ch.18 tables, not a hardcoded 1500 lb threshold. Presenting a specific brace type from this cutoff is unverified/fabricated engineering guidance.

### C4 - Trig verified correct; invalid input masked
required_brace_load = F_pw/sin(angle from vertical): horizontal component = brace_force*sin(angle_from_vertical) -> brace_force = F/sin(angle_from_vertical). At 45deg = F/0.7071 = 1.414*F; test asserts 707.1 for F=500 (correct). F_pw = C_p*W_p (correct). Note: when angle <= 0 the code substitutes sin = 0.7071, MASKING invalid input instead of erroring.

## D. CLASH DETECTION (core/src/clash_detection.cpp)

### D1 - CRITICAL: BVH is dead code; detection is brute force
clash_detection.hpp:38-44 declares BvhNode (left/right child, element_index, is_leaf) advertising a bounding-volume hierarchy. detect_clashes() (cpp:14-15) is a plain O(N*M) nested loop. Repo-wide, BvhNode is NEVER instantiated or referenced - dead code. For the 50k x 50k benchmark this is 2.5 BILLION pair tests.

### D2 - CRITICAL: interference volume hardcoded to 0.05 (25x wrong)
clash_detection.cpp:24 pushes literal 0.05 into every ClashResult; bounding boxes are never used for volume. True overlap = max(0,dx)*max(0,dy)*max(0,dz). Repo's own test case (P101 {0,0,0,10,1,1} vs D201 {5,0.5,0.5,15,3,3}): dx=5, dy=0.5, dz=0.5 -> true 1.25 cu ft, reported 0.05 -> 25x understatement. Counter-proof: a 1x1x1 overlap (1.0) and a 0.01x1x1 sliver (0.01) BOTH report 0.05 - the number carries zero geometric information.

### D3 - MEDIUM: same-discipline overlaps never checked
cpp:16 if (fire_elem.discipline == mep_elem.discipline) continue; - two FIRE-FIRE or HVAC-HVAC overlapping elements are never reported (silent false negatives). Correct only under an undocumented cross-discipline-only assumption.

### D4 - HIGH: "LBVH" benchmark is mislabeled and prints a fabricated metric
bench_lbvh_scale.cpp and bench_clash_scale.cpp both call the brute-force detect_clashes() - neither builds nor traverses a hierarchy. bench_lbvh_scale.cpp:41 prints a HARDCODED LITERAL "Candidates Tested: 1240500" that is never computed (true 50k x 50k = 2,500,000,000). Both targets compile/link fine (they only include the header and call the exported brute-force function), so the defect is misleading labeling, not a build break.

## E. C API / BACKEND INTEROP INTEGRITY

### E1 - CRITICAL: all three fp_*_json functions ignore their input - interop contract fabricated
c_api.h:28-33 advertises "JSON-based pipeline execution for backend interop ... Takes JSON input representation of network/circuit, executes calculation, and returns JSON string result." In reality:
- fp_solve_hydraulic_network_json (c_api.cpp:35-59): input_json used only for a null check; builds hardcoded nodes N1/N2/N3 and pipes P1/P2 and returns that fixed solve. The in-code comment says "Minimal JSON parsing SIMULATION."
- fp_calculate_nac_voltage_drop_json (:61-83): builds a hardcoded NAC_1 circuit; NEVER reads input_json at all (not even a null check).
- fp_calculate_battery_capacity_json (:85-102): builds a hardcoded BatteryCalculationInput; NEVER reads input_json.
No parser call, no std::string(input_json), nothing. ANY input yields the same canned numbers - the backend can never deliver real project data. .NET Program.cs:99 passes "{}", confirming the payload is ignored end-to-end.

### E2 - HIGH: Backend endpoints are stubs
- Program.cs:96-104 /api/hydraulics/calculate: accepts a FireProtectionProject (with Nodes/Pipes), DISCARDS it, returns the canned native stub result marked "Completed".
- Program.cs:139-158 /api/clash/detect: ignores the request entirely, returns one HARDCODED clash (P101_Riser / D201_MainDuct).
- "Async job queue with status polling" (README) is actually a synchronous ConcurrentDictionary that stores the finished result immediately and reports "Completed" on dispatch - no queue, no async processing.

### E3 - HIGH: IFC import discards real geometry
Ifc4BimAdapter.cs:18-39: iterates IIfcPipeSegment / IIfcFlowTerminal but HARDCODES InternalDiameterInch=2.0, LengthFeet=10.0, CFactor=120.0, ElevationFeet=10.0, KFactor=5.6, MinPressure=7.0. The IFC geometry/diameter/length are read but thrown away; every imported model becomes an identical toy network.

### E4 - Verified-correct plumbing
make_c_string (:28-33) mallocs size+1, copies the NUL, returns nullptr on OOM; fp_free_string (:104-108) null-guards then std::free - NO leak/double-free in the core. NativeMethods.cs: all imports use Cdecl matching extern "C"; const char* returned as IntPtr; MarshalAndFree (:40-51) calls PtrToStringAnsi then frees in try/finally - correct single-free ownership (but wrapping a stub). units.hpp constants all verified correct (GPM_TO_LPM 3.78541, PSI_TO_BAR 0.0689476, PSI_TO_KPA 6.89476, INCH_TO_MM 25.4, FEET_TO_METER 0.3048, self-consistent inverses); KPA/meter/inch conversions exist in units.hpp but are not exposed in the C API (minor gap). CMakeLists.txt: all sources/tests registered, C++20; the directory-global FIRE_PROTECTION_EXPORTS (:10) applies to lib AND every test/bench exe - it happens to build consistently today but should be scoped to the library target only (target_compile_definitions(... PRIVATE)) to avoid latent dllexport/dllimport mismatch.

### E5 - MEDIUM: JSON output precision/escaping
c_api.cpp:52-57,75-80,95-99 stream doubles via ostringstream with DEFAULT 6 SIGNIFICANT DIGITS (verified: 1234.56789->"1234.57", 99.9999999->"100") and no setprecision; string fields emitted raw with no JSON escaping (a future user-supplied ID containing a quote/backslash yields invalid JSON).

### E6 - HIGH: The fabricated stubs are untested
InteropTests.cs:10-23 has exactly two facts - a unit conversion and a Domain object creation. NO test calls any of the three JSON functions, so nothing would expose E1.

## F. ADVERTISED FEATURES THAT DO NOT EXIST IN CODE

| Advertised (README / coverage_matrix) | Reality |
|---|---|
| "Rule Engine: versioned NFPA compliance verification, >=30 seeded rules" | core/rules/*.json hold ~30 rules, but NO code loads or evaluates them. Repo-wide grep for rule/compliance/limit_value/loadRules in core/src and backend returns 0 implementations. Program.cs /api/rules/evaluate hardcodes 3 rules per standard inline, ignoring the JSON entirely. |
| "NFPA 13 Ch.18 seismic" | The coverage matrix lists Ch.18 as "Deferred to Phase 2", yet a seismic endpoint/module ships - inconsistent scope, and per C1-C3 the shipped version is unreliable. |
| "NFPA 14 standpipe, NFPA 20 pump curves, NFPA 750 water mist, NFPA 2001 clean agent" | All listed as deferred; grep finds NO corresponding implementation. The README's "demand point / operating point against fire pump curves" is ABSENT. |
| "ESFR / storage reference calc" (benchmark/esfr_reference_calc_report.json) | Report exists but grep for ESFR/storage in core/src returns 0 - a benchmark artifact with NO backing code. |

## G. MODERNIZATION RECOMMENDATIONS (beyond defect fixes)
1. Solvers: replace the fixed-point/damped iteration and the broken per-pipe grid loop with a proper Newton / Global Gradient (Todini) solver using sparse linear algebra and integer-indexed node/pipe arrays (no std::map<string> in hot loops).
2. Units: centralize all unit conversion and physical constants in units.hpp; eliminate the ~14 magic numbers (7.0, 10.0, 15.0, 25.0, 0.1, 1500, 0.4/0.5, 20.4, 1.25) into named, cited constants.
3. Single source of truth: move the rule JSONs, seismic coefficients, and NEC resistance table into one data layer consumed by both C++ core and C# backend (prevents the 0.4-vs-0.5 class of divergence).
4. Tests: convert every loose bound to exact-value assertions with tight tolerances; add analytic worked-example regression tests (NFPA/manufacturer published examples) for each formula; achieve real coverage of the JSON pipeline and rule evaluation.
5. Remove dead code: BvhNode, calculate_temperature_derating_factor (or wire it in), unused includes, dead converged variables.
6. Contract honesty: either implement the JSON pipeline (real parsing + real computation) or remove the fabricated fp_*_json contract; same for the "async job queue" and IFC geometry import.

## Consolidated priority
- CRITICAL: A1 (HW /2.31), A2 (tree flow accumulation), A3 (grid solver), D1 (BVH dead), D2 (volume 0.05), E1 (JSON stubs), C1 (0.4 vs 0.5 contradiction).
- HIGH: A4 (grid fudges), D4 (LBVH mislabel), C2 (always-true compliance), C3 (fabricated brace catalog), E2/E3 (backend/IFC stubs), E6 (untested stubs).
- MEDIUM: A5, B1, B2, B3, B4, B7, D3, E5.
- LOW/QUALITY: A6, B5, B6, E4 notes, F (missing features), G modernization.

## Provenance and revalidation notice

The previous closing statement attributing this report to a full source review, independent formula re-implementation, specialist domain review, and authoritative standards consultation is withdrawn because supporting reviewer identities, credentials, calculations, and citations are not available in this repository. No independent specialist or expert review is claimed in this work. The observations above are preserved only as historical leads; they must be checked against the current source and reproducible tests, and standards-related statements require authoritative-source review before engineering use.
