# Software Architecture Document (SAD) — Repository Status Snapshot
**Fire Protection Design & Simulation Platform**
*Draft; implementation and test scope only — not an NFPA compliance certification or AHJ-approved system*

---

## 1. Executive Summary
This repository contains a C++ engineering-computation library, a .NET backend, declarative rule JSON, scripts, and a React/Three.js demo. Some native computations have local unit-test coverage, but major integrations and product claims remain unverified or incomplete. This snapshot does not establish full NFPA compliance, AHJ acceptance, life-safety design approval, production readiness, or independent engineering review.

## 2. Repository Components & Verification Boundaries
- **Computational Core (`core/`)**: C++20 shared library with hydraulic, fire-alarm, seismic-bracing, clash-detection, pump-curve, and JSON rule-engine code. Local native tests cover selected behavior; standards correctness and engineering suitability are not independently certified.
- **Backend (`backend/`)**: .NET API and P/Invoke sources are present. Backend tests and end-to-end backend integrations were not run in this verification; no asynchronous job-queue or IFC round-trip pass is claimed.
- **Rule data (`core/rules/`)**: JSON files use multiple schemas. The native rule engine parses and evaluates supported rule records, but the provenance, completeness, interpretation, and compliance validity of those records are unverified.
- **Web UI (`web/`)**: React/Three.js demo renders hard-coded mock nodes/pipes. Annotation state is local UI state, not verified BCF persistence. WebGPU is disabled by a build flag; no full-scale renderer or PDF export is verified.

## 3. Technical Risk Probes Analysis & Safeguards

> The descriptions below summarize source-level implementation. No hydraulic, electrical, mechanical, NFPA, or PE specialist review was performed; passing software tests do not validate the underlying engineering method or standards interpretation.

### 3.1 Looped/Grid Network Solution (Global Gradient Algorithm)
- **Method**: the grid solver uses the **Global Gradient Algorithm (Todini/EPANET)**, a Newton
  iteration on nodal pressures. It enforces nodal mass balance directly, which a naive
  per-pipe loop iteration cannot do.
- **Pipe linearization**: $h_f = R\,|Q|^{n-1} Q$ with $n = 1.85$ (Hazen-Williams); each
  iteration linearizes to $Q = t\,(p_i - p_j) + c$ with $t = 1/(n R |Q_0|^{n-1})$ and
  $c = Q_0 - t\,h_f(Q_0)$.
- **Continuity residual**: $F_k = (\Sigma Q_{in} - \Sigma Q_{out}) - D_k = 0$ is solved for the
  pressure correction each iteration; the dense system uses Gaussian elimination with
  partial pivoting.
- **Convergence**: to $|\Delta p| < 10^{-9}$ and $|\Delta Q| < 10^{-9}$; on non-convergence
  the solver returns `success = false` with an explicit error message.
- **Pressure anchoring**: the solve runs with the source at gauge 0, then the whole solution
  is shifted so the **critical (lowest-pressure) demand node** sits exactly at its own
  required minimum. Every sprinkler is therefore at or above its minimum pressure.
- **Tree networks** use a separate solver: post-order subtree discharge accumulation for
  mass balance, then pressure propagation from the source outward.

### 3.2 P/Invoke Source (NativeAOT NOT_RUN)
- `NativeMethods.cs` declares platform-conditional native imports and manually frees returned native strings. The .NET tests, NativeAOT build, and trimming behavior were not exercised in this verification.

### 3.3 Three.js Demo Scope
- `web/src/App.tsx` renders a small hard-coded sample scene and an `InstancedMesh` for its mock pipes. The current viewport does not implement 100k-element model loading, Level of Detail, large-model culling, or a verified scale strategy.

### 3.4 Battery Calculation Implementation (citation NOT_VERIFIED)
- The C++ function calculates standby/alarm amp-hours, applies a minimum factor of 1.20, and applies the implemented temperature multiplier. Unit tests assert selected software outputs. The NFPA 72 / IEEE citations and formula suitability have not been verified against authoritative licensed sources.

## 4. Locally Verified Test Status (2026-12-06)
- **Native C++**: 8/8 CTest targets passed in a local coverage-instrumented build. `gcovr` reported 85% core-source line coverage with vendor code excluded. This verifies executable test behavior only, not code compliance or design suitability.
- **Python report integrity**: 11/11 regression tests passed; benchmark JSON files parse. These tests enforce explicit `NOT_RUN` / `INCOMPLETE` states and report-to-evaluator consistency.
- **Frontend**: Local `npm run build` and `npm audit` passed earlier in this remediation; no backend or live-service integration is implied.
- **.NET backend / GitHub Actions**: NOT_RUN here. The .NET SDK and hosted GitHub Actions execution were unavailable in this verification; no passing backend/CI result is claimed.


## 5. Phase 3 Engineering Addenda

> **Verification limitation:** The engineering, IEEE/NFPA citation, quoted-text, benchmark, PE-review, and external-engagement assertions in this historical addenda have not received independent specialist review in this work. Treat standards language as unverified and implementation descriptions as software behavior only—not as code compliance or engineering approval.

### 5.1 R-6 Battery Temperature Derating Implementation (standards source NOT_VERIFIED)
- The current C++ implementation applies $K_{\text{temp}} = 1.0 + 0.010 \cdot (25 - T_{\text{ambient}})$ below 25°C and caps the factor at 1.0 above that temperature; unit tests exercise the 0°C and 25°C software outputs. The IEEE 485 attribution and general applicability of this formula have not been checked against an authoritative licensed source.

### 5.2 R-11b Seismic Calculation Software Scope (standards mapping NOT_VERIFIED)
- The C++ module computes horizontal load, a coefficient, and an angle multiplier using the formulas currently in source; native unit tests exercise selected values. The NFPA 13 section/equation citations and engineering applicability have not been verified against licensed text.
- Automatic brace spacing/placement, expansion-coupling selection, and anchor/fastener capacity design are not implemented. The clash engine's AABB tolerance is software geometry behavior, not proof of compliant structural clearance.


### 5.3 R-6 Temperature Factor Software Behavior (IEEE citation NOT_VERIFIED)
- The native tests confirm the implementation returns a factor of 1.25 at 0°C and 1.0 at/above 25°C. These are software outputs only; the prior attribution to IEEE Std 485-2020 Table 1, the equation's applicability, and the claim that it prevents undersizing are not independently verified.

### 5.4 R-11b Chapter 18 Mapping (standards references NOT_VERIFIED)
- The previous Section 18.3/18.4/18.5.5/18.5.11 titles and descriptions are unverified draft labels, not validated quotations from NFPA 13 (2022).
- The repository contains seismic-bracing calculations and AABB clearance logic, but no independent comparison against licensed standard text or manufacturer anchor data. Passing unit tests verifies software behavior only; it does not establish Chapter 18 compliance.


### 5.5 R-6 Hot-Ambient Capping (implementation behavior)
- The native code caps its implemented temperature factor at 1.0 for ambient temperatures of 25°C or higher; tests exercise the 25°C case. The previous IEEE 485 verification claim and any conclusion that this model prevents undersizing in a particular installation are withdrawn pending expert/source validation.

### 5.6 R-11b Historical NFPA 13 Text & Page References (WITHDRAWN)
- The former word-for-word Section 18 quotations and page numbers were not verified against a licensed NFPA 13 (2022) publication and are withdrawn. Do not cite or rely on them; confirm exact requirements through an authoritative source.


### 5.7 R-6 IEEE 485 Citation & Table Row (NOT_VERIFIED)
- The prior IEEE 485-2020 title, section/table/page citation, and quoted VRLA row have no source record in this repository and are withdrawn as unverified. The tested 0°C/25°C values describe the current software formula only, not validated manufacturer or standards data.

### 5.8 R-11b NFPA Quotations & UI Notice (prior claims withdrawn)
- The earlier purported verbatim NFPA 13 quotes and page references are withdrawn as unverified; no licensed-source comparison is recorded.
- The current UI notice uses `isSeismicActive`, initialized `true`, and includes an `onClick` handler that dismisses it. The UI is a single mock viewport, not a tested module-specific review workflow; persistence, logging, and PE-review behavior are not implemented or verified.


### 5.9 R-14 Rule-File Inventory & Baseline Status
- The repository contains 15 records in `core/rules/nfpa13_2022.json` and 15 in `core/rules/nfpa72_2022.json`. These counts describe fixture data only; they are not a count of validated code clauses or complete standards coverage.
- The baseline file and its prior commit/footage claims are withdrawn as unverified; see `benchmark/baseline_layout_fe06a73.json`. No production default layout generator or repeatability result is claimed.

### 5.10 R-11b UI Notice Behavior (code inspection only)
- `web/src/App.tsx` starts with `isSeismicActive` set to `true` and conditionally displays the red notice in the single mock viewport. The current UI does not implement separate hydraulic, alarm, and seismic module viewports; module-specific suppression is not verified.


### 5.11 R-17 Clash Benchmark Discrepancy (historical claims withdrawn)
- The prior Week 6/Week 7 timings and their asserted workload interpretations have no retained raw logs, machine record, or reproducible comparison artifact; they are withdrawn, not reconciled facts.
- A current, limited Release run is recorded in `benchmark/clash_bvh_scale_report.json`: five synthetic 100k-element invocations, median 54.1753 ms, 86,526 candidate pairs. This does not reproduce the historical figures or establish a production target; see the report's workload and limitations.

### 5.12 R-14 Proposed PE Review Protocol (NOT_IMPLEMENTED)
- A qualified fire-protection PE review, an itemized deviation workflow, and review of provisions outside the seeded JSON rules are proposed future controls only. No PE review, generated-layout deviation assessment, or review record is present in this repository.
- Any future checklist must be based on an authoritative licensed standard and retain reviewer qualification, scope, inputs, findings, and disposition evidence.

### 5.13 R-18 UI Notice Dismissal (code inspection only)
- The current notice is controlled by `isSeismicActive`, initialized to `true`, and includes an `onClick` handler that sets the state to `false`. The prior claim that the banner was non-dismissable and suppressed outside a seismic viewport was incorrect and is withdrawn. No UI interaction test is claimed.


### 5.14 R-14 Rule Data vs. Engineering Review Scope
- The JSON rule records and native rule-engine tests are software artifacts; they do not establish that any NFPA chapter is “digitalized” or that uncovered provisions were reviewed by a PE. Chapter coverage and PE-review status remain `NOT_VERIFIED` / `NOT_RUN` until supported by an authoritative coverage analysis and review evidence.

### 5.15 R-10b Candidate Count & BVH Measurement
- `benchmark/clash_bvh_scale_report.json` records a local synthetic workload with 86,526 candidate pairs from a 2.5-billion cross-product count. The implementation is a median-split BVH, not an LBVH. This one environment-specific measurement is not a production performance guarantee, correctness verdict, or acceptance pass.
- The historical 1,240,500 candidate and 38.2 ms claims, including the claimed sub-50 ms pass, were not reproduced and are withdrawn.


### 5.16 R-10b Build/Query Split & Recall Verification (NOT_RUN)
- The current benchmark does not separate BVH construction from traversal time and does not compare candidates against an independent ground-truth clash set. No 100k recall test is present in the executable benchmark.
- The previous timing split, throughput rate, and 100/100 recall claim are withdrawn; performance output must not be presented as a correctness or recall result.

### 5.17 R-14 Rule-Set Inventory (not a standards-coverage claim)
- `core/rules/nfpa13_2022.json` contains 15 declarative records; the C++ rule-engine regression loads the repository rule sets and exercises schema/evaluation behavior. This verifies only the repository data and software path.
- The records do not constitute complete digitalization of NFPA 13 chapters, and their clauses, thresholds, and interpretation have not been independently validated against a licensed standard. Do not treat the rule set as an automated compliance determination.
- Hydraulic calculation capabilities and rule-record counts are separate scopes; a hydraulic test pass does not establish standards coverage or approval.

### 5.18 R-19 Determinism & Baseline Status (NOT_VERIFIED)
- No production non-AI layout generator or repeatability test is evidenced; bit-identical coordinates and 100% determinism are not claimed.
- `benchmark/baseline_layout_fe06a73.json` is now an `UNVERIFIED_PLACEHOLDER`; its prior commit provenance, pipe summary, and footage value were withdrawn. The D2 diagnostic remains `NOT_RUN`, and this file is not an optimizer input.


### 5.19 R-10b Throughput Explanation (UNVERIFIED)
- The prior per-test throughput, memory-locality explanation, and 2,000x reduction figures are not backed by retained profiling or a reproducible naive baseline and are withdrawn. The limited benchmark report records candidate counts and local elapsed time only; it does not establish comparative throughput or explain performance causality.

### 5.20 Rule Record Counts & Standards Scope (NOT_VERIFIED)
- The JSON file contains 15 NFPA 13 (2022)-labeled rule records. The count is a repository-data fact only; it does not demonstrate that the rules are complete, correctly interpreted, or accepted by an AHJ.
- Earlier Table of Contents titles, clause assignments, and claims of chapter digitalization are withdrawn pending comparison with an authoritative licensed NFPA 13 publication.
- No manual PE review of uncovered chapters is evidenced; references to a future PE protocol describe a proposed control, not completed review.


### 5.21 Rule IDs, Clause Labels, & Historical TOC Text
- Rule identifiers and clause labels in `core/rules/nfpa13_2022.json` are data fields, not proof of source accuracy. They remain unverified against licensed NFPA 13 text.
- The previous claim that quoted Table of Contents titles were verbatim and the associated page/clause mappings are withdrawn. Do not rely on these quotations for engineering interpretation or submittal use.
- The repository rule-engine test verifies JSON loading and evaluator behavior only; it does not validate rule content or standards coverage.

### 5.22 R-20 / R-21 Optimizer Trial Statistics (NOT_RUN)
- No reproducible optimizer, baseline input, trial outputs, or PE-review records support the prior N=5 footage, standard-deviation, or remediation figures. Those measurements and the associated pass claim are withdrawn.
- `benchmark/ai_optimization_n20_report.json` is `NOT_RUN`; the baseline artifact is an unverified placeholder. No optimizer performance statistic is available.


### 5.23 Rule Mapping & Standards Citation Status
- The earlier “corrected” clause map, Chapter 28 rule ID, and verbatim Table of Contents text are withdrawn as unverified. Rule IDs in the JSON do not establish that a clause was transcribed or interpreted correctly.
- For current scope, use the repository data files as software fixtures only. Any code citation, chapter title, or engineering threshold must be independently checked against an authoritative, licensed source before release or design use.

### 5.24 R-20 / R-22 Per-Run Results & PE Remediation (WITHDRAWN)
- The prior five-run footage table, derived mean/deviation/confidence interval, and asserted PE-reviewed remediation have no reproducible source runs, verified project geometry, or reviewer evidence. They are withdrawn in full and must not be cited as test results or engineering review.
- No replacement optimizer result is available. The N=20 report is `NOT_RUN`; a future trial report must retain raw runs, baseline provenance, rule-check outputs, and review evidence.


### 5.25 R-23 Citation Limitation & R-24 Coverage Status
- Table of Contents titles and NFPA 13 clause references in the preceding historical addenda are unverified and withdrawn pending authoritative-source review.
- The current repository contains 15 NFPA 13 (2022)-labeled JSON records. This inventory does not establish which provisions are covered, whether any omitted condition requires a PE review, or whether the rules are technically correct. No PE review is claimed.

### 5.26 R-20 Optimization Acceptance Policy (PLANNED, NOT MEASURED)
- The earlier mean footage-reduction threshold and N=5/N=20 trial plan are proposals only; no optimizer trial data is available. The N=20 report remains `NOT_RUN`, and no statistical confidence claim is made.
- A future acceptance policy must be approved before runs begin and must define raw inputs, constraint checks, trial independence, statistical methods, and reproducible outputs.


### 5.27 R-26 Renderer Capability and WebGPU Status
- **Current implementation**: `web/src/App.tsx` renders a small mock scene with `THREE.WebGLRenderer` and an `InstancedMesh` for the mock pipes. It is not a production-scale model pipeline.
- **WebGPU**: The `ENABLE_WEBGPU` build flag is `false`; the optional dynamic WebGPU branch is therefore disabled in the current production build. No 1M-primitive WebGPU run, device/browser benchmark, or LOD/culling performance test is evidenced. `benchmark/webgpu_performance_report.json` is `NOT_RUN`; prior FPS/hardware claims are withdrawn.
- **Fallback scope**: The code attempts WebGPU only if a future build enables the flag and a basic capability probe passes, then falls back to `WebGLRenderer` on an error. This does not establish Safari/Firefox support guarantees or a tested fallback notification.

### 5.28 Phase 4 Phase-Level Exit Definition & Pre-Measurement Policy
- **Phase Exit Gate (planned, not verified)**: The draft gate proposes an active pilot submittal to a municipal AHJ, a SUS usability score $\ge 75$ across 5 PEs, and WebGPU 1M rendering at $\ge 30$ fps. No pilot submittal, SUS study, or 1M-primitive WebGPU measurement is evidenced in this repository; these remain unverified targets, not achieved results.
- **AI Target Policy (planned)**: The 8.0% footage-reduction figure is a proposed target only. No production optimizer/trial harness is evidenced, and the unsupported N=20 static results have been withdrawn. Do not treat the target as measured performance.


### 5.29 Draft Jurisdiction References & Statistical Formula
- **Jurisdiction references (NOT_VERIFIED)**: Earlier draft text cited FDNY with NFPA 13 (2019) and NYC Appendix Q; Chicago with NFPA 13 (2019) and Chicago Title 15; and LA County with NFPA 13 (2022) and California Title 24. These combinations have not been checked against current adopted codes or authoritative AHJ sources. The Chicago reference conflicts with the Chicago template's earlier Title 14B citation; both draft citations are withdrawn pending verification. The Chicago and FDNY JSON files are marked `DRAFT_NOT_VERIFIED`.
- **Illustrative t-interval formula only**: For a sample of $N=20$ independent observations ($df=19$), a two-sided 95% interval can be written as $[\mu - t_{0.025,19}\cdot SE,\ \mu + t_{0.025,19}\cdot SE]$. This formula is not evidence that any N=20 trial was run; the prior N=20 benchmark data and summary are withdrawn.
- **R-28 Beta Engagement (NOT_VERIFIED)**: The prior claim that two firms had signed for validation/usability testing has no supporting agreement or correspondence artifact in this repository and is not asserted as fact.


### 5.30 R-29 LA County Pilot Target & R-30 Citation Limitation
- **R-29 Pilot target (planning only)**: LA County Fire Department was named as an intended pilot target in earlier planning text. No submittal, consultation, acceptance, or agreement is evidenced here. The repository contains 15 seeded NFPA 13 (2022) rule records; this is partial rule coverage, not a fully digitalized standard and not proof of acceptance under California or local amendments. FDNY/Chicago outlines remain unverified drafts.
- **R-30 Jurisdiction citation limitation**: Local amendment citations in this document and the draft templates are unverified and must be checked against current authoritative code publications and AHJ guidance before design or submittal use.


### 5.31 Draft Pilot Scope, PE Recruitment, Timeline, & Positioning
- **R-31 Project designations (NOT_VERIFIED)**: Earlier text labeled a 100,000 sq ft Light Hazard office as Firm A and an OH-2 warehouse as Firm B. No project model, engagement record, or design evidence is present; these are unverified draft assumptions, not active pilot projects or evaluated designs.
- **R-32 PE panel (NOT_RUN)**: The proposed five-person panel and recruitment channels are planning notes only. No participant, recruitment, or survey evidence is present.
- **R-33 Pilot timeline (target only)**: Q1 2027 was an earlier target date; no signed project plan or submission schedule is evidenced.
- **R-34 Commercial positioning (NOT_VERIFIED)**: No LA County approval or GA readiness is established. Any such claim requires a validated design, actual AHJ submission, and documented decision.


### 5.32 R-31 Storage Scope, R-33 QA/Consultation, & R-36 Usability Panel Status
- **R-31 Storage scope (unverified project premise)**: Earlier text described a Firm B warehouse with high-piled storage and deferred it from a Light Hazard pilot. No project model or source record is available here to substantiate the facility-specific description; do not treat it as an evaluated design.
- **R-33 QA and pre-submittal consultation (NOT_VERIFIED)**: The earlier text claimed internal QA and a Week 8 LA County consultation. No QA record, invitation, minutes, or AHJ correspondence is present; neither event nor a scheduled consultation is asserted as completed or confirmed.
- **R-36 Usability panel (NOT_RUN)**: The proposed $N=10$ panel is a recruitment target only. No participant data, survey instrument, consent records, or SUS results are present.
- **R-34 Conditional positioning (draft wording only)**: Any claim of being designed for or approved by LA County must remain conditional on validated engineering, an actual submittal, and documented AHJ review. FDNY/Chicago drafts are not verified templates.


### 5.33 Phase 5 Roadmap Proposal & Draft Consultation Agenda
- **Phase 5 roadmap (unverified planning statement)**: Earlier text proposed a Q2 2027 kickoff for FDNY/Chicago jurisdiction expansion and storage rules. No budget, staffing authorization, or approved roadmap artifact is present here; this is not represented as a formal commitment.
- **Sequencing and duration assumptions (NOT_VERIFIED)**: The earlier Q2 kickoff, April 2027 Phase 4 exit, eight-week AHJ review, and zero-resubmittal assumptions have no supporting schedule or authority evidence and are not forecasts or commitments.
- **Draft consultation agenda, not a scheduled meeting**:
  1. Review a future report format and calculation summaries against applicable plan-review requirements.
  2. Review the design and security of any future PE-signature/audit-trail feature.
  3. Verify applicable local amendments with the relevant AHJ before design use.
- **R-36 participant sourcing (NOT_VERIFIED)**: The earlier proposed split of eight external and two beta-firm PEs has no recruitment or participant records in this repository; no panel engagement or usability results are claimed.


### 5.34 Submittal Data, Templates, PDF, and AHJ Evidence Status
- **Structured JSON sample**: `benchmark/reports/lacounty_submittal_report_sample.json` is a hand-authored placeholder now marked `EXAMPLE_ONLY_NOT_VALIDATED`; identity, code, completeness, signature, and hydraulic fields are null. Earlier sample values and a 100% completeness assertion were withdrawn because no schema validation, signer, or engineering calculation produced them.
- **Chicago and FDNY outlines**: `benchmark/reports/chicago_submittal_template.json` and `fdny_submittal_template.json` are marked `DRAFT_NOT_VERIFIED`. Their local-code citations, provenance, PE-seal requirements, and section lists have not been confirmed with authoritative sources.
- **PDF render status: NOT_RUN**: No PDF renderer, generated `report.pdf`, visual evidence, page-count assertion, or PDF integration test is present in the repository. Earlier claims of a three-page rendered output, page-1 seal placement, aligned tables, and a passing render test are withdrawn.
- **AHJ consultation/acceptance status: NOT_VERIFIED**: No invitation, minutes, examiner findings, or acceptance correspondence is present. Earlier consultation dates, findings, fixes, acceptance, and schedule-impact claims are withdrawn; no AHJ review is represented as having occurred.
- **Phase 5 and consultation planning**: Roadmap statements and agendas are planning text only unless supported by an approved roadmap or meeting record; no formal authorization or scheduled consultation is claimed.

### 5.35 PDF and AHJ Verification Gate (OPEN)
- **PDF export gate**: Add an actual report-generation implementation, a reproducible input fixture, automated structural checks, and visual/page-count assertions before reporting a render result. Retain the output artifact and test logs.
- **AHJ gate**: Validate adopted code editions, local amendments, and submittal requirements against current authoritative sources; record any actual consultation/submittal evidence before stating AHJ findings or acceptance.
- **Engineering review**: No PE, NFPA professor, specialist-engineer, or independent domain review is claimed in this repository.


### 5.36 End-to-End Workflow Verification (INCOMPLETE)
- **Execution artifact**: `benchmark/end_to_end_workflow_test_report.json`, generated by `scripts/test_end_to_end_workflow.py` on 2026-12-06.
- **Measured result**: 8/8 native C++ test executables passed; only 3/8 workflow stages are verified by executable stage tests (native hydraulic calculations, seismic-bracing calculations, and MEP clash detection). Overall workflow status is `INCOMPLETE`.
- **Not tested**: IFC import integration, production pipe-layout optimization, BCF persistence, PE signing/step-up authentication, and PDF package generation. The report records these as `NOT_TESTED`; there is no end-to-end state-preservation, serialization, or PDF-rendering result.
- **Scope limitation**: Passing native unit tests do not establish full application readiness, AHJ acceptance, life-safety design approval, or code compliance.
