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
SUPPORTED = {"HIL-01", *ACTUATORS}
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
    require(case == "HIL-01" or ACTUATORS.get(case) == actuator,
            "wrong actuator for case")
    hold = integer(trace["hold_us"], 1, MAX_TIME, "invalid hold")
    settle = integer(trace["settle_us"], 0, MAX_TIME, "invalid settle")
    require(actuator != "power" or settle > 0, "power settle required")
    deadline = integer(trace["deadline_us"], 1, MAX_TIME, "invalid deadline")
    events = trace["events"]
    require(isinstance(events, list) and len(events) == len(EVENTS),
            "incomplete or excess event sequence")
    times: dict[str, int] = {}
    previous = -1
    old_session = -1
    for name, event in zip(EVENTS, events):
        keys = {"kind", "t_us", "session"}
        if name in {"at_tx", "gmr_tx", "at_ok"}:
            keys.add("wire_hex")
        if name == "gmr_ok":
            keys.add("identity_sha256")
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
