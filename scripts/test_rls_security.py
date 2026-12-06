#!/usr/bin/env python3
"""Evidence gate for database row-level-security tests.

The former script hard-coded zero cross-tenant rows and fifteen in-tenant rows and
then reported that PostgreSQL RLS had passed, without opening a database connection.
This version emits no query counts and fails closed until an isolated test database,
RLS policies, and executable positive/negative integration tests are provided.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
from pathlib import Path
from typing import Any


REPOSITORY_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_REPORT_PATH = REPOSITORY_ROOT / "benchmark" / "rls_security_test_report.json"


def create_report() -> dict[str, Any]:
    checks = {
        "cross_tenant_isolation": {
            "status": "NOT_RUN",
            "reason": (
                "No PostgreSQL test connection, tenant fixtures, or executable "
                "cross-tenant isolation test is configured."
            ),
        },
        "same_tenant_access": {
            "status": "NOT_RUN",
            "reason": (
                "No PostgreSQL test connection, same-tenant fixtures, or executable "
                "positive-access test is configured."
            ),
        },
    }
    return {
        "test_date": dt.datetime.now(dt.timezone.utc).date().isoformat(),
        "test_type": "PostgreSQL row-level-security integration test readiness report",
        "checks": checks,
        "checks_executed": 0,
        "checks_not_run": len(checks),
        "isolation_verified": False,
        "status": "NOT_RUN",
        "reason": (
            "No database connection was opened and no row counts were measured. "
            "RLS isolation is not verified by this report."
        ),
    }


def run_rls_security_test(report_path: Path = DEFAULT_REPORT_PATH) -> dict[str, Any]:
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
        help="JSON report destination (default: benchmark/rls_security_test_report.json)",
    )
    args = parser.parse_args(argv)

    report = run_rls_security_test(args.report)
    print(
        f"RLS checks executed: {report['checks_executed']}; "
        f"not run: {report['checks_not_run']}. Status: {report['status']}."
    )
    print(f"Readiness report written to: {args.report}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
