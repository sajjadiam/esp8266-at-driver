#!/bin/sh
set -eu
cd "$(dirname "$0")"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
flags='-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wundef -Werror'
minimal='-DESP8266_ENABLE_WIFI=0 -DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0 -DESP8266_ENABLE_PROFILE_ESP_AT_2_3=0'
full=$(sed -n 's/^#ifndef \(ESP8266_ENABLE_[A-Z0-9_]*\)$/-D\1=1/p' src/esp8266_config.h | tr '\n' ' ')
for cc in gcc clang; do
    for mode in default minimal full; do
        case "$mode" in
            default) defs='' ;;
            minimal) defs=$minimal ;;
            full) defs=$full ;;
        esac
        for test in physical_recovery recovery_execution init start recover next_deadline; do
            printf '%s %s %s: ' "$cc" "$mode" "$test"
            "$cc" $flags $defs -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-pie -no-pie -Isrc src/esp8266.c src/esp8266_parser.c src/esp8266_io.c src/esp8266_response.c src/esp8266_transaction.c "tests/host/test_$test.c" -o "$build/test"
            "$build/test"
        done
    done
    cmake -S . -B "$build/$cc" -DCMAKE_C_COMPILER="$cc" -DBUILD_TESTING=ON
    cmake --build "$build/$cc" --parallel 2
    ctest --test-dir "$build/$cc" --output-on-failure
 done
