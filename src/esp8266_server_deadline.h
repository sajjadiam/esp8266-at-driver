/** @file esp8266_server_deadline.h
 * @brief Internal arithmetic for a non-renewable TCP server operation deadline.
 * @details No clock reads, I/O, allocation, or changes to the transaction allocator.
 */
#ifndef ESP8266_SERVER_DEADLINE_H
#define ESP8266_SERVER_DEADLINE_H

#include <stdbool.h>
#include <stdint.h>

static inline bool esp8266_server_ids_available(uint32_t next_id, uint32_t count)
{
    return next_id != 0u && count != 0u && count - 1u <= UINT32_MAX - next_id;
}

/* Preflight the parent ID plus every required child. Consume the parent
 * only after all fallible admission checks have succeeded. */
static inline uint32_t esp8266_server_parent_first_child(uint32_t next_id, uint32_t child_count)
{
    if (!next_id || !child_count || child_count > UINT32_MAX - next_id) {
        return 0u;
    }
    return next_id + 1u;
}

static inline bool esp8266_server_interval_valid(uint32_t interval_ms)
{
    return interval_ms != 0u && interval_ms <= (uint32_t)INT32_MAX;
}

/* Requires monotonic modulo-2^32 time and the existing half-range service contract. */
static inline uint32_t esp8266_server_remaining_ms(
    uint32_t started, uint32_t interval_ms, uint32_t now)
{
    if (!esp8266_server_interval_valid(interval_ms)) {
        return 0u;
    }
    const uint32_t elapsed = now - started;
    return elapsed < interval_ms ? interval_ms - elapsed : 0u;
}

/* Zero forbids admission; resolve inherited defaults before calling. */
static inline uint32_t esp8266_server_child_budget_ms(
    uint32_t started, uint32_t interval_ms, uint32_t now, uint32_t child_ms)
{
    if (!esp8266_server_interval_valid(child_ms)) {
        return 0u;
    }
    const uint32_t remaining = esp8266_server_remaining_ms(started, interval_ms, now);
    return remaining < child_ms ? remaining : child_ms;
}

#endif /* ESP8266_SERVER_DEADLINE_H */
