#!/usr/bin/env python3
"""Unit tests for Giri OS source-package SBOM & CVE scanner (zero network)."""

import importlib.util
from pathlib import Path
import sys
import unittest

TOOL_PATH = Path(__file__).resolve().parent.parent / "tools" / "giri-sbom-cve-scan.py"
SPEC = importlib.util.spec_from_file_location("giri_sbom_cve_scan", TOOL_PATH)
MOD = importlib.util.module_from_spec(SPEC)
assert SPEC and SPEC.loader
sys.modules["giri_sbom_cve_scan"] = MOD
SPEC.loader.exec_module(MOD)


class TestSbomAndSourceMapping(unittest.TestCase):
    def test_parse_source_field_with_and_without_version(self):
        self.assertEqual(MOD.parse_source_field("openssl", "libssl3", "3.0.22-1~deb12u2"), ("openssl", "3.0.22-1~deb12u2"))
        self.assertEqual(
            MOD.parse_source_field("glibc (2.36-9+deb12u15)", "libc6", "2.36-9+deb12u15"),
            ("glibc", "2.36-9+deb12u15"),
        )
        self.assertEqual(
            MOD.parse_source_field("systemd (252.39-1~deb12u2)", "libudev1", "252.39-1~deb12u2"),
            ("systemd", "252.39-1~deb12u2"),
        )
        self.assertEqual(MOD.parse_source_field("", "bash", "5.2.15-2+b13"), ("bash", "5.2.15-2+b13"))

    def test_debian_packages_index_parser(self):
        sample = [
            "Package: libssl3\n",
            "Source: openssl\n",
            "Version: 3.0.22-1~deb12u2\n",
            "\n",
            "Package: libc6\n",
            "Source: glibc (2.36-9+deb12u15)\n",
            "\n",
            "Package: bash\n",
            "Version: 5.2.15-2+b13\n",
            "\n",
        ]
        m = MOD.parse_debian_packages_index_stream(sample)
        self.assertEqual(m["libssl3"], "openssl")
        self.assertEqual(m["libc6"], "glibc")
        self.assertEqual(m["bash"], "bash")

    def test_legacy_tsv_maps_source_and_separates_third_party(self):
        lines = [
            "libssl3\t3.0.22-1~deb12u2\tamd64\tinstall ok installed",
            "libc6:amd64\t2.36-9+deb12u15\tamd64\tinstall ok installed",
            "brave-browser\t1.101.68\tamd64\tinstall ok installed",
            "mystery-pkg\t1.0\tamd64\tinstall ok installed",
        ]
        smap = {"libssl3": "openssl", "libc6": "glibc"}
        recs = MOD.parse_sbom_rows(lines, "bookworm", "Debian:12", smap)
        by_bin = {r.binary_package: r for r in recs}
        self.assertEqual(by_bin["libssl3"].source_package, "openssl")
        self.assertTrue(by_bin["libssl3"].source_mapped)
        self.assertEqual(by_bin["libssl3"].ecosystem, "Debian:12")
        self.assertEqual(by_bin["libc6"].source_package, "glibc")
        self.assertTrue(by_bin["brave-browser"].third_party)
        self.assertEqual(by_bin["brave-browser"].ecosystem, "third-party")
        self.assertFalse(by_bin["mystery-pkg"].source_mapped)
        self.assertEqual(by_bin["mystery-pkg"].mapping_origin, "identity-fallback")
        # Regression: Debian source package 'codec2' must NOT collide with VS Code 'code' prefix.
        self.assertFalse(MOD.is_third_party_package("libcodec2-1.0", "codec2"))
        self.assertTrue(MOD.is_third_party_package("code", "code"))
        self.assertTrue(MOD.is_third_party_package("code-insiders", "code-insiders"))
        self.assertTrue(MOD.is_third_party_package("giri-space-native", "giri-os-native"))

    def test_extended_6col_dpkg_tsv_preserves_source_version(self):
        lines = [
            "libssl3\t3.0.22-1~deb12u2\tamd64\topenssl\t3.0.22-1~deb12u2\tii ",
            "libqt6core6\t6.4.2+dfsg-10\tamd64\tqt6-base\t6.4.2+dfsg-10\tii ",
        ]
        recs = MOD.parse_sbom_rows(lines, "bookworm", "Debian:12")
        self.assertEqual(recs[0].source_package, "openssl")
        self.assertEqual(recs[0].mapping_origin, "dpkg")
        self.assertEqual(recs[1].source_package, "qt6-base")

    def test_cyclonedx_generation_and_schema_validation(self):
        recs = MOD.parse_sbom_rows(
            [
                "libssl3\t3.0.22-1~deb12u2\tamd64\topenssl\t3.0.22-1~deb12u2\tii ",
                "brave-browser\t1.101.68\tamd64\tinstall ok installed",
            ],
            "bookworm",
            "Debian:12",
        )
        sbom = MOD.generate_cyclonedx_sbom(recs, "bookworm", "Debian:12", "2026-12-30T10:00:00Z")
        self.assertEqual(MOD.validate_cyclonedx_1_5(sbom), [])
        self.assertIn("pkg:deb/debian/openssl@3.0.22-1~deb12u2", sbom["components"][0]["purl"])
        self.assertIn("pkg:generic/third-party/brave-browser@1.101.68", sbom["components"][1]["purl"])

        # Negative validation checks
        bad = dict(sbom)
        bad["bomFormat"] = "Wrong"
        self.assertTrue(MOD.validate_cyclonedx_1_5(bad))
        dup = {
            "bomFormat": "CycloneDX",
            "specVersion": "1.5",
            "metadata": {"timestamp": "2026-12-30T10:00:00Z"},
            "components": [sbom["components"][0], sbom["components"][0]],
        }
        self.assertTrue(any("duplicate bom-ref" in e for e in MOD.validate_cyclonedx_1_5(dup)))

    def test_triage_classification_rules(self):
        self.assertEqual(MOD.classify_advisory("X", [], [], "1.0", third_party=True)[0], "no_reliable_advisory_mapping")
        self.assertEqual(MOD.classify_advisory("DEBIAN-CVE-1", ["unimportant"], [], "1.0", False)[0], "not_applicable")
        self.assertEqual(MOD.classify_advisory("DEBIAN-CVE-2", ["high"], [], "1.0", False)[0], "confirmed_applicable")
        self.assertEqual(MOD.classify_advisory("DEBIAN-CVE-3", ["high"], ["1.2"], "1.2", False)[0], "fixed_by_version")
        self.assertEqual(MOD.classify_advisory("DEBIAN-CVE-4", ["not yet assigned"], [], "1.0", False)[0], "needs_manual_review")

    def test_deduplicated_source_query_groups_and_mock_osv_scan(self):
        recs = MOD.parse_sbom_rows(
            [
                "libssl3\t3.0.11-1~deb12u2\tamd64\tinstall ok installed",
                "openssl\t3.0.11-1~deb12u2\tamd64\tinstall ok installed",
                "brave-browser\t1.101.68\tamd64\tinstall ok installed",
            ],
            "bookworm",
            "Debian:12",
            {"libssl3": "openssl", "openssl": "openssl"},
        )
        groups, third, unmapped = MOD.build_source_query_groups(recs)
        self.assertEqual(len(groups), 1)
        self.assertEqual(groups[0][1], "openssl")
        self.assertEqual(groups[0][3], ["libssl3", "openssl"])
        self.assertEqual(len(third), 1)
        self.assertEqual(len(unmapped), 0)

        def fake_post(url, payload):
            if url.endswith("/query"):
                name = payload["package"]["name"]
                if name == "libxml2":
                    return {"vulns": [{"id": "DEBIAN-CVE-CTRL"}]}
                if name == "openssl":
                    return {"vulns": [{"id": "DEBIAN-CVE-SSL"}]}
                return {"vulns": []}
            return {"results": [{"vulns": [{"id": "DEBIAN-CVE-2026-9999"}]}]}

        def fake_get(url):
            return {
                "summary": "Mock OpenSSL advisory",
                "affected": [
                    {
                        "package": {"ecosystem": "Debian:12", "name": "openssl"},
                        "ecosystem_specific": {"urgency": "high"},
                        "ranges": [{"events": [{"fixed": "3.0.15-1~deb12u1"}]}],
                    }
                ],
            }

        rep = MOD.scan_records_with_osv(recs, "bookworm", "Debian:12", post_fn=fake_post, get_fn=fake_get)
        self.assertTrue(rep["positive_controls"]["ok"])
        self.assertTrue(rep["positive_controls"]["source_mapping_proven_required"])
        self.assertEqual(rep["triage_counts"]["confirmed_applicable"], 1)
        self.assertEqual(rep["third_party_packages_count"], 1)
        self.assertEqual(rep["advisories"][0]["binary_packages"], ["libssl3", "openssl"])


if __name__ == "__main__":
    unittest.main(verbosity=2)
