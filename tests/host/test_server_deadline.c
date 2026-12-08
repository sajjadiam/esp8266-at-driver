/** @file test_server_deadline.c
 * @brief Native tests of non-renewable parent timing and ID preflight.
 */
#include "esp8266_server_deadline.h"
#include <assert.h>
#include <stdio.h>

static uint32_t sample(uint32_t *state)
{
    *state ^= *state << 13u;
    *state ^= *state >> 17u;
    *state ^= *state << 5u;
    return *state;
}

int main(void)
{
    const uint32_t max = (uint32_t)INT32_MAX;
    assert(!esp8266_server_ids_available(0u, 4u));
    assert(!esp8266_server_ids_available(1u, 0u));
    assert(esp8266_server_ids_available(UINT32_MAX - 3u, 4u));
    assert(!esp8266_server_ids_available(UINT32_MAX - 2u, 4u));
    assert(!esp8266_server_parent_first_child(0u, 4u));
    assert(!esp8266_server_parent_first_child(1u, 0u));
    assert(esp8266_server_parent_first_child(1u, 4u) == 2u);
    assert(esp8266_server_parent_first_child(UINT32_MAX - 4u, 4u) == UINT32_MAX - 3u);
    assert(!esp8266_server_parent_first_child(UINT32_MAX - 3u, 4u));
    assert(esp8266_server_parent_first_child(UINT32_MAX - 1u, 1u) == UINT32_MAX);
    assert(!esp8266_server_parent_first_child(UINT32_MAX, 1u));
    assert(!esp8266_server_interval_valid(0u));
    assert(!esp8266_server_interval_valid(max + 1u));
    assert(esp8266_server_child_budget_ms(UINT32_MAX - 20u, 100u, 78u, 40u) == 1u);
    assert(esp8266_server_child_budget_ms(UINT32_MAX - 20u, 100u, 79u, 40u) == 0u);
    uint32_t seed = UINT32_C(8266);
    for (uint32_t i = 0u; i < 100000u; ++i) {
        const uint32_t start = sample(&seed);
        const uint32_t interval = 1u + sample(&seed) % max;
        const uint32_t elapsed = sample(&seed);
        const uint32_t child = 1u + sample(&seed) % max;
        const uint64_t deadline = (uint64_t)start + interval;
        const uint64_t absolute_now = (uint64_t)start + elapsed;
        const uint32_t now = (uint32_t)absolute_now;
        const uint32_t remaining = absolute_now < deadline ?
            (uint32_t)(deadline - absolute_now) : 0u;
        const uint32_t expected = remaining < child ? remaining : child;
        assert(esp8266_server_remaining_ms(start, interval, now) == remaining);
        assert(esp8266_server_child_budget_ms(start, interval, now, child) == expected);
        const uint32_t next = sample(&seed);
        const uint32_t count = sample(&seed);
        const bool available = next && count &&
            (uint64_t)next + count - 1u <= UINT32_MAX;
        assert(esp8266_server_ids_available(next, count) == available);
        const bool parent_available = next && count &&
            (uint64_t)next + count <= UINT32_MAX;
        assert(esp8266_server_parent_first_child(next, count) ==
            (parent_available ? next + 1u : 0u));
    }
    puts("PASS (server deadline and ID preflight, 100000 property iterations)");
    return 0;
}
