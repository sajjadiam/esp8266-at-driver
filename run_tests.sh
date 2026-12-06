#!/bin/sh
set -eu
cd "$(dirname "$0")"
build=$(mktemp -d)
trap 'rm -rf "$build"' EXIT HUP INT TERM
flags='-std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wundef -Werror'
minimal='-DESP8266_ENABLE_WIFI=0 -DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0 -DESP8266_ENABLE_PROFILE_ESP_AT_2_3=0'
full=$(sed -n 's/^#ifndef \(ESP8266_ENABLE_[A-Z0-9_]*\)$/-D\1=1/p' src/esp8266_config.h | tr '\n' ' ')
for cc in gcc clang; do
    for mode in default minimal full udp tls; do
        case "$mode" in
            default) defs='' ;;
            minimal) defs=$minimal ;;
            full) defs=$full ;;
            udp) defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_UDP=1' ;;
            tls) defs='-DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_TLS=1' ;;
        esac
        printf '%s %s: ' "$cc" "$mode"
        # Intentional shell splitting for compiler flags.
        "$cc" $flags $defs -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-pie -no-pie -Isrc src/esp8266.c tests/host/test_init.c -o "$build/test"
        "$build/test"
        printf '%s %s deinit: ' "$cc" "$mode"
        "$cc" $flags $defs -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-pie -no-pie -Isrc src/esp8266.c tests/host/test_deinit.c -o "$build/test"
        "$build/test"
    done
done
for target in 'arm-none-eabi -mcpu=cortex-m0plus -mthumb' 'riscv32-none-elf -march=rv32imac' 'avr -mmcu=atmega328p'; do
    for mode in minimal full; do
        if [ "$mode" = minimal ]; then defs=$minimal; else defs=$full; fi
        printf 'Clang %s %s: ' "$target" "$mode"
        clang --target=$target $flags $defs -ffreestanding -fsyntax-only -Isrc src/esp8266.c
        printf 'PASS (syntax only)\n'
    done
done
