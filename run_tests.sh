#!/bin/sh
set -eu
cd "$(dirname "$0")"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
flags='-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wundef -Werror'
minimal='-DESP8266_ENABLE_WIFI=0 -DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0 -DESP8266_ENABLE_PROFILE_ESP_AT_2_3=0'
full=$(sed -n 's/^#ifndef \(ESP8266_ENABLE_[A-Z0-9_]*\)$/-D\1=1/p' src/esp8266_config.h | tr '\n' ' ')
sanitize='-g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-pie'
# Compile identical core objects once per compiler/configuration. Test TUs
# still use identical flags, and each test links/runs with both sanitizers.
build_core() {
    for source in esp8266 esp8266_parser esp8266_io esp8266_response esp8266_transaction; do
        "$cc" $flags $defs $sanitize -Isrc -c "src/$source.c" -o "$build/$source.o"
    done
}
for cc in gcc clang; do
    for mode in default minimal full udp tls no_table typed_network; do
        case "$mode" in
            default) defs='' ;;
            minimal) defs=$minimal ;;
            full) defs=$full ;;
            udp) defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_UDP=1' ;;
            tls) defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_TLS=1' ;;
            no_table) defs='-DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0' ;;
            typed_network) defs='-DESP8266_ENABLE_CUSTOM_AT=0' ;;
        esac
        build_core
        printf '%s %s: ' "$cc" "$mode"
        # Intentional shell splitting for compiler flags.
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_init.c -o "$build/test"
        "$build/test"
        printf '%s %s deinit: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_deinit.c -o "$build/test"
        "$build/test"
        printf '%s %s start: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_start.c -o "$build/test"
        "$build/test"
        printf '%s %s recover: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_recover.c -o "$build/test"
        "$build/test"
        printf '%s %s build_command: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_build_command.c -o "$build/test"
        "$build/test"
        printf '%s %s submit: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_submit.c -o "$build/test"
        "$build/test"
        printf '%s %s cancel: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_cancel.c -o "$build/test"
        "$build/test"
        printf '%s %s take_result: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_take_result.c -o "$build/test"
        "$build/test"
        printf '%s %s take_event: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_take_event.c -o "$build/test"
        "$build/test"
        printf '%s %s get_snapshot: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_snapshot.c -o "$build/test"
        "$build/test"
        printf '%s %s get_fault: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_fault.c -o "$build/test"
        "$build/test"
        printf '%s %s get_firmware_info: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_firmware_info.c -o "$build/test"
        "$build/test"
        printf '%s %s get_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_statistics.c -o "$build/test"
        "$build/test"
        printf '%s %s reset_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_reset_statistics.c -o "$build/test"
        "$build/test"
        printf '%s %s has_pending: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_has_pending.c -o "$build/test"
        "$build/test"
        printf '%s %s next_deadline: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_next_deadline.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_text: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_text.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_prompt: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_prompt.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_decimal: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_decimal.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_ipd: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_ipd.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_binary: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_binary.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_passive: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_passive.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_guard: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_guard.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_dispatch: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_dispatch.c -o "$build/test"
        "$build/test"
        printf '%s %s parser_partition: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_parser_partition.c -o "$build/test"
        "$build/test"
        printf '%s %s io: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_io.c -o "$build/test"
        "$build/test"
        printf '%s %s response: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_response.c -o "$build/test"
        "$build/test"
        printf '%s %s transaction: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_transaction.c -o "$build/test"
        "$build/test"
        printf '%s %s send: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_send.c -o "$build/test"
        "$build/test"
        printf '%s %s terminal: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_terminal.c -o "$build/test"
        "$build/test"
        printf '%s %s urc: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_urc.c -o "$build/test"
        "$build/test"
        printf '%s %s stop: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_stop.c -o "$build/test"
        "$build/test"
        printf '%s %s recovery_execution: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_recovery_execution.c -o "$build/test"
        "$build/test"
        printf '%s %s physical_recovery: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_physical_recovery.c -o "$build/test"
        "$build/test"
        printf '%s %s boot_qualification: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_boot_qualification.c -o "$build/test"
        "$build/test"
        printf '%s %s at_probe: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_at_probe.c -o "$build/test"
        "$build/test"
        printf '%s %s gmr: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_gmr.c -o "$build/test"
        "$build/test"
        printf '%s %s gmr_transport: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_gmr_transport.c -o "$build/test"
        "$build/test"
        printf '%s %s profile_match: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_profile_match.c -o "$build/test"
        "$build/test"
        printf '%s %s session_commit: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_session_commit.c -o "$build/test"
        "$build/test"
        printf '%s %s bootstrap_process: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
        "$build/test"
        printf '%s %s ready_process: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_ready_process.c -o "$build/test"
        "$build/test"
        printf '%s %s software_reset: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_software_reset.c -o "$build/test"
        "$build/test"
        printf '%s %s stream_rx: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_stream_rx.c -o "$build/test"
        "$build/test"
    done
done
# Independently exercise optional TX modes and CUSTOM_AT without any network transport.
for cc in gcc clang; do
    for mode in raw_only copy_only stream_only; do
        case "$mode" in
            raw_only) defs='-DESP8266_ENABLE_WIFI=0 -DESP8266_ENABLE_TCP=0' ;;
            copy_only) defs='-DESP8266_ENABLE_TX_COPY=1 -DESP8266_ENABLE_TX_STREAM=0' ;;
            stream_only) defs='-DESP8266_ENABLE_TX_COPY=0 -DESP8266_ENABLE_TX_STREAM=1' ;;
        esac
        build_core
        printf '%s %s submit: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_submit.c -o "$build/test"
        "$build/test"
    done
done
# Wi-Fi-only typed API must not depend on either CUSTOM_AT or network.
for cc in gcc clang; do
    defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0'
    build_core
    printf '%s wifi_typed bootstrap_process: ' "$cc"
    "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
    "$build/test"
done
# UDP-only typed operation with independent TX ownership options.
# Run the complete public bootstrap/network fixture, not the entire matrix again.
for cc in gcc clang; do
    for mode in udp_typed udp_copy udp_stream; do
        defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_UDP=1 -DESP8266_ENABLE_CUSTOM_AT=0'
        case "$mode" in
            udp_copy) defs="$defs -DESP8266_ENABLE_TX_COPY=1" ;;
            udp_stream) defs="$defs -DESP8266_ENABLE_TX_STREAM=1" ;;
        esac
        build_core
        printf '%s %s bootstrap_process: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
        "$build/test"
        nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_send_datagram$'
        if nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_(send|submit)$'; then
            echo "Unexpected stream/raw send symbol in UDP-only typed build" >&2
            exit 1
        fi
    done
done
# Exercise the queue independently of other optional capabilities and verify removal.
for cc in gcc clang; do
    for mode in event_only event_default; do
        case "$mode" in
            event_only) defs="$minimal -DESP8266_ENABLE_EVENT_QUEUE=1" ;;
            event_default) defs='-DESP8266_ENABLE_EVENT_QUEUE=1' ;;
        esac
        build_core
        printf '%s %s take_event: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_take_event.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(take_event|event_queue_valid)$'; then
        echo "Unexpected event consumer symbol in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_take_event$'
    printf '%s event consumer symbols: PASS (off/on)\n' "$cc"
done
for target in 'arm-none-eabi -mcpu=cortex-m0plus -mthumb' 'riscv32-none-elf -march=rv32imac' 'avr -mmcu=atmega328p'; do
    for mode in minimal full; do
        if [ "$mode" = minimal ]; then defs=$minimal; else defs=$full; fi
        printf 'Clang %s %s: ' "$target" "$mode"
        clang --target=$target $flags $defs -ffreestanding -fsyntax-only -Isrc src/esp8266.c src/esp8266_parser.c src/esp8266_io.c src/esp8266_response.c src/esp8266_transaction.c
        printf 'PASS (syntax only)\n'
    done
done
# Snapshot-only builds for independent observed Wi-Fi and transport domains.
for cc in gcc clang; do
    for mode in wifi_only network_only; do
        case "$mode" in
            wifi_only) defs='-DESP8266_ENABLE_TCP=0' ;;
            network_only) defs='-DESP8266_ENABLE_WIFI=0' ;;
        esac
        build_core
        printf '%s %s snapshot: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_snapshot.c -o "$build/test"
        "$build/test"
    done
done
# Statistics independently of network and other optional features.
for cc in gcc clang; do
    for mode in stats_only stats_default; do
        case "$mode" in
            stats_only) defs="$minimal -DESP8266_ENABLE_STATISTICS=1" ;;
            stats_default) defs='-DESP8266_ENABLE_STATISTICS=1' ;;
        esac
        build_core
        printf '%s %s get_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_statistics.c -o "$build/test"
        "$build/test"
        printf '%s %s reset_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_reset_statistics.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(get_statistics|reset_statistics)$'; then
        echo "Unexpected statistics getter in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_get_statistics$'
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_reset_statistics$'
    printf '%s statistics getter/reset symbols: PASS (off/on)\n' "$cc"
done

        if nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_(send|submit)
for cc in gcc clang; do
    for mode in event_only event_default; do
        case "$mode" in
            event_only) defs="$minimal -DESP8266_ENABLE_EVENT_QUEUE=1" ;;
            event_default) defs='-DESP8266_ENABLE_EVENT_QUEUE=1' ;;
        esac
        build_core
        printf '%s %s take_event: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_take_event.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(take_event|event_queue_valid)$'; then
        echo "Unexpected event consumer symbol in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_take_event$'
    printf '%s event consumer symbols: PASS (off/on)\n' "$cc"
done
for target in 'arm-none-eabi -mcpu=cortex-m0plus -mthumb' 'riscv32-none-elf -march=rv32imac' 'avr -mmcu=atmega328p'; do
    for mode in minimal full; do
        if [ "$mode" = minimal ]; then defs=$minimal; else defs=$full; fi
        printf 'Clang %s %s: ' "$target" "$mode"
        clang --target=$target $flags $defs -ffreestanding -fsyntax-only -Isrc src/esp8266.c src/esp8266_parser.c src/esp8266_io.c src/esp8266_response.c src/esp8266_transaction.c
        printf 'PASS (syntax only)\n'
    done
done
# Snapshot-only builds for independent observed Wi-Fi and transport domains.
for cc in gcc clang; do
    for mode in wifi_only network_only; do
        case "$mode" in
            wifi_only) defs='-DESP8266_ENABLE_TCP=0' ;;
            network_only) defs='-DESP8266_ENABLE_WIFI=0' ;;
        esac
        build_core
        printf '%s %s snapshot: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_snapshot.c -o "$build/test"
        "$build/test"
    done
done
# Statistics independently of network and other optional features.
for cc in gcc clang; do
    for mode in stats_only stats_default; do
        case "$mode" in
            stats_only) defs="$minimal -DESP8266_ENABLE_STATISTICS=1" ;;
            stats_default) defs='-DESP8266_ENABLE_STATISTICS=1' ;;
        esac
        build_core
        printf '%s %s get_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_statistics.c -o "$build/test"
        "$build/test"
        printf '%s %s reset_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_reset_statistics.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(get_statistics|reset_statistics)$'; then
        echo "Unexpected statistics getter in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_get_statistics$'
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_reset_statistics$'
    printf '%s statistics getter/reset symbols: PASS (off/on)\n' "$cc"
done
; then
            echo "Unexpected stream/raw send symbol in UDP-only typed build" >&2
            exit 1
        fi
    done
done
# Exercise the queue independently of other optional capabilities and verify removal.
for cc in gcc clang; do
    for mode in event_only event_default; do
        case "$mode" in
            event_only) defs="$minimal -DESP8266_ENABLE_EVENT_QUEUE=1" ;;
            event_default) defs='-DESP8266_ENABLE_EVENT_QUEUE=1' ;;
        esac
        build_core
        printf '%s %s take_event: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_take_event.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_EVENT_QUEUE=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(take_event|event_queue_valid)$'; then
        echo "Unexpected event consumer symbol in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_take_event$'
    printf '%s event consumer symbols: PASS (off/on)\n' "$cc"
done
for target in 'arm-none-eabi -mcpu=cortex-m0plus -mthumb' 'riscv32-none-elf -march=rv32imac' 'avr -mmcu=atmega328p'; do
    for mode in minimal full; do
        if [ "$mode" = minimal ]; then defs=$minimal; else defs=$full; fi
        printf 'Clang %s %s: ' "$target" "$mode"
        clang --target=$target $flags $defs -ffreestanding -fsyntax-only -Isrc src/esp8266.c src/esp8266_parser.c src/esp8266_io.c src/esp8266_response.c src/esp8266_transaction.c
        printf 'PASS (syntax only)\n'
    done
done
# Snapshot-only builds for independent observed Wi-Fi and transport domains.
for cc in gcc clang; do
    for mode in wifi_only network_only; do
        case "$mode" in
            wifi_only) defs='-DESP8266_ENABLE_TCP=0' ;;
            network_only) defs='-DESP8266_ENABLE_WIFI=0' ;;
        esac
        build_core
        printf '%s %s snapshot: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_snapshot.c -o "$build/test"
        "$build/test"
    done
done
# Statistics independently of network and other optional features.
for cc in gcc clang; do
    for mode in stats_only stats_default; do
        case "$mode" in
            stats_only) defs="$minimal -DESP8266_ENABLE_STATISTICS=1" ;;
            stats_default) defs='-DESP8266_ENABLE_STATISTICS=1' ;;
        esac
        build_core
        printf '%s %s get_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_get_statistics.c -o "$build/test"
        "$build/test"
        printf '%s %s reset_statistics: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_reset_statistics.c -o "$build/test"
        "$build/test"
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=0 -c src/esp8266.c -o "$build/off.o"
    "$cc" $flags -Isrc -DESP8266_ENABLE_STATISTICS=1 -c src/esp8266.c -o "$build/on.o"
    if nm "$build/off.o" | grep -Eq 'esp8266_(get_statistics|reset_statistics)$'; then
        echo "Unexpected statistics getter in disabled build" >&2
        exit 1
    fi
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_get_statistics$'
    nm "$build/on.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_reset_statistics$'
    printf '%s statistics getter/reset symbols: PASS (off/on)\n' "$cc"
done
