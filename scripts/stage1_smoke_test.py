#!/usr/bin/env python3
"""Run configured Stage 1 smoke checks and report unsupported checks honestly.

The former script set six booleans to True, used a hard-coded production hostname,
and reported authentication, PDF, KMS, and BCF functionality without executing it.
This version tests only a caller-configured health endpoint and real native/.NET tests;
capabilities without implementations or test fixtures remain explicitly unverified.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import shutil
import sys
import tempfile
import time
import urllib.error
import urllib.parse
import urllib.request
from pathlib import Path
from typing import Any

SCRIPT_DIRECTORY = Path(__file__).resolve().parent
REPOSITORY_ROOT = SCRIPT_DIRECTORY.parent
DEFAULT_REPORT_PATH = REPOSITORY_ROOT / "benchmark" / "stage1_smoke_test_report.json"
BACKEND_TEST_PROJECT = REPOSITORY_ROOT / "backend" / "tests" / "BackendTests" / "BackendTests.csproj"

# Reuse the native build and process runner from the repository workflow verifier,
# so both diagnostics compile and execute the same production core and test binary.
sys.path.insert(0, str(SCRIPT_DIRECTORY))
from test_end_to_end_workflow import build_native_tests, run_command  # noqa: E402


def _not_run(status: str, reason: str) -> dict[str, Any]:
    return {"status": status, "reason": reason}


def check_health_endpoint(base_url: str | None) -> dict[str, Any]:
    if not base_url:
        return _not_run(
            "NOT_CONFIGURED",
            "Set F2S_API_BASE_URL or pass --base-url to test a deployed or local API.",
        )

    try:
        parsed = urllib.parse.urlsplit(base_url)
    except ValueError:
        return _not_run("FAILED", "The API base URL is malformed.")
    if parsed.scheme not in {"http", "https"} or not parsed.hostname:
        return _not_run("FAILED", "The API base URL must be an absolute HTTP or HTTPS URL.")
    if parsed.path not in {"", "/"}:
        return _not_run("FAILED", "The API base URL must be an origin without a path prefix.")
    if parsed.username or parsed.password or parsed.query or parsed.fragment:
        return _not_run(
            "FAILED",
            "The API base URL must not contain user information, a query, or a fragment.",
        )

    health_url = urllib.parse.urljoin(base_url.rstrip("/") + "/", "api/health")
    request = urllib.request.Request(health_url, headers={"Accept": "application/json"})
    started = time.monotonic()
    try:
        with urllib.request.urlopen(request, timeout=5) as response:
            status_code = response.status
            payload = response.read(1024 * 1024 + 1)
    except (urllib.error.URLError, TimeoutError, OSError) as exc:
        return {
            "status": "FAILED",
            "reason": f"Health endpoint request failed: {type(exc).__name__}.",
            "duration_sec": round(time.monotonic() - started, 3),
        }

    if len(payload) > 1024 * 1024:
        return {
            "status": "FAILED",
            "reason": "Health endpoint response exceeded the 1 MiB safety limit.",
            "http_status": status_code,
            "duration_sec": round(time.monotonic() - started, 3),
        }
    if status_code != 200:
        return {
            "status": "FAILED",
            "reason": "Health endpoint did not return HTTP 200.",
            "http_status": status_code,
            "duration_sec": round(time.monotonic() - started, 3),
        }

    try:
        body = json.loads(payload)
    except (UnicodeDecodeError, json.JSONDecodeError):
        return {
            "status": "FAILED",
            "reason": "Health endpoint returned a non-JSON response.",
            "http_status": status_code,
            "duration_sec": round(time.monotonic() - started, 3),
        }

    service_status = body.get("status", body.get("Status")) if isinstance(body, dict) else None
    if not isinstance(service_status, str) or service_status.casefold() != "healthy":
        return {
            "status": "FAILED",
            "reason": "Health endpoint JSON did not contain status=Healthy.",
            "http_status": status_code,
            "duration_sec": round(time.monotonic() - started, 3),
        }

    return {
        "status": "PASSED",
        "http_status": status_code,
        "service_status": service_status,
        "duration_sec": round(time.monotonic() - started, 3),
    }


def _native_library_directory(build_root: Path, build_result: dict[str, Any]) -> Path:
    if build_result.get("method") == "cmake":
        return build_root / "cmake-build"
    return build_root


def run_native_and_interop_checks() -> tuple[dict[str, Any], dict[str, Any], dict[str, Any]]:
    with tempfile.TemporaryDirectory(prefix="f2s-stage1-smoke-") as temporary_directory:
        build_root = Path(temporary_directory)
        binaries, build_result = build_native_tests(build_root)
        if build_result.get("status") != "PASSED":
            blocked = {
                "status": "BLOCKED",
                "reason": "The native test build did not complete; see native_build for diagnostics.",
            }
            return blocked, blocked, build_result

        hydraulic_test = run_command(
            [str(binaries["test_hydraulics"])],
            cwd=REPOSITORY_ROOT,
            timeout_seconds=120,
        )
        hydraulic_test["test_id"] = "test_hydraulics"

        dotnet = shutil.which("dotnet")
        if not dotnet:
            interop_test = _not_run(
                "NOT_CONFIGURED",
                ".NET SDK/runtime is unavailable; backend P/Invoke tests were not executed.",
            )
        elif not BACKEND_TEST_PROJECT.is_file():
            interop_test = _not_run(
                "FAILED",
                f"Backend test project not found: {BACKEND_TEST_PROJECT.relative_to(REPOSITORY_ROOT)}.",
            )
        else:
            library_directory = _native_library_directory(build_root, build_result)
            environment = os.environ.copy()
            if os.name == "nt":
                library_path_variable = "PATH"
            elif sys.platform == "darwin":
                library_path_variable = "DYLD_LIBRARY_PATH"
            else:
                library_path_variable = "LD_LIBRARY_PATH"
            existing_library_path = environment.get(library_path_variable, "")
            environment[library_path_variable] = str(library_directory) + (
                os.pathsep + existing_library_path if existing_library_path else ""
            )
            interop_test = run_command(
                [
                    dotnet,
                    "test",
                    str(BACKEND_TEST_PROJECT),
                    "--configuration",
                    "Debug",
                    "--verbosity",
                    "minimal",
                ],
                cwd=REPOSITORY_ROOT,
                timeout_seconds=600,
                env=environment,
            )
            interop_test["test_id"] = "BackendTests"

        return hydraulic_test, interop_test, build_result


def create_report(
    *,
    base_url: str | None,
    health_check: dict[str, Any],
    hydraulic_test: dict[str, Any],
    interop_test: dict[str, Any],
    native_build: dict[str, Any],
) -> dict[str, Any]:
    test_cases = {
        "healthcheck_endpoint": health_check,
        "auth_totp_mfa": _not_run(
            "NOT_IMPLEMENTED",
            "The API does not expose authentication or TOTP routes in this checkout.",
        ),
        "cpp_hydraulic_solver_interop": interop_test,
        "pdf_report_generator": _not_run(
            "NOT_IMPLEMENTED",
            "No PDF report generation endpoint or executable test is present.",
        ),
        "kms_seal_signing": _not_run(
            "NOT_IMPLEMENTED",
            "No KMS or digital-seal implementation and executable test are present.",
        ),
        "bcf_annotation_persistence": _not_run(
            "NOT_IMPLEMENTED",
            "No BCF persistence endpoint or executable storage integration test is present.",
        ),
    }

    statuses = [check["status"] for check in test_cases.values()]
    statuses.extend([hydraulic_test.get("status", "BLOCKED"), native_build.get("status", "BLOCKED")])
    if "FAILED" in statuses or "BLOCKED" in statuses:
        overall_status = "FAILED"
    elif any(status not in {"PASSED"} for status in statuses):
        overall_status = "INCOMPLETE"
    else:
        overall_status = "PASSED"

    return {
        "test_date": dt.datetime.now(dt.timezone.utc).date().isoformat(),
        "test_type": "Stage 1 smoke test (configured endpoints and executable checks only)",
        "target_configured": bool(base_url),
        "test_cases": test_cases,
        "native_build": native_build,
        "native_hydraulics_test": hydraulic_test,
        "all_tests_passed": overall_status == "PASSED",
        "status": overall_status,
        "limitations": [
            "NOT_IMPLEMENTED and NOT_CONFIGURED checks are not passes.",
            "A health check does not establish security, engineering, or deployment readiness.",
        ],
    }


def run_stage1_smoke_test(
    *,
    base_url: str | None = None,
    report_path: Path = DEFAULT_REPORT_PATH,
) -> dict[str, Any]:
    configured_base_url = base_url or os.environ.get("F2S_API_BASE_URL")
    health_check = check_health_endpoint(configured_base_url)
    hydraulic_test, interop_test, native_build = run_native_and_interop_checks()

    report = create_report(
        base_url=configured_base_url,
        health_check=health_check,
        hydraulic_test=hydraulic_test,
        interop_test=interop_test,
        native_build=native_build,
    )
    report_path.parent.mkdir(parents=True, exist_ok=True)
    report_path.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    return report


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--base-url",
        help="HTTP(S) base URL for the API health check; alternatively set F2S_API_BASE_URL.",
    )
    parser.add_argument(
        "--report",
        type=Path,
        default=DEFAULT_REPORT_PATH,
        help="JSON report destination (default: benchmark/stage1_smoke_test_report.json)",
    )
    args = parser.parse_args(argv)

    report = run_stage1_smoke_test(base_url=args.base_url, report_path=args.report)
    print(f"Stage 1 smoke-test status: {report['status']}.")
    print(f"Hydraulic native test: {report['native_hydraulics_test']['status']}.")
    print(f"Detailed report written to: {args.report}")
    if report["status"] == "FAILED":
        return 1
    if report["status"] == "INCOMPLETE":
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
