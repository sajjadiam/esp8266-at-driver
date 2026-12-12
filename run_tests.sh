#!/bin/sh
set -eu
cd "$(dirname "$0")"
# HIL checker tests are synthetic evidence only.
PYTHONDONTWRITEBYTECODE=1 python3 tools/hil/test_hil_check.py
# Native resource inventory; not a target memory or WCET claim.
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/test_resource_report.py
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/test_target_report.py
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/resource_report.py
# Optional ports must not enter an unreferenced linked image.
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/port_link_audit.py --cc gcc
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/port_link_audit.py --cc clang
# Cortex-M0+ non-LTO direct core call chains, not a firmware stack bound.
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/test_stack_chain_report.py
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/stack_chain_report.py --preset softap_server_low_memory
PYTHONDONTWRITEBYTECODE=1 python3 tools/resources/stack_chain_report.py --preset softap_server_low_memory_no_dhcp_diagnostics
# Public API declaration, symbol and link audit.
PYTHONDONTWRITEBYTECODE=1 python3 tools/api/test_api_audit.py
PYTHONDONTWRITEBYTECODE=1 python3 tools/api/api_audit.py --root .
# Feature mask consistency, independent native compiler probes.
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/test_feature_audit.py
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/feature_audit.py --root . --cc gcc
PYTHONDONTWRITEBYTECODE=1 python3 tools/features/feature_audit.py --root . --cc clang
./run_dependency_audit.sh
./run_p09_fuzz.sh 100000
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
        if [ "$mode" = typed_network ]; then
            strings -a "$build/esp8266.o" > "$build/wifi-strings"
            if grep -Ex '(AT\+CWSAP|AT\+CIPAP|AT\+CIPAPMAC|AT\+CWDHCPS|AT\+CIPDNS|\+CIPAP:(ip|gateway|netmask):|\+CIPAPMAC:)' "$build/wifi-strings"; then
                echo "Unexpected disabled AP/DNS stem or prefix" >&2
                exit 1
            fi
        fi
        # The owner example is compile-checked, not target-executed.
        "$cc" $flags $defs -ffreestanding -Isrc -Iexamples -c examples/owner_service.c -o "$build/owner_service.o"
        printf '%s %s: ' "$cc" "$mode"
        # Intentional shell splitting for compiler flags.
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_init.c -o "$build/test"
        "$build/test"
        printf '%s %s port_integration: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc -Iports "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" ports/esp8266_buffered_port.c ports/esp8266_recovery_port.c tests/host/test_port_integration.c -o "$build/test"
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
        printf '%s %s server_deadline: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc tests/host/test_server_deadline.c -o "$build/test"
        "$build/test"
        printf '%s %s server_executor: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_server_executor.c -o "$build/test"
        "$build/test"
        printf '%s %s server_links: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_server_links.c -o "$build/test"
        "$build/test"
        printf '%s %s server_state: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc tests/host/test_server_state.c -o "$build/test"
        "$build/test"
        printf '%s %s server_plan: ' "$cc" "$mode"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_server_plan.c -o "$build/test"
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
# Optional buffered port has no core or vendor dependencies.
for cc in gcc clang; do
    for defs in '' "$minimal" "$full"; do
        printf '%s buffered_port: ' "$cc"
        "$cc" $flags $defs $sanitize -no-pie -Isrc -Iports ports/esp8266_buffered_port.c tests/host/test_buffered_port.c -o "$build/test"
        "$build/test"
        printf '%s irq_port: ' "$cc"
        "$cc" $flags $defs $sanitize -no-pie -Isrc -Iports ports/esp8266_buffered_port.c ports/esp8266_irq_port.c tests/host/test_irq_port.c -o "$build/test"
        "$build/test"
        printf '%s dma_port: ' "$cc"
        "$cc" $flags $defs $sanitize -no-pie -Isrc -Iports ports/esp8266_buffered_port.c ports/esp8266_dma_port.c tests/host/test_dma_port.c -o "$build/test"
        "$build/test"
        printf '%s recovery_port: ' "$cc"
        "$cc" $flags $defs $sanitize -no-pie -Isrc -Iports ports/esp8266_recovery_port.c tests/host/test_recovery_port.c -o "$build/test"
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
    defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_WIFI_SCAN=1 -DESP8266_ENABLE_DNS=1'
    build_core
    printf '%s wifi_typed bootstrap_process: ' "$cc"
    "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
    "$build/test"
done
# AP-only typed operation, independently of STA, scan, CUSTOM_AT and network.
for cc in gcc clang; do
    for diagnostics in 0 1; do
        defs="-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_WIFI_STA=0 -DESP8266_ENABLE_WIFI_AP=1 -DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=$diagnostics"
        build_core
        printf '%s ap_typed diagnostics=%s bootstrap_process: ' "$cc" "$diagnostics"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
        "$build/test"
        for symbol in wifi_query_dhcp_server wifi_query_dhcp_pool wifi_list_dhcp_stations wifi_station_next; do
            if nm "$build/esp8266.o" | grep -Eq "[[:space:]]T[[:space:]]esp8266_$symbol$"; then
                test "$diagnostics" = 1
            else
                test "$diagnostics" = 0
            fi
        done
        nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_wifi_set_dhcp_server_enabled$'
        nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_wifi_configure_dhcp_server$'
        nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_wifi_qualify_ap_ipv4$'
    done
    for invalid in '-DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=2' '-DESP8266_ENABLE_WIFI_AP=0 -DESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS=1'; do
        if "$cc" $flags $invalid -Isrc -x c -fsyntax-only src/esp8266.h > "$build/invalid-switch" 2>&1; then
            echo "unexpected valid DHCP diagnostic switch: $invalid" >&2
            exit 1
        fi
        grep -q 'WIFI_AP_DHCP_DIAGNOSTICS' "$build/invalid-switch"
    done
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
# TCP client disabled while UDP retains the shared connect API.
for cc in gcc clang; do
    defs='-DESP8266_ENABLE_TCP_CLIENT=0 -DESP8266_ENABLE_UDP=1 -DESP8266_ENABLE_CUSTOM_AT=0'
    build_core
    printf '%s udp_without_tcp_client bootstrap_process: ' "$cc"
    "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_bootstrap_process.c -o "$build/test"
    "$build/test"
    nm "$build/esp8266.o" | grep -Eq '[[:space:]]T[[:space:]]esp8266_connect$'
    for invalid in '-DESP8266_ENABLE_TCP_CLIENT=2' '-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_TCP_CLIENT=1'; do
        if "$cc" $flags $invalid -Isrc -x c -fsyntax-only src/esp8266.h > "$build/invalid.log" 2>&1; then
            echo "Unexpected accepted TCP_CLIENT configuration" >&2
            exit 1
        fi
        grep -q 'TCP_CLIENT' "$build/invalid.log"
    done
    printf '%s TCP_CLIENT dependency checks: PASS\n' "$cc"
done
# Passive framing is optional; the prefix safety boundary is not.
for cc in gcc clang; do
    for mode in passive_on passive_off; do
        case "$mode" in
            passive_on) defs='-DESP8266_ENABLE_PASSIVE_RX=1' ;;
            passive_off) defs='-DESP8266_ENABLE_PASSIVE_RX=0' ;;
        esac
        build_core
        for test in parser_passive parser_dispatch parser_partition bootstrap_process; do
            printf '%s %s %s: ' "$cc" "$mode" "$test"
            "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
            "$build/test"
        done
        nm --defined-only "$build/esp8266_parser.o" > "$build/parser-symbols"
        if [ "$mode" = passive_off ]; then
            if grep -Eq '[[:space:]][Tt][[:space:]]esp8266_(parser_pending_step|parser_recvdata_step|pending_finish|recvdata_finish)$' "$build/parser-symbols"; then
                echo "Unexpected passive parser symbol in disabled build" >&2
                exit 1
            fi
        else
            for api in pending_step recvdata_step; do
                grep -Eq "[[:space:]]T[[:space:]]esp8266_parser_$api$" "$build/parser-symbols"
            done
        fi
        printf '%s %s parser symbols: PASS\n' "$cc" "$mode"
    done
done
# TCP server must work without CUSTOM_AT and with either stream storage
# implementation independently. Use the actual public-init fixture.
for cc in gcc clang; do
    for mode in server_linear server_ring server_typed_linear server_typed_ring server_only_ring server_softap_minimal server_softap_table server_shared_linear server_shared_ring server_shared_mixed server_low_memory_linear server_low_memory_ring; do
        defs='-DESP8266_ENABLE_TCP_SERVER=1'
        case "$mode" in
            server_linear|server_typed_linear|server_shared_linear|server_shared_mixed)
                defs="$defs -DESP8266_ENABLE_RX_LINEAR_BUFFER=1 -DESP8266_ENABLE_RX_RING_BUFFER=0" ;;
            server_ring|server_typed_ring|server_only_ring|server_shared_ring)
                defs="$defs -DESP8266_ENABLE_RX_LINEAR_BUFFER=0 -DESP8266_ENABLE_RX_RING_BUFFER=1" ;;
            server_softap_minimal|server_softap_table|server_low_memory_linear|server_low_memory_ring)
                # Match the SoftAP server resource presets.
                defs=$(sed -n 's/^#ifndef ESP8266_ENABLE_\([A-Z0-9_]*\)$/\1/p' src/esp8266_config.h |
                    while IFS= read -r feature; do
                        case "$feature" in
                            WIFI|WIFI_AP|TCP|TCP_SERVER|PROFILE_ESP_AT_2_3)
                                printf '%s ' "-DESP8266_ENABLE_$feature=1" ;;
                            RX_LINEAR_BUFFER|RX_RING_BUFFER)
                                if { [ "$feature" = RX_LINEAR_BUFFER ] && [ "$mode" != server_low_memory_ring ]; } ||
                                    { [ "$feature" = RX_RING_BUFFER ] && [ "$mode" = server_low_memory_ring ]; }; then
                                    printf '%s ' "-DESP8266_ENABLE_$feature=1"
                                else
                                    printf '%s ' "-DESP8266_ENABLE_$feature=0"
                                fi ;;
                            SOFTWARE_RESET|POWER_CYCLE)
                                case "$mode" in
                                    server_low_memory_*) printf '%s ' "-DESP8266_ENABLE_$feature=0" ;;
                                    *) printf '%s ' "-DESP8266_ENABLE_$feature=1" ;;
                                esac ;;
                            SERVER_SHARED_RX|COMPACT_PROFILE_RULES)
                                case "$mode" in
                                    server_low_memory_*) printf '%s ' "-DESP8266_ENABLE_$feature=1" ;;
                                    *) printf '%s ' "-DESP8266_ENABLE_$feature=0" ;;
                                esac ;;
                            DEFAULT_COMMAND_TABLE)
                                if [ "$mode" = server_softap_table ]; then
                                    printf '%s ' "-DESP8266_ENABLE_$feature=1"
                                else
                                    printf '%s ' "-DESP8266_ENABLE_$feature=0"
                                fi ;;
                            *) printf '%s ' "-DESP8266_ENABLE_$feature=0" ;;
                        esac
                    done) ;;
        esac
        case "$mode" in
            server_typed_*) defs="$defs -DESP8266_ENABLE_CUSTOM_AT=0" ;;
            server_only_ring) defs="$defs -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_TCP_CLIENT=0" ;;
            server_shared_linear|server_shared_ring) defs="$defs -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_TCP_CLIENT=0 -DESP8266_ENABLE_PASSIVE_RX=0 -DESP8266_ENABLE_SERVER_SHARED_RX=1" ;;
            server_shared_mixed) defs="$defs -DESP8266_ENABLE_TCP_CLIENT=0 -DESP8266_ENABLE_SERVER_SHARED_RX=1 -DESP8266_ENABLE_UDP=1 -DESP8266_ENABLE_TLS=1" ;;
        esac
        build_core
        for test in init build_command bootstrap_process server_deadline server_plan server_links server_state server_executor; do
            printf '%s %s %s: ' "$cc" "$mode" "$test"
            "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
            "$build/test"
        done
        case "$mode" in
            server_low_memory_*)
                for test in software_reset physical_recovery recovery_execution boot_qualification profile_match; do
                    printf '%s %s %s: ' "$cc" "$mode" "$test"
                    "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
                    "$build/test"
                done ;;
        esac
        nm --defined-only "$build/esp8266.o" > "$build/server-symbols"
        for api in start stop cancel take_result get_state; do
            grep -Eq "[[:space:]]T[[:space:]]esp8266_server_$api$" "$build/server-symbols"
        done
        case "$mode" in
            server_typed_*|server_only_ring|server_softap_minimal|server_softap_table|server_shared_linear|server_shared_ring|server_low_memory_*)
                if grep -Eq '[[:space:]]T[[:space:]]esp8266_submit$' "$build/server-symbols"; then
                    echo "Unexpected raw submit symbol in typed server build" >&2
                    exit 1
                fi ;;
        esac
        if [ "$mode" = server_only_ring ] || [ "$mode" = server_softap_minimal ] || [ "$mode" = server_shared_linear ] || [ "$mode" = server_shared_ring ]; then
            if grep -Eq '[[:space:]][Tt][[:space:]]esp8266_(connect|net_host)$' "$build/server-symbols"; then
                echo "Unexpected TCP client symbol in server-only build" >&2
                exit 1
            fi
        fi
        if [ "$mode" = server_softap_minimal ] || [ "$mode" = server_low_memory_linear ] || [ "$mode" = server_low_memory_ring ]; then
            if grep -Eq '[[:space:]][TtRrDd][[:space:]]esp8266_(connect|net_host|wifi_join|wifi_leave|wifi_scan|wifi_configure_dns|pull_rx|send_datagram|receive_datagram|default_commands)$' "$build/server-symbols"; then
                echo "Unexpected disabled feature symbol in minimal SoftAP server build" >&2
                exit 1
            fi
            strings -a "$build/esp8266.o" > "$build/wifi-strings"
            if grep -Ex '(AT\+CWJAP|AT\+CWQAP|AT\+CIPSTA|AT\+CIPSTAMAC|AT\+CWHOSTNAME|AT\+CIPDNS|\+CIPSTA:(ip|gateway|netmask):|\+CIPSTAMAC:)' "$build/wifi-strings"; then
                echo "Unexpected disabled STA/DNS stem or prefix" >&2
                exit 1
            fi
            for api in wifi_prepare_volatile wifi_set_mode wifi_configure_ap wifi_set_dhcp_server_enabled wifi_qualify_ap_ipv4 send read disconnect qualify_network; do
                grep -Eq "[[:space:]]T[[:space:]]esp8266_$api$" "$build/server-symbols"
            done
            printf '%s %s API symbols: PASS\n' "$cc" "$mode"
        fi
    done
    "$cc" $flags -Isrc -DESP8266_ENABLE_TCP_SERVER=0 -c src/esp8266.c -o "$build/off.o"
    nm --defined-only "$build/off.o" > "$build/server-symbols"
    if grep -Eq '[[:space:]][Tt][[:space:]]esp8266_server_' "$build/server-symbols"; then
        echo "Unexpected server symbol in disabled build" >&2
        exit 1
    fi
    printf '%s server API symbols: PASS (off/on)\n' "$cc"
    for invalid in '-DESP8266_ENABLE_SERVER_SHARED_RX=2' '-DESP8266_ENABLE_SERVER_SHARED_RX=1 -DESP8266_ENABLE_TCP_SERVER=0' '-DESP8266_ENABLE_SERVER_SHARED_RX=1 -DESP8266_ENABLE_TCP_SERVER=1 -DESP8266_ENABLE_RX_LINEAR_BUFFER=0 -DESP8266_ENABLE_RX_RING_BUFFER=0'; do
        if "$cc" $flags $invalid -Isrc -fsyntax-only src/esp8266.c > "$build/invalid-switch" 2>&1; then
            echo "Invalid SERVER_SHARED_RX configuration accepted" >&2
            exit 1
        fi
        grep -Eq 'ESP8266_ENABLE_SERVER_SHARED_RX must be 0 or 1|SERVER_SHARED_RX requires TCP_SERVER and stream storage' "$build/invalid-switch"
    done
done
# Independently disable typed software recovery without changing physical attach.
for cc in gcc clang; do
    for mode in software_reset_off software_reset_off_auto; do
        defs='-DESP8266_ENABLE_SOFTWARE_RESET=0 -DESP8266_ENABLE_TCP_SERVER=1'
        if [ "$mode" = software_reset_off_auto ]; then
            defs="$defs -DESP8266_ENABLE_AUTO_RECOVERY=1"
        fi
        build_core
        for test in init software_reset bootstrap_process boot_qualification physical_recovery server_executor; do
            printf '%s %s %s: ' "$cc" "$mode" "$test"
            "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
            "$build/test"
        done
        nm --defined-only "$build/esp8266.o" > "$build/recovery-symbols"
        if grep -Eq '[[:space:]][Tt][[:space:]]esp8266_(software_reset_step|software_port_valid|software_profile_valid|recovery_software_valid)$' "$build/recovery-symbols"; then
            echo "Unexpected software reset symbol" >&2
            exit 1
        fi
    done
    if "$cc" $flags -DESP8266_ENABLE_SOFTWARE_RESET=2 -Isrc -fsyntax-only src/esp8266.c > "$build/invalid-switch" 2>&1; then
        echo "Invalid SOFTWARE_RESET accepted" >&2
        exit 1
    fi
    grep -q 'ESP8266_ENABLE_SOFTWARE_RESET must be 0 or 1' "$build/invalid-switch"
done
# Power-cycle removal retains RESET/EN and software reset (unless disabled separately).
for cc in gcc clang; do
    for mode in power_cycle_off power_cycle_off_auto_no_software; do
        defs='-DESP8266_ENABLE_POWER_CYCLE=0 -DESP8266_ENABLE_TCP_SERVER=1'
        tests='init physical_recovery recovery_execution boot_qualification bootstrap_process software_reset server_executor'
        if [ "$mode" = power_cycle_off ]; then
            tests="$tests recover"
        else
            defs="$defs -DESP8266_ENABLE_SOFTWARE_RESET=0 -DESP8266_ENABLE_AUTO_RECOVERY=1"
        fi
        build_core
        for test in $tests; do
            printf '%s %s %s: ' "$cc" "$mode" "$test"
            "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
            "$build/test"
        done
    done
    if "$cc" $flags -DESP8266_ENABLE_POWER_CYCLE=2 -Isrc -fsyntax-only src/esp8266.c > "$build/invalid-switch" 2>&1; then
        echo "Invalid POWER_CYCLE accepted" >&2
        exit 1
    fi
    grep -q 'ESP8266_ENABLE_POWER_CYCLE must be 0 or 1' "$build/invalid-switch"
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
# Compact profile rules remain opt-in and retain dense profile compatibility.
for cc in gcc clang; do
    defs='-DESP8266_ENABLE_COMPACT_PROFILE_RULES=1 -DESP8266_ENABLE_TCP_SERVER=1 -DESP8266_ENABLE_WIFI_AP=1'
    build_core
    for test in init build_command bootstrap_process software_reset server_plan server_executor submit send profile_match; do
        printf '%s compact_profile %s: ' "$cc" "$test"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
        "$build/test"
    done
    if "$cc" $flags -DESP8266_ENABLE_COMPACT_PROFILE_RULES=2 -Isrc -fsyntax-only src/esp8266.c > "$build/invalid-switch" 2>&1; then
        echo "Invalid COMPACT_PROFILE_RULES accepted" >&2
        exit 1
    fi
    grep -q 'ESP8266_ENABLE_COMPACT_PROFILE_RULES must be 0 or 1' "$build/invalid-switch"
done

# Logging must also work independently of statistics and event notifications.
for cc in gcc clang; do
    defs='-DESP8266_ENABLE_LOGGING=1 -DESP8266_ENABLE_STATISTICS=0 -DESP8266_ENABLE_EVENT_QUEUE=0'
    build_core
    for test in start recover submit cancel terminal get_fault; do
        printf '%s logging_only %s: ' "$cc" "$test"
        "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" "tests/host/test_$test.c" -o "$build/test"
        "$build/test"
    done
done

# Compile the minimal attach/physical-only core with all optional features off.
for cc in gcc clang; do
    defs=$(sed -n 's/^#ifndef ESP8266_ENABLE_\([A-Z0-9_]*\)$/\1/p' src/esp8266_config.h |
        while IFS= read -r feature; do
            case "$feature" in
                PROFILE_ESP_AT_2_3) printf '%s ' "-DESP8266_ENABLE_$feature=1" ;;
                *) printf '%s ' "-DESP8266_ENABLE_$feature=0" ;;
            esac
        done)
    build_core
    printf '%s minimal physical-only init: ' "$cc"
    "$cc" $flags $defs $sanitize -no-pie -Isrc "$build/esp8266.o" "$build/esp8266_parser.o" "$build/esp8266_io.o" "$build/esp8266_response.o" "$build/esp8266_transaction.o" tests/host/test_init.c -o "$build/test"
    "$build/test"
done
