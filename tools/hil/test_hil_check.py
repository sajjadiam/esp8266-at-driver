"""Deterministic model evidence tests; no physical hardware is accessed."""
from __future__ import annotations

import contextlib
import copy
import hashlib
import io
import json
import tempfile
import unittest
from pathlib import Path

from hil_check import EVENTS, EvidenceError, main, validate

COMMIT = "a" * 40
CAPTURE = b"synthetic capture -- not hardware"


def trace(case: str = "HIL-07", actuator: str = "reset") -> dict:
    old = 0 if case == "HIL-01" else 7
    events = [
        {"kind": name, "t_us": i * 100, "session": old + (name == "ready")}
        for i, name in enumerate(EVENTS)
    ]
    events[6]["wire_hex"] = "41540d0a"
    events[7]["wire_hex"] = "4f4b0d0a"
    events[8]["wire_hex"] = "41542b474d520d0a"
    events[9]["identity_sha256"] = "b" * 64
    return {
        "schema": 1, "case": case, "source": "model", "commit": COMMIT,
        "board": "host-model", "firmware_sha256": "c" * 64,
        "capture_sha256": hashlib.sha256(CAPTURE).hexdigest(),
        "actuator": actuator, "hold_us": 200, "settle_us": 100,
        "deadline_us": 1000, "events": events,
    }


class HilCheckTest(unittest.TestCase):
    def test_supported_cases(self) -> None:
        for case, actuator in (
            ("HIL-01", "reset"), ("HIL-07", "reset"),
            ("HIL-08", "enable"), ("HIL-09", "power"),
        ):
            with self.subTest(case=case):
                result = validate(trace(case, actuator), COMMIT)
                self.assertEqual(result["duration_us"], 1000)
                self.assertEqual(result["new_session"], 1 if case == "HIL-01" else 8)

    def test_invalid_evidence(self) -> None:
        for change in (
            lambda t: t.update(commit="d" * 40),
            lambda t: t.update(hold_us=201),
            lambda t: t.update(settle_us=101),
            lambda t: t.update(deadline_us=999),
            lambda t: t.update(deadline_us=True),
            lambda t: t.update(actuator="power"),
            lambda t: t.update(case="HIL-14"),
            lambda t: t["events"].pop(3),
            lambda t: t["events"][3].update(kind="released"),
            lambda t: t["events"][5].update(t_us=1),
            lambda t: t["events"][6].update(wire_hex="4154"),
            lambda t: t["events"][8].update(session=8),
            lambda t: t["events"][-1].update(session=7),
            lambda t: t["events"][9].update(identity_sha256="bad"),
        ):
            value = copy.deepcopy(trace())
            change(value)
            with self.assertRaises(EvidenceError):
                validate(value, COMMIT)

    def test_cli_and_provenance(self) -> None:
        with tempfile.TemporaryDirectory() as directory:
            p = Path(directory) / "trace.json"
            capture = Path(directory) / "capture.bin"
            p.write_text(json.dumps(trace()), encoding="utf-8")
            capture.write_bytes(CAPTURE)
            args = ["--commit", COMMIT, "--trace", str(p),
                    "--capture", str(capture)]
            out = io.StringIO()
            with contextlib.redirect_stdout(out):
                self.assertEqual(main(args), 0)
            report = json.loads(out.getvalue())
            self.assertEqual(report["cases"]["HIL-07"]["status"], "NOT_RUN")
            self.assertEqual(report["cases"]["HIL-07"]["evidence_check"], "PASS")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(main(args + ["--require-hardware"]), 2)
                capture.write_bytes(b"tampered")
                self.assertEqual(main(args), 1)
                capture.write_bytes(CAPTURE)
                p.write_text('{"schema":1,"schema":1}', encoding="utf-8")
                self.assertEqual(main(args), 1)


if __name__ == "__main__":
    unittest.main()
