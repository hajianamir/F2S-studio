"""Guardrails for the repository's generated benchmark/readiness JSON reports."""

import json
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[2]


def load_report(relative_path):
    return json.loads((ROOT / relative_path).read_text(encoding="utf-8"))


class ReportIntegrityTests(unittest.TestCase):
    def test_benchmark_json_files_are_valid_json(self):
        paths = sorted((ROOT / "benchmark").rglob("*.json"))
        self.assertTrue(paths, "expected benchmark JSON fixtures and reports")
        for path in paths:
            with self.subTest(path=path.relative_to(ROOT)):
                json.loads(path.read_text(encoding="utf-8"))

    def test_ai_optimization_report_does_not_publish_unrun_results(self):
        report = load_report("benchmark/ai_optimization_n20_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertIsNone(report["results"])
        self.assertIsNone(report["statistical_summary"])

    def test_esfr_report_does_not_publish_unrun_calculations(self):
        report = load_report("benchmark/esfr_reference_calc_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertIsNone(report["calculation_results"])
        self.assertIsNone(report["comparison_results"])
        self.assertIn("no claim", report["engineering_scope"].lower())

    def test_webgpu_report_does_not_publish_unrun_measurements(self):
        report = load_report("benchmark/webgpu_performance_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertIsNone(report["measurements"])
        self.assertIsNone(report["hardware_and_browser"])

    def test_d2_report_has_no_unrun_verdict_or_measurements(self):
        report = load_report("benchmark/d2_diagnostic_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["runs_executed"], 0)
        self.assertEqual(report["hypothesis_verdict"], "NOT_ASSESSED")
        self.assertFalse(report["baseline_usable"])
        self.assertIsNone(report["measured_results"])

    def test_withdrawn_baseline_has_no_measurements_or_provenance(self):
        report = load_report("benchmark/baseline_layout_fe06a73.json")
        self.assertEqual(report["artifact_status"], "UNVERIFIED_PLACEHOLDER")
        self.assertIsNone(report["commit_provenance"])
        self.assertIsNone(report["total_pipe_footage_ft"])
        self.assertIsNone(report["pipes_summary"])

    def test_backup_restore_report_does_not_claim_execution_or_success(self):
        report = load_report("benchmark/backup_restore_test_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertFalse(report["all_tests_passed"])
        self.assertTrue(
            all(check["status"] == "NOT_RUN" for check in report["checks"].values())
        )

    def test_iot_report_does_not_claim_controls_or_pentest_were_passed(self):
        report = load_report("benchmark/iot_security_test_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertFalse(report["all_bidirectional_tests_passed"])
        self.assertEqual(report["external_pentest_status"], "NOT_ASSESSED")
        self.assertTrue(
            all(control["status"] == "NOT_RUN" for control in report["controls"].values())
        )

    def test_rls_report_does_not_claim_isolation(self):
        report = load_report("benchmark/rls_security_test_report.json")
        self.assertEqual(report["status"], "NOT_RUN")
        self.assertEqual(report["checks_executed"], 0)
        self.assertFalse(report["isolation_verified"])
        self.assertTrue(
            all(check["status"] == "NOT_RUN" for check in report["checks"].values())
        )

    def test_stage1_report_remains_incomplete(self):
        report = load_report("benchmark/stage1_smoke_test_report.json")
        self.assertEqual(report["status"], "INCOMPLETE")
        self.assertFalse(report["all_tests_passed"])
        self.assertTrue(
            any(
                check["status"] in {"NOT_CONFIGURED", "NOT_IMPLEMENTED"}
                for check in report["test_cases"].values()
            )
        )

    def test_submittal_templates_remain_unverified(self):
        paths = (
            "benchmark/reports/chicago_submittal_template.json",
            "benchmark/reports/fdny_submittal_template.json",
        )
        for path in paths:
            with self.subTest(path=path):
                report = load_report(path)
                self.assertEqual(report["status"], "DRAFT_NOT_VERIFIED")
                self.assertEqual(report["provenance_status"], "NOT_VERIFIED")
                self.assertIsNone(report["building_code_edition"])
                self.assertIsNone(report["applicable_standard"])
                self.assertEqual(report["pdf_render_verification"]["status"], "NOT_RUN")
                self.assertEqual(report["authority_validation"]["status"], "NOT_RUN")

    def test_lacounty_sample_is_unsigned_unassessed_placeholder(self):
        report = load_report("benchmark/reports/lacounty_submittal_report_sample.json")
        self.assertEqual(report["sample_status"], "EXAMPLE_ONLY_NOT_VALIDATED")
        self.assertEqual(report["pe_stamp"]["status"], "NOT_SIGNED")
        self.assertEqual(report["field_completeness"]["status"], "NOT_ASSESSED")
        self.assertIsNone(report["hydraulic_summary"])

    def test_storage_regression_has_explicitly_limited_claim(self):
        report = load_report("benchmark/storage_discriminator_test_report.json")
        self.assertEqual(report["status"], "PASSED")
        self.assertIn("schema mapping and evaluator behavior only", report["evidence"]["scope"])
        self.assertTrue(report["cases"][0]["target_rule_compliant"] is False)
        self.assertTrue(report["cases"][1]["target_rule_compliant"] is True)
        self.assertFalse(report["cases"][1]["all_rules_compliant"])
        self.assertTrue(any("licensed" in item.lower() for item in report["limitations"]))


if __name__ == "__main__":
    unittest.main()
