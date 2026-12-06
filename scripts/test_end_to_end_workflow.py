#!/usr/bin/env python3
"""Run real repository tests and report which product workflow stages remain unverified.

This file used to sleep for a fixed interval, write invented performance numbers, and
report an eight-stage production workflow as passing without invoking the application.
It now runs the native C++ test executables and marks stages without integration tests
as NOT_TESTED. An incomplete workflow is never reported as a successful end-to-end run.
"""

from __future__ import annotations

import argparse
import datetime as dt
import json
import os
import shlex
import shutil
import subprocess
import sys
import tempfile
import time
from pathlib import Path
from typing import Any


REPOSITORY_ROOT = Path(__file__).resolve().parent.parent
CORE_ROOT = REPOSITORY_ROOT / "core"
DEFAULT_REPORT_PATH = REPOSITORY_ROOT / "benchmark" / "end_to_end_workflow_test_report.json"

CORE_SOURCES = (
    "hydraulics.cpp",
    "fire_alarm.cpp",
    "c_api.cpp",
    "clash_detection.cpp",
    "seismic_bracing.cpp",
    "rule_engine.cpp",
    "pump_curve.cpp",
)

CORE_TESTS = (
    "test_hydraulics",
    "test_fire_alarm",
    "test_benchmarks",
    "test_clash_detection",
    "test_seismic_bracing",
    "test_rule_engine",
    "test_pump_curve",
    "test_c_api",
)

WORKFLOW_STAGES: tuple[dict[str, Any], ...] = (
    {
        "stage": 1,
        "name": "IFC4 model import and property extraction",
        "test_id": None,
        "not_tested_reason": (
            "The repository has an IFC adapter, but no executable IFC import integration "
            "test is wired into this workflow."
        ),
    },
    {
        "stage": 2,
        "name": "Native hydraulic network calculations",
        "test_id": "test_hydraulics",
        "not_tested_reason": None,
    },
    {
        "stage": 3,
        "name": "Seismic bracing calculations",
        "test_id": "test_seismic_bracing",
        "not_tested_reason": None,
    },
    {
        "stage": 4,
        "name": "MEP clash detection",
        "test_id": "test_clash_detection",
        "not_tested_reason": None,
    },
    {
        "stage": 5,
        "name": "Generative pipe layout optimization",
        "test_id": None,
        "not_tested_reason": (
            "No executable production optimizer integration test is present in the "
            "repository test suite."
        ),
    },
    {
        "stage": 6,
        "name": "BCF annotation generation and persistence",
        "test_id": None,
        "not_tested_reason": (
            "No executable BCF persistence integration test or backing persistence "
            "service is wired into this workflow."
        ),
    },
    {
        "stage": 7,
        "name": "Digital PE seal and step-up authentication",
        "test_id": None,
        "not_tested_reason": (
            "No executable signing, key-management, or step-up authentication "
            "integration test is present in the repository test suite."
        ),
    },
    {
        "stage": 8,
        "name": "Submittal PDF package generation",
        "test_id": None,
        "not_tested_reason": (
            "No executable PDF report generation integration test is present in the "
            "repository test suite."
        ),
    },
)


def run_command(
    command: list[str],
    *,
    cwd: Path,
    timeout_seconds: int = 300,
    env: dict[str, str] | None = None,
) -> dict[str, Any]:
    """Run a command and return captured, bounded diagnostics without fabricating a pass."""
    started = time.monotonic()
    try:
        completed = subprocess.run(
            command,
            cwd=cwd,
            text=True,
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            timeout=timeout_seconds,
            check=False,
            env=env,
        )
    except (OSError, subprocess.TimeoutExpired) as exc:
        return {
            "command": command,
            "return_code": None,
            "duration_sec": round(time.monotonic() - started, 3),
            "output_tail": str(exc),
            "status": "FAILED",
        }

    output_lines = completed.stdout.splitlines()
    return {
        "command": command,
        "return_code": completed.returncode,
        "duration_sec": round(time.monotonic() - started, 3),
        "output_tail": "\n".join(output_lines[-30:]),
        "status": "PASSED" if completed.returncode == 0 else "FAILED",
    }


def _cmake_test_binary(build_root: Path, test_name: str) -> Path:
    executable_name = f"{test_name}.exe" if os.name == "nt" else test_name
    candidates = (
        build_root / executable_name,
        build_root / "Release" / executable_name,
        build_root / "Debug" / executable_name,
        build_root / "RelWithDebInfo" / executable_name,
    )
    for candidate in candidates:
        if candidate.is_file():
            return candidate
    return candidates[0]


def build_native_tests(build_root: Path) -> tuple[dict[str, Path], dict[str, Any]]:
    """Build the native test targets in a temporary directory, never in the checkout."""
    cmake = shutil.which("cmake")
    if cmake:
        cmake_build = build_root / "cmake-build"
        configure = run_command(
            [cmake, "-S", str(CORE_ROOT), "-B", str(cmake_build), "-DCMAKE_BUILD_TYPE=Release"],
            cwd=REPOSITORY_ROOT,
        )
        if configure["status"] != "PASSED":
            return {}, {"method": "cmake", "configure": configure, "status": "FAILED"}

        build = run_command(
            [cmake, "--build", str(cmake_build), "--parallel", "2", "--target", *CORE_TESTS],
            cwd=REPOSITORY_ROOT,
        )
        if build["status"] != "PASSED":
            return {}, {"method": "cmake", "configure": configure, "build": build, "status": "FAILED"}

        binaries = {name: _cmake_test_binary(cmake_build, name) for name in CORE_TESTS}
        missing = [name for name, path in binaries.items() if not path.is_file()]
        if missing:
            return {}, {
                "method": "cmake",
                "configure": configure,
                "build": build,
                "status": "FAILED",
                "error": f"CMake reported success but omitted test binaries: {', '.join(missing)}",
            }
        return binaries, {"method": "cmake", "configure": configure, "build": build, "status": "PASSED"}

    compiler_setting = os.environ.get("CXX", "g++")
    compiler_parts = shlex.split(compiler_setting)
    compiler = shutil.which(compiler_parts[0]) if compiler_parts else None
    if not compiler:
        return {}, {
            "method": "direct-compiler",
            "status": "FAILED",
            "error": "Neither CMake nor the configured C++ compiler is available.",
        }
    compiler_parts[0] = compiler

    if os.name == "nt":
        return {}, {
            "method": "direct-compiler",
            "status": "FAILED",
            "error": "The direct compiler fallback currently requires a Unix-like linker; install CMake on Windows.",
        }

    library_path = build_root / "libfire_protection_core.so"
    source_paths = [str(CORE_ROOT / "src" / source) for source in CORE_SOURCES]
    compile_library = [
        *compiler_parts,
        "-std=c++20",
        "-O2",
        "-fPIC",
        "-shared",
        "-I",
        str(CORE_ROOT / "include"),
        "-I",
        str(CORE_ROOT / "third_party"),
        *source_paths,
        "-o",
        str(library_path),
    ]
    library_build = run_command(compile_library, cwd=REPOSITORY_ROOT)
    if library_build["status"] != "PASSED":
        return {}, {
            "method": "direct-compiler",
            "library_build": library_build,
            "status": "FAILED",
        }

    binaries: dict[str, Path] = {}
    build_results: list[dict[str, Any]] = []
    for test_name in CORE_TESTS:
        binary_path = build_root / test_name
        compile_test = [
            *compiler_parts,
            "-std=c++20",
            "-O2",
            "-I",
            str(CORE_ROOT / "include"),
            "-I",
            str(CORE_ROOT / "third_party"),
            str(CORE_ROOT / "tests" / f"{test_name}.cpp"),
            "-L",
            str(build_root),
            f"-Wl,-rpath,{build_root}",
            "-lfire_protection_core",
            "-o",
            str(binary_path),
        ]
        test_build = run_command(compile_test, cwd=REPOSITORY_ROOT)
        build_results.append({"test_id": test_name, **test_build})
        if test_build["status"] != "PASSED":
            return {}, {
                "method": "direct-compiler",
                "library_build": library_build,
                "test_builds": build_results,
                "status": "FAILED",
            }
        binaries[test_name] = binary_path

    return binaries, {
        "method": "direct-compiler",
        "library_build": library_build,
        "test_builds": build_results,
        "status": "PASSED",
    }


def run_native_test_suite(binaries: dict[str, Path]) -> dict[str, dict[str, Any]]:
    results: dict[str, dict[str, Any]] = {}
    for test_name in CORE_TESTS:
        binary = binaries.get(test_name)
        if binary is None:
            results[test_name] = {
                "status": "BLOCKED",
                "reason": "Native test binaries were not built.",
            }
            continue
        results[test_name] = run_command([str(binary)], cwd=REPOSITORY_ROOT, timeout_seconds=120)
    return results


def create_workflow_report(
    native_test_results: dict[str, dict[str, Any]],
    build_result: dict[str, Any],
) -> dict[str, Any]:
    stages: list[dict[str, Any]] = []
    for definition in WORKFLOW_STAGES:
        test_id = definition["test_id"]
        if test_id is None:
            stage_status = "NOT_TESTED"
            details = definition["not_tested_reason"]
        elif build_result.get("status") != "PASSED":
            stage_status = "BLOCKED"
            details = "Native test build failed; see native_build for diagnostics."
        else:
            test_result = native_test_results[test_id]
            stage_status = test_result["status"]
            details = test_result.get("output_tail", test_result.get("reason", ""))

        stages.append({
            "stage": definition["stage"],
            "name": definition["name"],
            "status": stage_status,
            "details": details,
            "test_id": test_id,
        })

    passed_stages = sum(stage["status"] == "PASSED" for stage in stages)
    failing_native_tests = [
        name for name, result in native_test_results.items()
        if result.get("status") not in ("PASSED", "BLOCKED")
    ]
    unverified_stages = [stage for stage in stages if stage["status"] == "NOT_TESTED"]
    if failing_native_tests or build_result.get("status") == "FAILED":
        overall_status = "FAILED"
    elif unverified_stages:
        overall_status = "INCOMPLETE"
    else:
        overall_status = "PASSED"

    return {
        "test_date": dt.datetime.now(dt.timezone.utc).date().isoformat(),
        "test_type": "Repository workflow verification (real executable tests; no simulated outcomes)",
        "stages_executed": stages,
        "native_build": build_result,
        "native_test_suite": native_test_results,
        "verified_stages": passed_stages,
        "total_stages": len(stages),
        "all_stages_passed": overall_status == "PASSED",
        "status": overall_status,
        "limitations": [
            "A passing native unit test does not establish full application or life-safety engineering approval.",
            "Stages marked NOT_TESTED require real integration tests before an end-to-end pass can be claimed.",
        ],
    }


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument(
        "--report",
        type=Path,
        default=DEFAULT_REPORT_PATH,
        help="JSON report destination (default: benchmark/end_to_end_workflow_test_report.json)",
    )
    args = parser.parse_args(argv)

    with tempfile.TemporaryDirectory(prefix="f2s-workflow-tests-") as temporary_directory:
        binaries, build_result = build_native_tests(Path(temporary_directory))
        native_test_results = run_native_test_suite(binaries)
        report = create_workflow_report(native_test_results, build_result)

    args.report.parent.mkdir(parents=True, exist_ok=True)
    args.report.write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")

    passed_native = sum(result.get("status") == "PASSED" for result in native_test_results.values())
    total_native = len(native_test_results)
    print(f"Native C++ tests: {passed_native}/{total_native} passed.")
    print(
        f"Workflow stages: {report['verified_stages']}/{report['total_stages']} verified; "
        f"overall status: {report['status']}."
    )
    print(f"Detailed report written to: {args.report}")

    if report["status"] == "FAILED":
        return 1
    if report["status"] == "INCOMPLETE":
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main())
