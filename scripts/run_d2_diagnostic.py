#!/usr/bin/env python3
"""Readiness report for the D2 pipe-layout optimizer diagnostic.

The former script compared hard-coded pipe-footage values and declared a hypothesis
confirmed without invoking an optimizer, applying rules, or checking any generated
layout. This version records the experiment as NOT_RUN until both optimization modes
and a reproducible baseline are executable in the repository.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
from pathlib import Path
from typing import Any


REPOSITORY_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_REPORT_PATH = REPOSITORY_ROOT / "benchmark" / "d2_diagnostic_report.json"
BASELINE_PATH = REPOSITORY_ROOT / "benchmark" / "baseline_layout_fe06a73.json"

DIAGNOSTIC_STEPS: dict[str, str] = {
    "baseline_loaded": "The baseline file is not a validated optimizer input with a measured objective.",
    "soft_penalty_optimization": "No executable soft-penalty layout optimizer is present in the test suite.",
    "hard_constraint_optimization": "No executable hard-constraint layout optimizer is present in the test suite.",
    "constraint_compliance_checked": "No generated layouts or executable rule checks were evaluated.",
    "objective_delta_measured": "No optimizer runs were performed, so no footage or savings delta was measured.",
}


def create_report() -> dict[str, Any]:
    steps = {
        step_id: {"status": "NOT_RUN", "reason": reason}
        for step_id, reason in DIAGNOSTIC_STEPS.items()
    }
    return {
        "test_date": dt.datetime.now(dt.timezone.utc).date().isoformat(),
        "diagnostic_test": "D2 optimizer constraint experiment readiness report",
        "baseline_artifact_present": BASELINE_PATH.is_file(),
        "baseline_usable": False,
        "steps": steps,
        "runs_executed": 0,
        "measured_results": None,
        "hypothesis_verdict": "NOT_ASSESSED",
        "status": "NOT_RUN",
        "reason": (
            "No optimization runs were executed. Hard-versus-soft constraint behavior "
            "and rule-set completeness remain unverified."
        ),
    }


def run_d2_diagnostic_test(report_path: Path = DEFAULT_REPORT_PATH) -> dict[str, Any]:
    report = create_report()
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--report",
        type=Path,
        default=DEFAULT_REPORT_PATH,
        help="JSON report destination (default: benchmark/d2_diagnostic_report.json)",
    )
    args = parser.parse_args(argv)

    report = run_d2_diagnostic_test(args.report)
    print(
        f"D2 optimizer runs executed: {report['runs_executed']}; "
        f"status: {report['status']} (hypotheses not assessed)."
    )
    print(f"Readiness report written to: {args.report}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
