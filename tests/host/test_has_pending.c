/** @file test_has_pending.c
 * @brief Owner-context service hint tests; no actual process engine.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned clocks, hints;
static uint32_t tick;
static bool rx_pending;

static uint32_t now(void *context)
{
    (void)context;
    ++clocks;
    return tick;
}

static bool hint(void *context)
{
    (void)context;
    ++hints;
    return rx_pending;
}

static void check(const esp8266_handle_t *handle, bool expected,
                  unsigned clock_count, unsigned hint_count)
{
    unsigned char before[sizeof(*handle)];
    memcpy(before, handle, sizeof(before));
    clocks = hints = 0u;
    assert(esp8266_has_pending(handle) == expected);
    assert(clocks == clock_count && hints == hint_count);
    assert(memcmp(before, handle, sizeof(before)) == 0);
}

int main(void)
{
    esp8266_port_t port = {.required.now_ms = now, .optional.has_rx_work = hint};
    esp8266_handle_t handle = {.port = &port};
    assert(!esp8266_has_pending(NULL));
    check(&handle, false, 0u, 0u);
    handle.state = ESP8266_STATE_READY;
    rx_pending = true;
    check(&handle, false, 0u, 0u);
    port.capabilities = ESP8266_HW_RX_NOTIFICATION;
    check(&handle, true, 0u, 1u);
    rx_pending = false;
    check(&handle, false, 0u, 1u);
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    handle.transaction.state = ESP8266_TRANSACTION_TERMINAL;
    check(&handle, false, 0u, 1u);
    handle.parser.chunk_length = 1u;
    check(&handle, true, 0u, 0u);
    handle.parser.chunk_offset = 1u;
    handle.state = ESP8266_STATE_PROBING;
    check(&handle, true, 0u, 0u);
    handle.state = ESP8266_STATE_RECOVERING;
    check(&handle, true, 0u, 0u);
    handle.state = ESP8266_STATE_READY;
    handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    for (unsigned phase = ESP8266_TRANSACTION_COMMAND_TX;
         phase <= ESP8266_TRANSACTION_CANCELING; ++phase) {
        handle.transaction.state = (esp8266_transaction_state_t)phase;
        const bool immediate = phase == ESP8266_TRANSACTION_COMMAND_TX ||
            phase == ESP8266_TRANSACTION_PAYLOAD_TX || phase == ESP8266_TRANSACTION_CANCELING;
        check(&handle, immediate, 0u, immediate ? 0u : 1u);
        handle.transaction.cancel_requested = true;
        check(&handle, true, 0u, 0u);
        handle.transaction.cancel_requested = false;
    }
    handle.transaction.state = ESP8266_TRANSACTION_WAIT_RESPONSE;
    const uint32_t origins[] = {0u, 1u, UINT32_MAX - 2u, UINT32_MAX};
    for (size_t i = 0u; i < sizeof(origins) / sizeof(origins[0]); ++i) {
        for (unsigned flags = 0u; flags < 8u; ++flags) {
            handle.parser.frame_deadline_valid = (flags & 1u) != 0u;
            handle.transaction.phase_deadline_valid = (flags & 2u) != 0u;
            handle.transaction.overall_deadline_valid = (flags & 4u) != 0u;
            handle.parser.frame_deadline_ms = origins[i] + 2u;
            handle.transaction.phase_deadline_ms = origins[i] + 4u;
            handle.transaction.overall_deadline_ms = origins[i] + 6u;
            for (uint32_t elapsed = 0u; elapsed < 9u; ++elapsed) {
                tick = origins[i] + elapsed;
                const bool due = ((flags & 1u) && elapsed >= 2u) ||
                    ((flags & 2u) && elapsed >= 4u) || ((flags & 4u) && elapsed >= 6u);
                check(&handle, due, flags ? 1u : 0u, due ? 0u : 1u);
            }
        }
    }
    handle.parser.frame_deadline_valid = false;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
    check(&handle, false, 0u, 1u);
#if ESP8266_ENABLE_AUTO_RECOVERY
    handle.auto_recovery_due_valid = true;
    handle.auto_recovery_due_ms = 0u;
    tick = UINT32_MAX;
    check(&handle, false, 0u, 0u);
    tick = 0u;
    check(&handle, false, 0u, 0u);
    handle.terminal.state = ESP8266_MAILBOX_EMPTY;
    handle.transaction.state = ESP8266_TRANSACTION_IDLE;
    tick = UINT32_MAX;
    check(&handle, false, 1u, 0u);
    tick = 0u;
    check(&handle, true, 1u, 0u);
    handle.auto_recovery_due_valid = false;
    handle.terminal.state = ESP8266_MAILBOX_PENDING;
#endif
    handle.state = ESP8266_STATE_FAULT;
    handle.tx_quiescence_required = true;
    handle.fault.latched = true;
    check(&handle, false, 0u, 1u);
    port.optional.has_rx_work = NULL;
    check(&handle, false, 0u, 0u);
    handle.port = NULL;
    check(&handle, false, 0u, 0u);
    puts("PASS: service hint, 288 deadline combinations, immutable handle");
    return 0;
}
