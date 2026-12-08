#!/bin/sh
set -eu
cd "$(dirname "$0")"
export LC_ALL=C
b=$(mktemp -d)
trap 'rm -rf "$b"' EXIT
minimal='-DESP8266_ENABLE_WIFI=0 -DESP8266_ENABLE_TCP=0 -DESP8266_ENABLE_CUSTOM_AT=0 -DESP8266_ENABLE_DEFAULT_COMMAND_TABLE=0 -DESP8266_ENABLE_PROFILE_ESP_AT_2_3=0'
full=$(sed -n 's/^#ifndef \(ESP8266_ENABLE_[A-Z0-9_]*\)$/-D\1=1/p' src/esp8266_config.h | tr '\n' ' ')
for cc in gcc clang; do
    for mode in minimal default full; do
        case "$mode" in
            minimal) defs=$minimal ;;
            default) defs='' ;;
            full) defs=$full ;;
        esac
        : > "$b/symbols"
        for source in src/esp8266.c src/esp8266_parser.c src/esp8266_io.c src/esp8266_response.c src/esp8266_transaction.c ports/esp8266_buffered_port.c ports/esp8266_irq_port.c ports/esp8266_dma_port.c ports/esp8266_recovery_port.c; do
            "$cc" -std=c11 -Os -ffreestanding $defs -Isrc -Iports -c "$source" -o "$b/object.o"
            nm --format=posix --undefined-only "$b/object.o" > "$b/nm"
            awk '{print $1}' "$b/nm" >> "$b/symbols"
        done
        sort -u "$b/symbols" > "$b/unique"
        printf '%s %s external references:\n' "$cc" "$mode"
        cat "$b/unique"
        if grep -E '^(malloc|calloc|realloc|reallocarray|free|aligned_alloc|posix_memalign|strdup|strndup|sleep|usleep|nanosleep|clock_nanosleep|pthread_mutex_lock|sem_wait|system|popen|execve|printf|fprintf|sprintf|snprintf|gets)$' "$b/unique"; then
            echo "Forbidden direct dependency" >&2
            exit 1
        fi
    done
done
