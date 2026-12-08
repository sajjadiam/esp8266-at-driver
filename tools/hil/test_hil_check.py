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

from hil_check import EVENTS, INITIAL_CASES, EvidenceError, main, sequence, validate

COMMIT = "a" * 40
CAPTURE = b"synthetic capture -- not hardware"


def trace(case: str = "HIL-07", actuator: str = "reset") -> dict:
    old = 0 if case in INITIAL_CASES else 7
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


FAULT_DATA = {
    "rx_overflow": {"capacity": 8, "queued_before": 6, "offered": 4,
                    "accepted": 2, "lost": 2},
    "partial_tx": {"transaction": 42, "requested": 10, "accepted": 3,
                   "wire_bytes": 1},
    "dma_error": {"transaction": 42, "batch_bytes": 8, "wire_bytes": 3},
    "fault_latched": {"status": "DATA_LOSS", "synchronized": False},
    "terminal_unknown": {"transaction": 42, "outcome": "UNKNOWN"},
    "result_taken": {"transaction": 42},
    "tx_busy": {"pending_bytes": 2, "active_batch": True},
    "abort_accepted": {},
    "dma_retired": {},
    "uart_retired": {"fifo_empty": True, "shifter_idle": True},
    "old_rx_pending": {"epoch": 5, "queued_bytes": 4},
    "epoch_rearmed": {"old_epoch": 5, "new_epoch": 6, "discarded_bytes": 4,
                      "old_callbacks_pending": 0},
    "fresh_rx": {"epoch": 6, "old_bytes_delivered": 0},
}


def fault_trace(case: str) -> dict:
    value = trace(case)
    common = {event["kind"]: event for event in value["events"]}
    value["events"] = []
    for i, name in enumerate(sequence(case)):
        event = dict(common.get(name, {"kind": name, "session": 7,
                                       **FAULT_DATA.get(name, {})}))
        event["t_us"] = i * 100
        value["events"].append(event)
    value["deadline_us"] = 3000
    return value


PAYLOAD = {"tx_bytes": 64, "peer_rx_bytes": 64, "rx_bytes": 32, "peer_tx_bytes": 32,
           "tx_sha256": "a" * 64, "peer_rx_sha256": "a" * 64,
           "rx_sha256": "b" * 64, "peer_tx_sha256": "b" * 64}
NETWORK_DATA = {
    "identity_policy": {"expected_identity_sha256": "b" * 64},
    "wifi_lost": {"ip_valid": False, "connected": False},
    "wifi_join_begin": {"max_join_us": 200},
    "wifi_probe": {"peer_verified": True, "tx_bytes": 10, "rx_bytes": 10},
    "tcp_integrity": PAYLOAD,
    "udp_integrity": {**PAYLOAD, "tx_datagrams": 2, "peer_rx_datagrams": 2,
                      "rx_datagrams": 1, "peer_tx_datagrams": 1},
    "throughput_begin": {"baud": 115200, "min_rx_bps": 8000, "min_tx_bps": 8000,
                         "min_duration_us": 1_000_000},
    "throughput_end": {"rx_wire_bytes": 9000, "rx_delivered_bytes": 9000,
                       "tx_accepted_bytes": 10000, "tx_wire_bytes": 10000,
                       "rx_sha256": "a" * 64, "rx_delivered_sha256": "a" * 64,
                       "tx_sha256": "b" * 64, "tx_wire_sha256": "b" * 64,
                       "faults": 0},
    "stability_begin": {"min_duration_us": 3_600_000_000, "min_operations": 1000,
                        "max_service_gap_us": 1000},
    "stability_end": {"operations": 1000, "succeeded": 1000, "faults": 0,
                      "unexpected_resets": 0, "max_observed_gap_us": 999,
                      "synchronized": True},
}


def network_trace(case: str) -> dict:
    value = trace(case)
    common = {event["kind"]: event for event in value["events"]}
    old = 0 if case in INITIAL_CASES else 7
    value["events"] = []
    published = False
    for i, name in enumerate(sequence(case)):
        if name == "ready":
            published = True
        event = dict(common.get(name, {"kind": name, "session": old + published,
                                       **NETWORK_DATA.get(name, {})}))
        event["t_us"] = i * 100
        if name == "throughput_end":
            event["t_us"] = value["events"][-1]["t_us"] + 1_000_000
        if name == "stability_end":
            event["t_us"] = value["events"][-1]["t_us"] + 3_600_000_000
        value["events"].append(event)
    value["deadline_us"] = value["events"][-1]["t_us"]
    return value


class HilCheckTest(unittest.TestCase):
    def test_network_sequences(self) -> None:
        for case in ("HIL-02", "HIL-11", "HIL-12", "HIL-13", "HIL-14"):
            with self.subTest(case=case):
                result = validate(network_trace(case), COMMIT)
                self.assertEqual(result["new_session"], 8 if case == "HIL-11" else 1)
        result = validate(network_trace("HIL-13"), COMMIT)["network_evidence"]
        self.assertEqual(result["rx_bytes_per_second_floor"], 9000)
        self.assertEqual(result["tx_bytes_per_second_floor"], 10000)

    def test_network_contradictions(self) -> None:
        mutations = (
            ("HIL-02", "identity_policy", {"expected_identity_sha256": "c" * 64}),
            ("HIL-11", "wifi_lost", {"ip_valid": True}),
            ("HIL-11", "wifi_join_begin", {"max_join_us": 199}),
            ("HIL-11", "wifi_probe", {"peer_verified": False}),
            ("HIL-11", "wifi_probe", {"session": 7}),
            ("HIL-12", "tcp_integrity", {"peer_rx_bytes": 63}),
            ("HIL-12", "tcp_integrity", {"peer_tx_sha256": "c" * 64}),
            ("HIL-12", "udp_integrity", {"peer_rx_datagrams": 1}),
            ("HIL-12", "udp_integrity", {"rx_datagrams": 33}),
            ("HIL-13", "throughput_begin", {"min_rx_bps": 12000}),
            ("HIL-13", "throughput_begin", {"min_rx_bps": 9500}),
            ("HIL-13", "throughput_end", {"rx_delivered_bytes": 8999}),
            ("HIL-13", "throughput_end", {"faults": 1}),
            ("HIL-13", "throughput_begin", {"min_duration_us": 1000001}),
            ("HIL-14", "stability_end", {"operations": 999}),
            ("HIL-14", "stability_end", {"succeeded": 999}),
            ("HIL-14", "stability_end", {"unexpected_resets": 1}),
            ("HIL-14", "stability_end", {"max_observed_gap_us": 1001}),
            ("HIL-14", "stability_end", {"synchronized": False}),
        )
        for case, name, patch in mutations:
            with self.subTest(case=case, name=name, patch=patch):
                value = network_trace(case)
                next(e for e in value["events"] if e["kind"] == name).update(patch)
                with self.assertRaises(EvidenceError):
                    validate(value, COMMIT)

    def test_post_ready_deadline(self) -> None:
        value = network_trace("HIL-14")
        value["deadline_us"] -= 1
        with self.assertRaises(EvidenceError):
            validate(value, COMMIT)

    def test_fault_sequences(self) -> None:
        for case in ("HIL-03", "HIL-04", "HIL-05", "HIL-06", "HIL-10"):
            with self.subTest(case=case):
                self.assertEqual(validate(fault_trace(case), COMMIT)["new_session"], 8)

    def test_fault_contradictions(self) -> None:
        mutations = (
            ("HIL-03", "rx_overflow", {"lost": 0}),
            ("HIL-03", "rx_overflow", {"queued_before": 9}),
            ("HIL-03", "rx_overflow", {"accepted": 1}),
            ("HIL-03", "fault_latched", {"synchronized": True}),
            ("HIL-04", "partial_tx", {"accepted": 10}),
            ("HIL-04", "partial_tx", {"wire_bytes": 4}),
            ("HIL-04", "terminal_unknown", {"outcome": "SUCCEEDED"}),
            ("HIL-04", "result_taken", {"transaction": 43}),
            ("HIL-05", "dma_error", {"wire_bytes": 9}),
            ("HIL-05", "fault_latched", {"status": "OK"}),
            ("HIL-06", "tx_busy", {"pending_bytes": 0, "active_batch": False}),
            ("HIL-06", "uart_retired", {"shifter_idle": False}),
            ("HIL-06", "uart_retired", {"fifo_empty": False}),
            ("HIL-10", "epoch_rearmed", {"new_epoch": 5}),
            ("HIL-10", "epoch_rearmed", {"discarded_bytes": 3}),
            ("HIL-10", "epoch_rearmed", {"old_callbacks_pending": 1}),
            ("HIL-10", "fresh_rx", {"old_bytes_delivered": 1}),
        )
        for case, name, patch in mutations:
            with self.subTest(case=case, name=name, patch=patch):
                value = fault_trace(case)
                next(e for e in value["events"] if e["kind"] == name).update(patch)
                with self.assertRaises(EvidenceError):
                    validate(value, COMMIT)

    def test_missing_retirement(self) -> None:
        value = fault_trace("HIL-06")
        value["events"] = [e for e in value["events"] if e["kind"] != "uart_retired"]
        with self.assertRaises(EvidenceError):
            validate(value, COMMIT)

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
