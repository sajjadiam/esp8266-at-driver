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
INITIAL_CASES = {"HIL-01", "HIL-02", "HIL-12", "HIL-13", "HIL-14"}
NETWORK_SUFFIX = {
    "HIL-11": ("wifi_join_begin", "wifi_connected", "wifi_got_ip", "wifi_probe"),
    "HIL-12": ("tcp_integrity", "udp_integrity"),
    "HIL-13": ("throughput_begin", "throughput_end"),
    "HIL-14": ("stability_begin", "stability_end"),
}
SUPPORTED = {"HIL-01", "HIL-02", *ACTUATORS, *FAULT_EVENTS, *NETWORK_SUFFIX}
NETWORK_FIELDS = {
    "identity_policy": {"expected_identity_sha256"},
    "wifi_lost": {"ip_valid", "connected"},
    "wifi_join_begin": {"max_join_us"},
    "wifi_connected": set(),
    "wifi_got_ip": set(),
    "wifi_probe": {"peer_verified", "tx_bytes", "rx_bytes"},
    "tcp_integrity": {"tx_bytes", "peer_rx_bytes", "rx_bytes", "peer_tx_bytes",
                      "tx_sha256", "peer_rx_sha256", "rx_sha256", "peer_tx_sha256"},
    "udp_integrity": {"tx_bytes", "peer_rx_bytes", "rx_bytes", "peer_tx_bytes",
                      "tx_sha256", "peer_rx_sha256", "rx_sha256", "peer_tx_sha256",
                      "tx_datagrams", "peer_rx_datagrams", "rx_datagrams", "peer_tx_datagrams"},
    "throughput_begin": {"baud", "min_rx_bps", "min_tx_bps", "min_duration_us"},
    "throughput_end": {"rx_wire_bytes", "rx_delivered_bytes", "tx_accepted_bytes",
                       "tx_wire_bytes", "rx_sha256", "rx_delivered_sha256",
                       "tx_sha256", "tx_wire_sha256", "faults"},
    "stability_begin": {"min_duration_us", "min_operations", "max_service_gap_us"},
    "stability_end": {"operations", "succeeded", "faults", "unexpected_resets",
                      "max_observed_gap_us", "synchronized"},
}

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
    if case == "HIL-02":
        return (EVENTS[0], "identity_policy", *EVENTS[1:])
    if case == "HIL-11":
        prefix = ("wifi_lost",)
    return (EVENTS[0], *prefix, *EVENTS[1:], *NETWORK_SUFFIX.get(case, ()))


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


def validate_network(name: str, event: dict[str, Any],
                     times: dict[str, int], facts: dict[str, Any]) -> None:
    """Check isolated bidirectional traffic and configured measurement windows."""
    def count(key: str, minimum: int = 0) -> int:
        return integer(event[key], minimum, MAX_TIME, key)

    def digest(key: str) -> str:
        value = string(event[key], key)
        require(DIGEST.fullmatch(value) is not None, key)
        return value

    def equal_payload(left: str, right: str, a: str, b: str) -> int:
        size = count(left, 1)
        require(size == count(right, 1) and digest(a) == digest(b),
                "payload count or digest mismatch")
        return size

    if name == "identity_policy":
        facts["expected_identity_sha256"] = digest("expected_identity_sha256")
    elif name == "wifi_lost":
        require(event["ip_valid"] is False and event["connected"] is False,
                "old Wi-Fi association not invalidated")
    elif name == "wifi_join_begin":
        facts["max_join_us"] = count("max_join_us", 1)
    elif name == "wifi_probe":
        latency = times["wifi_got_ip"] - times["wifi_join_begin"]
        require(latency <= facts["max_join_us"], "Wi-Fi join deadline")
        require(event["peer_verified"] is True, "peer reachability missing")
        facts.update(join_us=latency, wifi_tx_bytes=count("tx_bytes", 1),
                     wifi_rx_bytes=count("rx_bytes", 1))
    elif name in {"tcp_integrity", "udp_integrity"}:
        tx = equal_payload("tx_bytes", "peer_rx_bytes", "tx_sha256", "peer_rx_sha256")
        rx = equal_payload("rx_bytes", "peer_tx_bytes", "rx_sha256", "peer_tx_sha256")
        protocol = name.split("_")[0]
        facts[protocol] = {"tx_bytes": tx, "rx_bytes": rx}
        if name == "udp_integrity":
            for direction, peer, size in (("tx", "peer_rx", tx), ("rx", "peer_tx", rx)):
                packets = count(direction + "_datagrams", 1)
                require(packets == count(peer + "_datagrams", 1) and packets <= size,
                        "datagram count mismatch")
                facts[protocol][direction + "_datagrams"] = packets
    elif name == "throughput_begin":
        baud = count("baud", 1)
        for key in ("min_rx_bps", "min_tx_bps"):
            minimum = count(key, 1)
            require(minimum * 10 <= baud, "target exceeds 8N1 line capacity")
            facts[key] = minimum
        facts.update(baud=baud, min_duration_us=count("min_duration_us", 1))
    elif name == "throughput_end":
        elapsed = times[name] - times["throughput_begin"]
        require(elapsed >= facts["min_duration_us"], "throughput window too short")
        require(count("faults") == 0, "throughput faults")
        rx = equal_payload("rx_wire_bytes", "rx_delivered_bytes",
                           "rx_sha256", "rx_delivered_sha256")
        tx = equal_payload("tx_accepted_bytes", "tx_wire_bytes",
                           "tx_sha256", "tx_wire_sha256")
        for direction, size in (("rx", rx), ("tx", tx)):
            scaled = size * 1_000_000
            require(scaled >= facts["min_" + direction + "_bps"] * elapsed,
                    direction + " throughput below target")
            require(scaled * 10 <= facts["baud"] * elapsed,
                    direction + " throughput exceeds physical line capacity")
            facts[direction + "_bytes_per_second_floor"] = scaled // elapsed
        facts["measurement_us"] = elapsed
    elif name == "stability_begin":
        for key in ("min_duration_us", "min_operations", "max_service_gap_us"):
            facts[key] = count(key, 1)
    elif name == "stability_end":
        elapsed = times[name] - times["stability_begin"]
        operations = count("operations", 1)
        require(elapsed >= facts["min_duration_us"] and
                operations >= facts["min_operations"], "insufficient stability exposure")
        require(count("succeeded") == operations and count("faults") == 0 and
                count("unexpected_resets") == 0 and event["synchronized"] is True,
                "stability fault or incomplete operation")
        gap = count("max_observed_gap_us", 1)
        require(gap <= min(elapsed, facts["max_service_gap_us"]), "service gap exceeded")
        facts.update(measurement_us=elapsed, operations=operations,
                     max_observed_gap_us=gap)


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
    published = False
    for name, event in zip(expected_events, events):
        keys = {"kind", "t_us", "session"}
        if name in {"at_tx", "gmr_tx", "at_ok"}:
            keys.add("wire_hex")
        if name == "gmr_ok":
            keys.add("identity_sha256")
        keys.update(FAULT_FIELDS.get(name, set()))
        keys.update(NETWORK_FIELDS.get(name, set()))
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
            require((case in INITIAL_CASES) == (session == 0),
                    "wrong initial session")
        if name == "ready":
            published = True
        require(session == old_session + published, "session mismatch")
        if name in {"at_tx", "gmr_tx", "at_ok"}:
            expected = {
                "at_tx": "41540d0a",
                "gmr_tx": "41542b474d520d0a",
                "at_ok": "4f4b0d0a",
            }[name]
            require(event["wire_hex"] == expected, f"unexpected wire: {name}")
        if name in FAULT_FIELDS:
            validate_fault(case, name, event, facts)
        if name in NETWORK_FIELDS:
            validate_network(name, event, times, facts)
        if name == "gmr_ok":
            require(DIGEST.fullmatch(string(event["identity_sha256"],
                                            "identity digest")) is not None,
                    "identity digest")
            if case == "HIL-02":
                require(event["identity_sha256"] == facts["expected_identity_sha256"],
                        "firmware identity mismatch")
    require(times["released"] - times["inactive"] >= hold, "hold violation")
    require(times["boot_qualified"] - times["released"] >= settle,
            "settle violation")
    duration = times["ready"] - times["begin"]
    total_duration = times[expected_events[-1]] - times["begin"]
    require(total_duration <= deadline, "scenario deadline exceeded")
    return {
        "case": case,
        "source": source,
        "board": trace["board"],
        "actuator": actuator,
        "firmware_sha256": trace["firmware_sha256"],
        "capture_sha256": trace["capture_sha256"],
        "duration_us": duration,
        "scenario_duration_us": total_duration,
        "hold_observed_us": times["released"] - times["inactive"],
        "settle_observed_us": times["boot_qualified"] - times["released"],
        "old_session": old_session,
        "new_session": old_session + 1,
        "fault_evidence": facts if case in FAULT_EVENTS else {},
        "network_evidence": facts if case not in FAULT_EVENTS else {},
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
