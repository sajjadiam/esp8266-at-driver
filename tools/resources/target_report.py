"""Cortex-M0+ link-root footprint inventory (not runnable firmware or HIL).

Measure selected public operations with GNU ld roots, not an empty main.
Product profile identity/rules and UART backend are excluded; opt-in
controls include a synthetic six-form rule table and profile descriptor.
"""
from __future__ import annotations

import argparse
import json
import os
import re
import subprocess
from pathlib import Path
from typing import Any

from resource_report import CORE, ROOT, parse_size, parse_stack

BASE = ("init", "deinit", "start", "recover", "process", "cancel",
        "take_result", "get_snapshot", "get_fault", "get_firmware_info",
        "has_pending", "next_deadline")
WIFI = ("wifi_prepare_volatile", "wifi_set_mode")
STA = ("wifi_join", "wifi_leave", "wifi_configure_ipv4",
       "wifi_qualify_sta_ipv4")
AP = ("wifi_configure_ap", "wifi_set_dhcp_server_enabled",
      "wifi_qualify_ap_ipv4")
NETWORK = ("disconnect", "get_connection_at", "get_connection",
           "qualify_network", "set_receive_mode", "set_connection_mode")
STREAM = ("send", "read")
SERVER = ("server_start", "server_stop", "server_cancel",
          "server_take_result", "server_get_state")
CLIENT = ("connect", "configure_rx")
EXTRA = ("wifi_query_sta_mac", "wifi_set_hostname", "wifi_query_hostname",
         "wifi_configure_dns", "wifi_query_dns", "wifi_query_ap_mac",
         "wifi_configure_dhcp_server", "wifi_prepare_scan", "wifi_scan",
         "wifi_scan_next", "send_datagram", "receive_datagram",
         "get_statistics", "reset_statistics", "take_event")
STORAGE = ("handle", "config", "port", "line", "command", "chunk")
NETWORK_STORAGE = ("links", "payload")
VARIANTS = (
    ("plain", False, False, False),
    ("sections", True, False, False),
    ("gc", True, True, False),
    ("gc_lto", True, True, True),
)
CPU = ("-mcpu=cortex-m0plus", "-mthumb")
FIXTURE = """#include "esp8266.h"
esp8266_handle_t bench_handle;
esp8266_config_t bench_config;
esp8266_port_t bench_port;
uint8_t bench_line[256], bench_command[256], bench_chunk[128];
#if ESP8266_ENABLE_NETWORK
esp8266_connection_t bench_links[5];
#ifndef BENCH_PAYLOAD_SLOTS
#define BENCH_PAYLOAD_SLOTS 5
#endif
_Static_assert(BENCH_PAYLOAD_SLOTS == 5 || BENCH_PAYLOAD_SLOTS == 1,
               "invalid fixture payload count");
uint8_t bench_payload[BENCH_PAYLOAD_SLOTS][2048];
#endif
#if defined(BENCH_PROFILE_RULES)
/* Synthetic rule subset, never a qualified firmware profile. */
#define SET_RULE {.supported = true, .effects = ESP8266_AT_EFFECT_NETWORK}
#define SEND_RULE {.supported = true, .effects = ESP8266_AT_EFFECT_NETWORK, \
                   .completion = ESP8266_COMPLETION_PROMPT_SEND}
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
const esp8266_compact_rule_t bench_rules[] = {
    {ESP8266_CMD_CIPCLOSE, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSEND, ESP8266_AT_SET, SEND_RULE},
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_QUERY, {.supported = true}},
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSERVERMAXCONN, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSTO, ESP8266_AT_SET, SET_RULE}
};
const esp8266_profile_t bench_profile = {
    .compact_rules = bench_rules, .compact_rule_count = sizeof(bench_rules) / sizeof(bench_rules[0])
};
#else
const esp8266_command_rule_t bench_rules[ESP8266_CMD_CIPSTO + 1][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_CIPCLOSE][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSEND][ESP8266_AT_SET] = SEND_RULE,
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_QUERY] = {.supported = true},
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSERVERMAXCONN][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSTO][ESP8266_AT_SET] = SET_RULE
};
const esp8266_profile_t bench_profile = {
    .rules = bench_rules, .rule_count = sizeof(bench_rules) / sizeof(bench_rules[0])
};
#endif
#undef SET_RULE
#undef SEND_RULE
#endif
/* Link entry only. Not a bootable image; never execute on hardware. */
void bench_entry(void) {}
"""
LINKER = """ENTRY(bench_entry)
MEMORY {
  FLASH (rx) : ORIGIN = 0x08000000, LENGTH = 4M
  RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 4M
}
SECTIONS {
  .text : { *(.text .text.* .gnu.linkonce.t.*) } > FLASH
  .rodata : { *(.rodata .rodata.* .gnu.linkonce.r.*) } > FLASH
  .ARM.extab : { *(.ARM.extab* .gnu.linkonce.armextab.*) } > FLASH
  .ARM.exidx : {
    __exidx_start = .; *(.ARM.exidx* .gnu.linkonce.armexidx.*)
    __exidx_end = .;
  } > FLASH
  .data : { *(.data .data.* .gnu.linkonce.d.*) } > RAM AT> FLASH
  .bss (NOLOAD) : {
    *(.bss .bss.* .gnu.linkonce.b.*) *(COMMON)
    . = ALIGN(8); _end = .; end = .;
  } > RAM
}
"""


def run(*args: str, cwd: Path = ROOT) -> str:
    return subprocess.run(
        args, cwd=cwd, check=True, stdout=subprocess.PIPE, text=True,
        encoding="utf-8", env={**os.environ, "LC_ALL": "C"},
    ).stdout


def configurations() -> dict[str, tuple[list[str], tuple[str, ...], bool]]:
    source = (ROOT / "src/esp8266_config.h").read_text(encoding="utf-8")
    macros = sorted(set(re.findall(
        r"^#ifndef ESP8266_ENABLE_([A-Z0-9_]+)$", source, re.MULTILINE,
    )))
    if not macros:
        raise ValueError("no feature switches found")

    def defs(*enabled: str) -> list[str]:
        if not set(enabled) <= set(macros):
            raise ValueError("unknown preset switch")
        # Existing AP presets retain diagnostics for matched baseline comparison.
        if "WIFI_AP" in enabled:
            enabled = (*enabled, "WIFI_AP_DHCP_DIAGNOSTICS")
        return [f"-DESP8266_ENABLE_{n}={int(n in enabled)}" for n in macros]

    common = ("PROFILE_ESP_AT_2_3", "SOFTWARE_RESET", "POWER_CYCLE")
    tcp = (*common, "WIFI", "TCP", "RX_LINEAR_BUFFER")
    low_memory = defs(*(n for n in tcp if n not in ("SOFTWARE_RESET", "POWER_CYCLE")),
                      "WIFI_AP", "TCP_SERVER", "SERVER_SHARED_RX", "COMPACT_PROFILE_RULES")
    low_memory += ["-DBENCH_PROFILE_RULES=1"]
    return {
        "minimal_core": (defs(*common), BASE, False),
        "default": ([], BASE + WIFI + STA + NETWORK + STREAM + CLIENT +
                    ("build_command", "submit", "pull_rx",
                     "wifi_query_sta_mac", "wifi_set_hostname",
                     "wifi_query_hostname"), True),
        "softap_server": (defs(*tcp, "WIFI_AP", "TCP_SERVER"),
                          BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_dense_rules": (
            defs(*tcp, "WIFI_AP", "TCP_SERVER") + ["-DBENCH_PROFILE_RULES=1"],
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_compact_rules": (
            defs(*tcp, "WIFI_AP", "TCP_SERVER", "COMPACT_PROFILE_RULES") +
            ["-DBENCH_PROFILE_RULES=1"],
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_low_memory_control": (
            low_memory, BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_low_memory": (
            low_memory + ["-DBENCH_PAYLOAD_SLOTS=1"],
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_low_memory_no_dhcp_diagnostics": (
            [d.replace("-DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=1",
                       "-DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=0")
             for d in low_memory] + ["-DBENCH_PAYLOAD_SLOTS=1"],
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_shared_rx_control": (
            defs(*tcp, "WIFI_AP", "TCP_SERVER", "SERVER_SHARED_RX"),
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_shared_rx": (
            defs(*tcp, "WIFI_AP", "TCP_SERVER", "SERVER_SHARED_RX") +
            ["-DBENCH_PAYLOAD_SLOTS=1"],
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_no_software_reset": (
            defs(*(n for n in tcp if n != "SOFTWARE_RESET"), "WIFI_AP", "TCP_SERVER"),
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_no_power_cycle": (
            defs(*(n for n in tcp if n != "POWER_CYCLE"), "WIFI_AP", "TCP_SERVER"),
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_no_reset_or_power_cycle": (
            defs(*(n for n in tcp if n not in ("SOFTWARE_RESET", "POWER_CYCLE")),
                 "WIFI_AP", "TCP_SERVER"),
            BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_table": (defs(*tcp, "WIFI_AP", "TCP_SERVER", "DEFAULT_COMMAND_TABLE"),
                                BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "softap_server_client_on": (defs(*tcp, "WIFI_AP", "TCP_SERVER", "TCP_CLIENT"),
                                    BASE + WIFI + AP + NETWORK + STREAM + SERVER, True),
        "tcp_client": (defs(*tcp, "WIFI_STA", "TCP_CLIENT"),
                       BASE + WIFI + STA + NETWORK + STREAM + CLIENT, True),
        "full_switches": (defs(*macros), BASE + WIFI + STA + AP + NETWORK +
                          STREAM + CLIENT + SERVER + EXTRA +
                          ("build_command", "submit", "pull_rx"), True),
    }


def parse_sections(output: str) -> list[dict[str, Any]]:
    """GNU objdump -h: include every allocated section, including orphans."""
    rows = []
    lines = output.splitlines()
    for index, line in enumerate(lines):
        match = re.match(
            r"^\s*\d+\s+(\S+)\s+([0-9a-fA-F]+)\s+"
            r"([0-9a-fA-F]+)\s+([0-9a-fA-F]+)\s+", line,
        )
        if not match:
            continue
        name, size, vma, lma = match.groups()
        flags = set(lines[index + 1].strip().split(", "))
        if "ALLOC" in flags:
            rows.append({"name": name, "bytes": int(size, 16),
                         "vma": int(vma, 16), "lma": int(lma, 16),
                         "flags": sorted(flags)})
    if not rows:
        raise ValueError("no allocated ELF sections")
    return rows


def account(rows: list[dict[str, Any]]) -> dict[str, int]:
    """Section totals (not file size); include initialized RAM in Flash."""
    totals = dict(flash=0, code=0, ro=0, rw=0, zi=0, static_ram=0,
                  flash_span=0, ram_span=0)
    flash_base, ram_base, length = 0x08000000, 0x20000000, 4 * 1024**2
    for row in rows:
        n, vma, lma, flags = (row[k] for k in ("bytes", "vma", "lma", "flags"))
        if not n:
            continue
        loaded = "LOAD" in flags and "CONTENTS" in flags
        if loaded:
            if not flash_base <= lma < lma + n <= flash_base + length:
                raise ValueError(f"unexpected load address: {row}")
            totals["flash"] += n
            totals["flash_span"] = max(totals["flash_span"], lma + n - flash_base)
        if ram_base <= vma < vma + n <= ram_base + length:
            totals["rw" if loaded else "zi"] += n
            totals["static_ram"] += n
            totals["ram_span"] = max(totals["ram_span"], vma + n - ram_base)
        elif flash_base <= vma < vma + n <= flash_base + length and loaded:
            totals["code" if "CODE" in flags else "ro"] += n
        else:
            raise ValueError(f"unexpected allocated section: {row}")
    if totals["flash"] != totals["code"] + totals["ro"] + totals["rw"]:
        raise ValueError("inconsistent Flash accounting")
    return totals


def symbol_sizes(output: str) -> dict[str, dict[str, Any]]:
    rows = {}
    for line in output.splitlines():
        fields = line.split()
        if len(fields) == 4:
            address, size, kind, name = fields
            rows[name] = {"address": int(address, 16),
                          "bytes": int(size, 16), "kind": kind}
    return rows


def measure(prefix: str, work: Path, defs: list[str], apis: tuple[str, ...],
            network: bool, opt: str, sections: bool, gc: bool,
            lto: bool) -> dict[str, Any]:
    work.mkdir()
    fixture, linker = work / "fixture.c", work / "layout.ld"
    fixture.write_text(FIXTURE, encoding="utf-8")
    linker.write_text(LINKER, encoding="utf-8")
    cc = prefix + "gcc"
    flags = [*CPU, "-std=c11", opt, "-ffreestanding", "-fstack-usage",
             "-I" + str(ROOT / "src"), *defs]
    if sections:
        flags += ["-ffunction-sections", "-fdata-sections"]
    if lto:
        flags += ["-flto"]
    objects = []
    sizes = {}
    for source in (*(ROOT / name for name in CORE), fixture):
        obj = work / (source.stem + ".o")
        run(cc, *flags, "-c", str(source), "-o", str(obj))
        objects.append(str(obj))
        if not lto:
            sizes[source.name] = parse_size(run(prefix + "size", "-B", str(obj)))
    storage = STORAGE + (NETWORK_STORAGE if network else ())
    roots = ["esp8266_" + name for name in apis] + ["bench_" + name for name in storage]
    profile_resources = ("bench_profile", "bench_rules") if "-DBENCH_PROFILE_RULES=1" in defs else ()
    roots.extend(profile_resources)
    elf = work / "image.elf"
    link = [cc, *CPU, opt, "-nostartfiles", "--specs=nosys.specs",
            "-fstack-usage", "-Wl,-T," + str(linker),
            "-Wl,-Map," + str(work / "image.map")]
    if gc:
        link += ["-Wl,--gc-sections"]
    if lto:
        link += ["-flto"]
    link += ["-Wl,--undefined=" + name for name in roots]
    run(*link, *objects, "-o", str(elf), cwd=work)
    raw_symbols = run(prefix + "nm", "-S", "--size-sort", "--defined-only", str(elf))
    symbols = symbol_sizes(raw_symbols)
    missing = set(roots) - symbols.keys()
    if missing:
        raise ValueError("missing sized link roots: " + ", ".join(sorted(missing)))
    if network:
        expected = 2048 if "-DBENCH_PAYLOAD_SLOTS=1" in defs else 5 * 2048
        if symbols["bench_payload"]["bytes"] != expected:
            raise ValueError("unexpected fixture payload size")
    rows = parse_sections(run(prefix + "objdump", "-h", str(elf)))
    frames = []
    for path in sorted(work.glob("*.su")):
        frames.extend({"file": path.name, **row}
                      for row in parse_stack(path.read_text(encoding="utf-8")))
    if any(row["kind"] == "dynamic" for row in frames):
        raise ValueError("unbounded compiler stack frame")
    if not lto and not frames:
        raise ValueError("missing non-LTO stack evidence")
    return {
        "defines": defs, "flags": flags, "link": link, "roots": roots,
        "sections": rows, "totals": account(rows),
        "object_sizes": sizes if not lto else None,
        "storage": {name: symbols["bench_" + name]["bytes"] for name in storage},
        "profile_resources": {name: symbols[name]["bytes"] for name in profile_resources},
        "symbols": symbols, "stack_frames": frames,
        "stack_note": "single frames only; LTO evidence may be unavailable",
    }


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--prefix", default="arm-none-eabi-")
    parser.add_argument("--output", type=Path, required=True)
    parser.add_argument("--quick", action="store_true", help="only -Os with sections and GC")
    args = parser.parse_args()
    cc = args.prefix + "gcc"
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        parser.error("output directory must be empty")
    compiler = run(cc, "--version").splitlines()[0]
    target = run(cc, "-dumpmachine").strip()
    if target != "arm-none-eabi":
        parser.error("expected ARM bare-metal GCC")
    report: dict[str, Any] = {
        "compiler": compiler, "target": target, "cpu": CPU,
        "linker": run(args.prefix + "ld", "--version").splitlines()[0],
        "revision": run("git", "rev-parse", "HEAD").strip(),
        "dirty": bool(run("git", "status", "--porcelain")),
        "scope": "link roots only; no actual profile data, UART backend or startup",
        "results": {},
    }
    opts = ["-Os"]
    if not args.quick:
        probe = subprocess.run(
            [cc, *CPU, "-Oz", "-x", "c", "-fsyntax-only", "-"],
            input="int x;\n", text=True, stdout=subprocess.PIPE,
            stderr=subprocess.PIPE, check=False,
        )
        if probe.returncode == 0:
            opts.append("-Oz")
        else:
            report["oz_probe_error"] = probe.stderr
    variants = (VARIANTS[2],) if args.quick else VARIANTS
    for name, (defs, apis, network) in configurations().items():
        for opt in opts:
            for variant, sections, gc, lto in variants:
                key = f"{name}_{opt[1:]}_{variant}"
                report["results"][key] = measure(
                    args.prefix, output / key, defs, apis, network,
                    opt, sections, gc, lto,
                )
                row = report["results"][key]["totals"]
                print(f"{key}: {row}", flush=True)
                if name == "softap_server_low_memory" and opt == "-Os" and variant == "gc":
                    for frame in sorted(report["results"][key]["stack_frames"],
                                        key=lambda item: (-item["bytes"], item["function"]))[:12]:
                        print(f"{key} single stack frame: {frame}", flush=True)
    (output / "report.json").write_text(
        json.dumps(report, indent=2, sort_keys=True) + "\n", encoding="utf-8",
    )


if __name__ == "__main__":
    main()
