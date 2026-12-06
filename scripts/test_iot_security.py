#!/usr/bin/env python3
"""Evidence gate for IoT security controls that are not implemented in this checkout.

The former script generated invented PASS results for mTLS, RBAC, rate limiting,
retention, and immutable audit logging without contacting or exercising any service.
This version deliberately records those controls as NOT_RUN until real endpoints,
fixtures, and executable integration tests are supplied.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import sys
from pathlib import Path
from typing import Any


REPOSITORY_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_REPORT_PATH = REPOSITORY_ROOT / "benchmark" / "iot_security_test_report.json"

CONTROL_PREREQUISITES: dict[str, str] = {
    "mtls_1_3_client_cert_auth": (
        "A deployed mTLS endpoint, test CA, valid and revoked client certificates, "
        "and an executable request test are required."
    ),
    "telemetry_rbac_readonly_boundary": (
        "A telemetry API, reader and writer test identities, isolated test records, "
        "and executable positive and negative authorization checks are required."
    ),
    "rate_limiting_10hz_sliding_window": (
        "A deployed rate limiter, isolated test tenant, and timed request tests for "
        "allowed and rejected rates are required."
    ),
    "timescaledb_s3_glacier_retention": (
        "Configured hot and archival stores, retention policies, and disposable "
        "records are required for an actual transition and retrieval test."
    ),
    "tier3_worm_immutable_audit_logging": (
        "A configured immutable audit store and a disposable test object are required "
        "to verify append, integrity, and denied mutation operations."
    ),
}


def create_report() -> dict[str, Any]:
    controls = {
        control_id: {
            "status": "NOT_RUN",
            "reason": prerequisite,
        }
        for control_id, prerequisite in CONTROL_PREREQUISITES.items()
    }
    return {
        "test_date": dt.datetime.now(dt.timezone.utc).date().isoformat(),
        "test_type": "IoT security integration test readiness report",
        "controls": controls,
        "checks_executed": 0,
        "checks_not_run": len(controls),
        "all_bidirectional_tests_passed": False,
        "external_pentest_status": "NOT_ASSESSED",
        "status": "NOT_RUN",
        "reason": (
            "This repository does not provide an IoT security endpoint or executable "
            "integration-test environment. No controls were tested; no security "
            "assurance or penetration-test readiness is implied."
        ),
    }


def run_iot_security_tests(report_path: Path = DEFAULT_REPORT_PATH) -> dict[str, Any]:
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
        help="JSON report destination (default: benchmark/iot_security_test_report.json)",
    )
    args = parser.parse_args(argv)

    report = run_iot_security_tests(args.report)
    print(
        f"IoT security checks executed: {report['checks_executed']}; "
        f"not run: {report['checks_not_run']}. Status: {report['status']}."
    )
    print(f"Readiness report written to: {args.report}")
    return 2


if __name__ == "__main__":
    sys.exit(main())
