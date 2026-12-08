"""Offline HIL evidence checker; never controls or authenticates hardware."""
from __future__ import annotations

import argparse
import hashlib
import json
import re
import sys
from pathlib import Path
from typing import Any

CASES = {
    "HIL-01": "Controlled bootstrap",
    "HIL-02": "Firmware identity qualification",
    "HIL-03": "UART RX overflow",
    "HIL-04": "Partial TX failure",
    "HIL-05": "DMA transfer error",
    "HIL-06": "Physical TX retirement",
    "HIL-07": "Reset recovery",
    "HIL-08": "Enable recovery",
    "HIL-09": "Power cycle recovery",
    "HIL-10": "RX epoch isolation",
    "HIL-11": "Wi-Fi reconnection",
    "HIL-12": "TCP/UDP integrity",
    "HIL-13": "Sustained UART throughput",
    "HIL-14": "Long-duration stability",
}
ACTUATORS = {"HIL-07": "reset", "HIL-08": "enable", "HIL-09": "power"}
FAULT_EVENTS = {
    "HIL-03": ("rx_overflow", "fault_latched"),
    "HIL-04": ("partial_tx", "fault_latched", "terminal_unknown", "result_taken"),
    "HIL-05": ("dma_error", "fault_latched", "terminal_unknown", "result_taken"),
    "HIL-06": ("tx_busy", "abort_accepted", "dma_retired", "uart_retired"),
    "HIL-10": ("old_rx_pending", "fault_latched"),
}
SUPPORTED = {"HIL-01", *ACTUATORS, *FAULT_EVENTS}
FAULT_FIELDS = {
    "rx_overflow": {"capacity", "queued_before", "offered", "accepted", "lost"},
    "partial_tx": {"transaction", "requested", "accepted", "wire_bytes"},
    "dma_error": {"transaction", "batch_bytes", "wire_bytes"},
    "fault_latched": {"status", "synchronized"},
    "terminal_unknown": {"transaction", "outcome"},
    "result_taken": {"transaction"},
    "tx_busy": {"pending_bytes", "active_batch"},
    "abort_accepted": set(),
    "dma_retired": set(),
    "uart_retired": {"fifo_empty", "shifter_idle"},
    "old_rx_pending": {"epoch", "queued_bytes"},
    "epoch_rearmed": {"old_epoch", "new_epoch", "discarded_bytes", "old_callbacks_pending"},
    "fresh_rx": {"epoch", "old_bytes_delivered"},
}

MAX_BYTES = 1_048_576
MAX_SESSION = 2**32 - 1
MAX_TIME = 2**63 - 1
SHA = re.compile(r"[0-9a-f]{40}")
DIGEST = re.compile(r"[0-9a-f]{64}")
EVENTS = (
    "begin", "tx_idle", "inactive", "rx_retired", "released",
    "boot_qualified", "at_tx", "at_ok", "gmr_tx", "gmr_ok", "ready",
)


class EvidenceError(ValueError):
    """Missing, malformed or contradictory evidence."""


def require(condition: bool, message: str) -> None:
    if not condition:
        raise EvidenceError(message)


def object_pairs(pairs: list[tuple[str, Any]]) -> dict[str, Any]:
    result: dict[str, Any] = {}
    for key, value in pairs:
        require(key not in result, f"duplicate JSON key: {key}")
        result[key] = value
    return result


def integer(value: Any, minimum: int, maximum: int, label: str) -> int:
    require(type(value) is int and minimum <= value <= maximum, label)
    return value


def string(value: Any, label: str) -> str:
    require(isinstance(value, str) and 0 < len(value) <= 256, label)
    return value


def exact_keys(obj: Any, keys: set[str], label: str) -> None:
    require(isinstance(obj, dict) and set(obj) == keys, label)


def load(path: Path) -> tuple[dict[str, Any], str]:
    with path.open("rb") as stream:
        raw = stream.read(MAX_BYTES + 1)
    require(0 < len(raw) <= MAX_BYTES, "invalid trace size")
    value = json.loads(raw.decode("utf-8"), object_pairs_hook=object_pairs)
    require(isinstance(value, dict), "trace must be an object")
    return value, hashlib.sha256(raw).hexdigest()


def sequence(case: str) -> tuple[str, ...]:
    """Fault evidence precedes common physical recovery; epoch evidence extends it."""
    prefix = FAULT_EVENTS.get(case, ())
    if case == "HIL-10":
        return (EVENTS[0], *prefix, *EVENTS[1:4], "epoch_rearmed",
                *EVENTS[4:6], "fresh_rx", *EVENTS[6:])
    return (EVENTS[0], *prefix, *EVENTS[1:])


def validate_fault(case: str, name: str, event: dict[str, Any],
                   facts: dict[str, Any]) -> None:
    """Check normalized fault/ownership evidence; never infer from a flag alone."""
    def count(key: str, minimum: int = 0) -> int:
        return integer(event[key], minimum, MAX_SESSION, key)

    if name == "rx_overflow":
        capacity = count("capacity", 1)
        queued = count("queued_before")
        offered = count("offered", 1)
        accepted = count("accepted")
        lost = count("lost", 1)
        require(queued <= capacity, "invalid queue occupancy")
        require(accepted == min(offered, capacity - queued) and
                offered == accepted + lost, "inconsistent overflow evidence")
        facts["lost_bytes"] = lost
    elif name == "partial_tx":
        requested = count("requested", 2)
        accepted = count("accepted", 1)
        wire = count("wire_bytes")
        require(wire <= accepted < requested, "not a partial TX acceptance")
        facts.update(transaction=count("transaction", 1),
                     accepted_bytes=accepted, wire_bytes=wire)
    elif name == "dma_error":
        batch = count("batch_bytes", 1)
        wire = count("wire_bytes")
        require(wire <= batch, "wire exceeds DMA batch")
        facts.update(transaction=count("transaction", 1), batch_bytes=batch,
                     wire_bytes=wire)
    elif name == "fault_latched":
        allowed = {"HIL-03": {"DATA_LOSS"}, "HIL-04": {"UART", "DATA_LOSS"},
                   "HIL-05": {"UART", "DATA_LOSS"}, "HIL-10": {"DATA_LOSS"}}
        status = string(event["status"], "fault status")
        require(status in allowed[case] and event["synchronized"] is False,
                "fault containment missing")
    elif name in {"terminal_unknown", "result_taken"}:
        require(count("transaction", 1) == facts["transaction"],
                "transaction mismatch")
        if name == "terminal_unknown":
            require(event["outcome"] == "UNKNOWN", "incorrect terminal outcome")
    elif name == "tx_busy":
        pending = count("pending_bytes")
        require(type(event["active_batch"]) is bool and
                (pending > 0 or event["active_batch"]), "TX not busy")
    elif name == "uart_retired":
        require(event["fifo_empty"] is True and event["shifter_idle"] is True,
                "physical UART not retired")
    elif name == "old_rx_pending":
        facts.update(old_epoch=count("epoch", 1), old_bytes=count("queued_bytes", 1))
    elif name == "epoch_rearmed":
        require(count("old_epoch", 1) == facts["old_epoch"] and
                count("new_epoch", 1) == facts["old_epoch"] + 1 and
                count("discarded_bytes") == facts["old_bytes"] and
                count("old_callbacks_pending") == 0, "RX epoch not retired")
        facts["new_epoch"] = event["new_epoch"]
    elif name == "fresh_rx":
        require(count("epoch", 1) == facts["new_epoch"] and
                count("old_bytes_delivered") == 0, "old RX leaked into new epoch")


def validate(trace: dict[str, Any], commit: str) -> dict[str, Any]:
    """Check normalized, independently captured events against the contract."""
    exact_keys(trace, {
        "schema", "case", "source", "commit", "board", "firmware_sha256",
        "capture_sha256", "actuator", "hold_us", "settle_us", "deadline_us",
        "events",
    }, "trace fields")
    integer(trace["schema"], 1, 1, "unsupported schema")
    require(trace["commit"] == commit and SHA.fullmatch(commit) is not None,
            "commit mismatch")
    case = string(trace["case"], "case")
    require(case in SUPPORTED, "case checker not implemented")
    source = string(trace["source"], "source")
    require(source in {"model", "hardware"}, "invalid source")
    string(trace["board"], "board")
    for field in ("firmware_sha256", "capture_sha256"):
        require(DIGEST.fullmatch(string(trace[field], field)) is not None, field)
    actuator = string(trace["actuator"], "actuator")
    require(actuator in {"reset", "enable", "power"}, "invalid actuator")
    require(case not in ACTUATORS or ACTUATORS[case] == actuator,
            "wrong actuator for case")
    hold = integer(trace["hold_us"], 1, MAX_TIME, "invalid hold")
    settle = integer(trace["settle_us"], 0, MAX_TIME, "invalid settle")
    require(actuator != "power" or settle > 0, "power settle required")
    deadline = integer(trace["deadline_us"], 1, MAX_TIME, "invalid deadline")
    events = trace["events"]
    expected_events = sequence(case)
    require(isinstance(events, list) and len(events) == len(expected_events),
            "incomplete or excess event sequence")
    facts: dict[str, Any] = {}
    times: dict[str, int] = {}
    previous = -1
    old_session = -1
    for name, event in zip(expected_events, events):
        keys = {"kind", "t_us", "session"}
        if name in {"at_tx", "gmr_tx", "at_ok"}:
            keys.add("wire_hex")
        if name == "gmr_ok":
            keys.add("identity_sha256")
        keys.update(FAULT_FIELDS.get(name, set()))
        exact_keys(event, keys, f"event fields: {name}")
        require(event["kind"] == name, f"expected event: {name}")
        time = integer(event["t_us"], 0, MAX_TIME, "invalid timestamp")
        require(time >= previous, "nonmonotonic trace")
        times[name] = time
        previous = time
        session = integer(event["session"], 0, MAX_SESSION, "invalid session")
        if name == "begin":
            old_session = session
            require(session < MAX_SESSION, "session exhausted")
            require((case == "HIL-01") == (session == 0),
                    "wrong initial session")
        require(session == old_session + (name == "ready"), "session mismatch")
        if name in {"at_tx", "gmr_tx", "at_ok"}:
            expected = {
                "at_tx": "41540d0a",
                "gmr_tx": "41542b474d520d0a",
                "at_ok": "4f4b0d0a",
            }[name]
            require(event["wire_hex"] == expected, f"unexpected wire: {name}")
        if name in FAULT_FIELDS:
            validate_fault(case, name, event, facts)
        if name == "gmr_ok":
            require(DIGEST.fullmatch(string(event["identity_sha256"],
                                            "identity digest")) is not None,
                    "identity digest")
    require(times["released"] - times["inactive"] >= hold, "hold violation")
    require(times["boot_qualified"] - times["released"] >= settle,
            "settle violation")
    duration = times["ready"] - times["begin"]
    require(duration <= deadline, "recovery deadline exceeded")
    return {
        "case": case,
        "source": source,
        "board": trace["board"],
        "actuator": actuator,
        "firmware_sha256": trace["firmware_sha256"],
        "capture_sha256": trace["capture_sha256"],
        "duration_us": duration,
        "hold_observed_us": times["released"] - times["inactive"],
        "settle_observed_us": times["boot_qualified"] - times["released"],
        "old_session": old_session,
        "new_session": old_session + 1,
        "fault_evidence": facts,
    }


def check_capture(trace: dict[str, Any], capture: Path) -> None:
    """Bind the normalized trace to an actual supplied raw capture file."""
    digest = hashlib.sha256()
    size = 0
    with capture.open("rb") as stream:
        for chunk in iter(lambda: stream.read(65536), b""):
            size += len(chunk)
            digest.update(chunk)
    require(size > 0, "empty raw capture")
    require(digest.hexdigest() == trace["capture_sha256"], "raw capture mismatch")


def main(argv: list[str] | None = None) -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--commit", required=True, help="expected full Git SHA")
    parser.add_argument("--trace", required=True, type=Path)
    parser.add_argument("--capture", required=True, type=Path)
    parser.add_argument("--require-hardware", action="store_true")
    args = parser.parse_args(argv)
    report: dict[str, Any] = {
        "commit": args.commit,
        "provenance": "operator-declared; not authenticated",
        "cases": {case: {"status": "NOT_RUN"} for case in CASES},
    }
    try:
        trace, digest = load(args.trace)
        evidence = validate(trace, args.commit)
        check_capture(trace, args.capture)
        hardware = evidence["source"] == "hardware"
        report["cases"][evidence["case"]] = {
            "status": "PASS" if hardware else "NOT_RUN",
            "evidence_check": "PASS",
            "trace_sha256": digest,
            **evidence,
        }
        code = 0 if hardware or not args.require_hardware else 2
    except (OSError, ValueError, UnicodeError, RecursionError) as error:
        # Invalid evidence is not a measured hardware test failure.
        report["evidence_check"] = "FAIL"
        report["error"] = str(error)
        code = 1
    print(json.dumps(report, indent=2, sort_keys=True))
    return code


if __name__ == "__main__":
    sys.exit(main())
