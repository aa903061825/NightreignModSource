"""Focused regression for SourceFunctionPatch.addedFunctions contracts."""
from __future__ import annotations

import contextlib
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path

import SourceFunctionPatch as patch


class AddedFunctionsTests(unittest.TestCase):
    def make_case(self, root: Path, source_text: str, added_functions, *, expected_hash=None):
        input_path = root / "input.hks"
        output_path = root / "output.hks"
        report_path = root / "report.json"
        raw = b"\xef\xbb\xbf" + source_text.encode("utf-8")
        input_path.write_bytes(raw)
        config = {
            "input": str(input_path),
            "expectedInputSha256": expected_hash or hashlib.sha256(raw).hexdigest(),
            "functions": [],
            "addedFunctions": added_functions,
        }
        config_path = root / "config.json"
        config_path.write_text(json.dumps(config, ensure_ascii=False, indent=2), encoding="utf-8")
        return input_path, output_path, report_path, config_path, raw

    def run_patch(self, config_path: Path, output_path: Path, report_path: Path):
        stream = io.StringIO()
        with contextlib.redirect_stdout(stream):
            patch.run(config_path, output_path, report_path)
        return stream.getvalue()

    def test_appends_one_complete_absent_function_and_preserves_preimage(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            source = "function Existing(x)\n    return x + 1\nend\n-- untouched tail\n"
            added_source = "function Added(y)\n    return Existing(y) * 2\nend"
            input_path, output_path, report_path, config_path, raw = self.make_case(
                root,
                source,
                [{"name": "Added", "expectedAbsent": True, "source": added_source}],
            )
            self.run_patch(config_path, output_path, report_path)

            output_raw = output_path.read_bytes()
            self.assertTrue(output_raw.startswith(raw))
            self.assertNotEqual(output_path.resolve(), input_path.resolve())
            before_decls = patch.parse(source)[1]
            after_decls = patch.parse(output_raw.decode("utf-8-sig"))[1]
            self.assertEqual([d["name"] for d in after_decls], ["Existing", "Added"])
            self.assertEqual(before_decls[0]["bodyTokenHash"], after_decls[0]["bodyTokenHash"])

            report = json.loads(report_path.read_text(encoding="utf-8"))
            self.assertEqual(report["status"], "PASS")
            self.assertEqual([x["name"] for x in report["addedFunctions"]], ["Added"])
            self.assertTrue(report["unselectedFunctionBodiesUnchanged"])
            self.assertTrue(report["nonselectedSourceBytesPreserved"])
            self.assertFalse(report["compiledEquivalenceClaimed"])
            self.assertFalse(report["gameplayVerified"])

    def test_requires_explicit_absent_preimage(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _, output_path, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return 1 end",
                [{"name": "Added", "source": "function Added() return 2 end"}],
            )
            with self.assertRaisesRegex(ValueError, "explicit absent preimage"):
                self.run_patch(config_path, output_path, report_path)

    def test_rejects_name_already_present_as_any_source_identifier(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _, output_path, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return ReservedName end",
                [{"name": "ReservedName", "expectedAbsent": True,
                  "source": "function ReservedName() return 2 end"}],
            )
            with self.assertRaisesRegex(ValueError, "already occupied"):
                self.run_patch(config_path, output_path, report_path)

    def test_rejects_duplicate_new_function_names(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _, output_path, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return 1 end",
                [
                    {"name": "Added", "expectedAbsent": True,
                     "source": "function Added() return 2 end"},
                    {"name": "Added", "expectedAbsent": True,
                     "source": "function Added() return 3 end"},
                ],
            )
            with self.assertRaisesRegex(ValueError, "already occupied"):
                self.run_patch(config_path, output_path, report_path)

    def test_rejects_payload_that_is_not_exactly_one_named_function(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _, output_path, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return 1 end",
                [{"name": "Added", "expectedAbsent": True,
                  "source": "function Added() return 2 end\nfunction Extra() return 3 end"}],
            )
            with self.assertRaisesRegex(ValueError, "exactly one complete named function"):
                self.run_patch(config_path, output_path, report_path)

    def test_rejects_stale_input_hash(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            _, output_path, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return 1 end",
                [{"name": "Added", "expectedAbsent": True,
                  "source": "function Added() return 2 end"}],
                expected_hash="0" * 64,
            )
            with self.assertRaisesRegex(ValueError, "Input SHA-256 differs"):
                self.run_patch(config_path, output_path, report_path)

    def test_rejects_in_place_output(self):
        with tempfile.TemporaryDirectory() as folder:
            root = Path(folder)
            input_path, _, report_path, config_path, _ = self.make_case(
                root,
                "function Existing() return 1 end",
                [{"name": "Added", "expectedAbsent": True,
                  "source": "function Added() return 2 end"}],
            )
            with self.assertRaisesRegex(ValueError, "In-place HKS writes are forbidden"):
                self.run_patch(config_path, input_path, report_path)


class AddedGlobalsTests(unittest.TestCase):
    def run_case(self, root: Path, source_text: str, added_globals, added_functions=()):
        input_path = root / "input.hks"
        raw = source_text.encode("utf-8")
        input_path.write_bytes(raw)
        config = {"input": str(input_path), "expectedInputSha256": hashlib.sha256(raw).hexdigest(), "functions": [],
                  "addedGlobals": added_globals, "addedFunctions": list(added_functions)}
        config_path = root / "config.json"
        config_path.write_text(json.dumps(config), encoding="utf-8")
        output_path, report_path = root / "output.hks", root / "report.json"
        with contextlib.redirect_stdout(io.StringIO()):
            patch.run(config_path, output_path, report_path)
        return raw, output_path.read_bytes(), json.loads(report_path.read_text(encoding="utf-8"))

    def test_appends_literal_initial_values_after_the_untouched_source(self):
        with tempfile.TemporaryDirectory() as folder:
            source = "function Existing()\n    return 1\nend\n"
            raw, out, report = self.run_case(
                Path(folder), source,
                [{"name": "NewFlag", "expectedAbsent": True, "valueSource": "false"},
                 {"name": "NewTable", "expectedAbsent": True, "valueSource": "{}"}],
                [{"name": "UsesThem", "expectedAbsent": True, "source": "function UsesThem()\n    return NewFlag or NewTable\nend"}])
            self.assertTrue(out.startswith(raw))
            tail = out[len(raw):].decode("utf-8")
            self.assertLess(tail.index("NewFlag = false"), tail.index("function UsesThem"))
            self.assertIn("NewTable = {}", tail)
            self.assertEqual([g["name"] for g in report["addedGlobals"]], ["NewFlag", "NewTable"])
            self.assertEqual([d["name"] for d in patch.parse(out.decode("utf-8"))[1]], ["Existing", "UsesThem"])

    def test_rejects_existing_name_missing_preimage_and_non_literal_values(self):
        cases = [
            ([{"name": "Existing", "expectedAbsent": True, "valueSource": "false"}], "already occupied"),
            ([{"name": "Fresh", "valueSource": "false"}], "explicit absent preimage"),
            ([{"name": "Fresh", "expectedAbsent": True, "valueSource": "Existing()"}], "literal initial value"),
            ([{"name": "Fresh", "expectedAbsent": True, "valueSource": "false"},
              {"name": "Fresh", "expectedAbsent": True, "valueSource": "true"}], "already occupied"),
            ([{"name": "a.b", "expectedAbsent": True, "valueSource": "false"}], "one identifier"),
        ]
        for added, message in cases:
            with self.subTest(message=message), tempfile.TemporaryDirectory() as folder:
                with self.assertRaisesRegex(ValueError, message):
                    self.run_case(Path(folder), "function Existing()\n    return 1\nend\n", added)


if __name__ == "__main__":
    unittest.main()
