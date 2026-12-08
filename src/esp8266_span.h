/**
 * @file esp8266_span.h
 * @brief Internal defensive check of declared byte-span geometry.
 * @details On flat byte-addressed RAM targets (host, ARM, RISC-V, AVR data
 *     space), uintptr_t represents the address order and byte distances.
 *     The C standard alone does not guarantee that representation.
 *     Valid object extent, lifetime, alignment and disjointness remain
 *     caller preconditions. Never dereference a pointer in this helper.
 */
#ifndef ESP8266_SPAN_H
#define ESP8266_SPAN_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

static inline bool esp8266_span_disjoint(
    const volatile void *a, size_t an, const volatile void *b, size_t bn)
{
    if (!an || !bn) {
        return true;
    }
    if (!a || !b || a == b) {
        return false;
    }
#ifdef UINTPTR_MAX
    const uintptr_t x = (uintptr_t)a;
    const uintptr_t y = (uintptr_t)b;
    /* Check inclusive last-byte representability, without adding an extent. */
    if (an - 1u > UINTPTR_MAX - x || bn - 1u > UINTPTR_MAX - y) {
        return false;
    }
    return x < y ? an <= y - x : bn <= x - y;
#else
    /* No portable constant-time ordering of unrelated object pointers. */
    return true;
#endif
}

#endif /* ESP8266_SPAN_H */
