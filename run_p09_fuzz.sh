#!/bin/sh
set -eu
cd "$(dirname "$0")"
b=$(mktemp -d)
trap 'rm -rf "$b"' EXIT
cp -R tests/fuzz/corpus "$b/corpus"
clang -std=c11 -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Wundef -Werror \
    -g -O1 -fsanitize=fuzzer,address,undefined -fno-sanitize-recover=all \
    -Isrc src/esp8266_parser.c tests/fuzz/fuzz_parser.c -o "$b/fuzz"
"$b/fuzz" -seed=8266 -runs="${1:-100000}" -max_len=1024 -timeout=10 "$b/corpus"
