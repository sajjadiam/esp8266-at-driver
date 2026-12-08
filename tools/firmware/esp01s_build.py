"""Prepare and validate the pinned ESP-AT ESP-01S commissioning build."""
import argparse
import csv
import hashlib
import json
import logging
import shutil
import subprocess
from pathlib import Path

AT_REF = "795c42d8f3ddb90544ade142433cec788711270c"
SDK_REF = "c965e03d2b7418b085c394dc98c6a0d3371c2abd"
FLASH_SIZE = 0x100000
APP_OFFSET = 0x20000
PARAM_OFFSET = 0x19000
PROFILE = "module_config/module_esp8266_1mb"
PARAM_CSV = "components/customized_partitions/raw_data/factory_param/factory_param_data.csv"
PIN_FIELDS = {
    "uart_port": "0", "uart_baudrate": "115200", "uart_tx_pin": "1",
    "uart_rx_pin": "3", "uart_cts_pin": "-1", "uart_rts_pin": "-1",
    "tx_control_pin": "-1", "rx_control_pin": "-1",
}
SETTINGS = {
    "CONFIG_AT_ENABLE": "y",
    "CONFIG_AT_BASE_ON_UART": "y",
    "CONFIG_AT_BASE_COMMAND_SUPPORT": "y",
    "CONFIG_AT_WIFI_COMMAND_SUPPORT": "y",
    "CONFIG_AT_NET_COMMAND_SUPPORT": "y",
    "CONFIG_AT_SOCKET_MAX_CONN_NUM": "5",
    "CONFIG_AT_UART_DEFAULT_FLOW_CONTROL": "0",
    "CONFIG_AT_UART_DEFAULT_DATABITS": "8",
    "CONFIG_AT_UART_DEFAULT_STOPBITS": "1",
    "CONFIG_AT_UART_DEFAULT_PARITY_BITS": "0",
    "CONFIG_AT_OTA_SUPPORT": "n",
    "CONFIG_ESP8266_XTAL_FREQ_26": "y",
    "CONFIG_ESPTOOLPY_FLASHMODE_DOUT": "y",
    "CONFIG_ESPTOOLPY_FLASHFREQ_80M": "n",
    "CONFIG_ESPTOOLPY_FLASHFREQ_40M": "y",
    "CONFIG_ESPTOOLPY_FLASHFREQ": '"40m"',
    "CONFIG_ESPTOOLPY_FLASHSIZE_1MB": "y",
}


def require(condition: bool, message: str) -> None:
    if not condition:
        raise RuntimeError(message)


def revision(path: Path) -> str:
    return subprocess.check_output(
        ["git", "-C", str(path), "rev-parse", "HEAD"], text=True
    ).strip()


def config_values(path: Path) -> dict:
    result = {}
    for line in path.read_text().splitlines():
        if line.startswith("CONFIG_") and "=" in line:
            key, value = line.split("=", 1)
            result[key] = value
        elif line.startswith("# CONFIG_") and line.endswith(" is not set"):
            result[line[2:-11]] = "n"
    return result


def prepare(root: Path) -> None:
    require(revision(root) == AT_REF, "unexpected ESP-AT commit")
    require(revision(root / "esp-idf") == SDK_REF, "unexpected SDK commit")
    path = root / PARAM_CSV
    with path.open(newline="") as stream:
        reader = csv.DictReader(stream)
        rows = list(reader)
        fields = reader.fieldnames
    require(fields is not None and set(PIN_FIELDS) <= set(fields),
            "factory CSV schema mismatch")
    matches = [row for row in rows if row["platform"] == "PLATFORM_ESP8266"
               and row["module_name"] == "ESP8266_1MB"]
    require(len(matches) == 1, "1 MB profile missing or ambiguous")
    row = matches[0]
    require(row["uart_tx_pin"] == "15" and row["uart_rx_pin"] == "13",
            "unexpected original routing")
    row.update(PIN_FIELDS)
    # Leave RF regulatory domain and TX power as upstream defaults.
    # Product commissioning must set the actual deployment country.
    with path.open("w", newline="") as stream:
        writer = csv.DictWriter(stream, fieldnames=fields)
        writer.writeheader()
        writer.writerows(rows)
    cfg = root / PROFILE / "sdkconfig.defaults"
    old = cfg.read_text().splitlines()
    keys = set(SETTINGS)
    kept = [line for line in old if line.split("=", 1)[0] not in keys
            and not any(line == "# " + key + " is not set" for key in keys)]
    cfg.write_text("\n".join(kept) + "\n" +
                   "\n".join(f"{key}={value}" for key, value in SETTINGS.items()) + "\n")
    (root / "build").mkdir(exist_ok=True)
    (root / "build/module_info.json").write_text(json.dumps({
        "platform": "PLATFORM_ESP8266", "module": "ESP8266_1MB", "silence": 0
    }) + "\n")
    logging.info("Prepared 1 MiB UART0 TX1/RX3, no flow control")


def package(root: Path, output: Path) -> None:
    require(revision(root) == AT_REF, "ESP-AT revision changed")
    require(revision(root / "esp-idf") == SDK_REF, "SDK revision changed")
    cfg = config_values(root / "sdkconfig")
    for key, value in SETTINGS.items():
        require(cfg.get(key, "n") == value, f"sdkconfig mismatch: {key}")
    require(cfg.get("CONFIG_ESPTOOLPY_FLASHSIZE") == '"1MB"', "wrong flash size")
    require(cfg.get("CONFIG_ESP8266_XTAL_FREQ") == "26", "wrong XTAL")
    build = root / "build"
    image = (build / "factory/factory_ESP8266_1MB.bin").read_bytes()
    app = (build / "esp-at.bin").read_bytes()
    param = (build / "customized_partitions/factory_param.bin").read_bytes()
    require(len(image) == FLASH_SIZE, "factory image must be exactly 1 MiB")
    require(0 < len(app) <= FLASH_SIZE - APP_OFFSET, "app exceeds 896 KiB")
    require(image[APP_OFFSET:APP_OFFSET + len(app)] == app, "app offset mismatch")
    require(len(param) == 4096, "invalid factory parameter size")
    require(image[PARAM_OFFSET:PARAM_OFFSET + len(param)] == param,
            "factory parameter offset mismatch")
    require(param[:3] == bytes.fromhex("fcfc03"), "factory parameter version")
    require(param[5] == 0 and int.from_bytes(param[12:16], "little") == 115200,
            "UART port/baud mismatch")
    require(param[16:22] == bytes([1, 3, 255, 255, 255, 255]),
            "UART pin or flow-control mapping mismatch")
    require(param[24:56].split(b"\0")[0] == b"PLATFORM_ESP8266" and
            param[56:88].split(b"\0")[0] == b"ESP8266_1MB", "wrong factory module")
    require(image[:4] == bytes.fromhex("e9") + image[1:2] + bytes.fromhex("0320"),
            "boot header must specify DOUT/1MB/40MHz")
    # Independently check every flash segment against the merged image, except
    # the bootloader header bytes intentionally set by the upstream merger.
    import shlex
    args = shlex.split((build / "flash_project_args").read_text())
    segments = []
    for index, token in enumerate(args[:-1]):
        if not token.startswith("0x"):
            continue
        address = int(token, 16)
        source = (build / args[index + 1]).resolve()
        require(build.resolve() in source.parents, "segment outside build")
        data = source.read_bytes()
        require(0 <= address < FLASH_SIZE and len(data) > 0 and
                address + len(data) <= FLASH_SIZE, "segment outside flash")
        merged = image[address:address + len(data)]
        if address == 0:
            require(merged[:2] == data[:2] and merged[4:] == data[4:],
                    "bootloader segment mismatch")
        else:
            require(merged == data, f"segment mismatch at {address:#x}")
        segments.append((address, address + len(data), str(source.relative_to(build.resolve()))))
    segments.sort()
    require({0, APP_OFFSET, PARAM_OFFSET, 0x8000, 0x18000} <=
            {start for start, _, _ in segments}, "missing mandatory segment")
    require(all(a[1] <= b[0] for a, b in zip(segments, segments[1:])),
            "overlapping flash segments")
    output.mkdir(parents=True, exist_ok=False)
    name = "ESP01S-ESP-AT-2.3.0.0-1MB.bin"
    (output / name).write_bytes(image)
    for src, dest in [(root / "sdkconfig", "sdkconfig"),
                      (root / PARAM_CSV, "factory_param_data.csv"),
                      (root / PROFILE / "partitions_at.csv", "partitions_at.csv"),
                      (root / PROFILE / "at_customize.csv", "at_customize.csv"),
                      (build / "flash_project_args", "upstream_flash_project_args.txt")]:
        shutil.copyfile(src, output / dest)
    (output / "manifest.json").write_text(json.dumps({
        "status": "candidate-not-HIL-qualified",
        "esp_at_commit": AT_REF, "sdk_commit": SDK_REF,
        "image": name, "flash_bytes": len(image), "app_bytes": len(app),
        "app_limit": FLASH_SIZE - APP_OFFSET,
        "flash_offset": 0, "flash_mode": "dout", "flash_frequency": "40m",
        "uart": PIN_FIELDS, "segments": segments,
        "sha256": hashlib.sha256(image).hexdigest(),
    }, indent=2) + "\n")
    (output / "SHA256SUMS").write_text("".join(
        f"{hashlib.sha256(p.read_bytes()).hexdigest()}  {p.name}\n"
        for p in sorted(output.iterdir()) if p.is_file()
    ))
    logging.info("Validated factory image; app %d / %d bytes", len(app),
                 FLASH_SIZE - APP_OFFSET)


def main() -> None:
    logging.basicConfig(level=logging.INFO, format="%(levelname)s: %(message)s")
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("command", choices=["prepare", "package"])
    parser.add_argument("root", type=Path)
    parser.add_argument("--output", type=Path)
    args = parser.parse_args()
    if args.command == "prepare":
        prepare(args.root.resolve())
    else:
        if args.output is None:
            parser.error("--output is required for package")
        package(args.root.resolve(), args.output.resolve())


if __name__ == "__main__":
    main()
