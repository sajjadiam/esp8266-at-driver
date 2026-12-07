/** @file test_next_deadline.c
 * @brief Verify modular scheduler ordering with an independent signed-offset oracle.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static unsigned clocks;
static uint32_t tick;

static uint32_t now(void *context)
{
    (void)context;
    ++clocks;
    return tick;
}

static void check(const esp8266_handle_t *handle, esp8266_status_t expected,
                  uint32_t deadline)
{
    unsigned char before[sizeof(*handle)];
    memcpy(before, handle, sizeof(before));
    uint32_t output = UINT32_C(0x12345678);
    clocks = 0u;
    assert(esp8266_next_deadline(handle, &output) == expected);
    assert(clocks == (expected == ESP8266_OK ? 1u : 0u));
    assert(output == (expected == ESP8266_OK ? deadline : UINT32_C(0x12345678)));
    assert(memcmp(before, handle, sizeof(before)) == 0);
}

/* Independent signed offsets from the sampled clock; not pairwise modular ordering. */
static void assign(esp8266_handle_t *handle, unsigned mask, const int32_t *offset)
{
    handle->start_phase = (mask & 1u) ? ESP8266_START_QUEUED : ESP8266_START_FINISHED;
    handle->start_deadline_ms = tick + (uint32_t)offset[0];
    handle->recovery.deadline_valid = (mask & 2u) != 0u;
    handle->recovery.deadline_ms = tick + (uint32_t)offset[1];
    handle->parser.frame_deadline_valid = (mask & 4u) != 0u;
    handle->parser.frame_deadline_ms = tick + (uint32_t)offset[2];
    handle->transaction.phase_deadline_valid = (mask & 8u) != 0u;
    handle->transaction.phase_deadline_ms = tick + (uint32_t)offset[3];
    handle->transaction.overall_deadline_valid = (mask & 16u) != 0u;
    handle->transaction.overall_deadline_ms = tick + (uint32_t)offset[4];
#if ESP8266_ENABLE_AUTO_RECOVERY
    handle->auto_recovery_due_valid = (mask & 32u) != 0u;
    handle->auto_recovery_due_ms = tick + (uint32_t)offset[5];
#endif
}

/* Independently check all physical phases, both admission owners and clock wrap. */
static void test_physical_deadlines(const esp8266_port_t *port)
{
    const esp8266_physical_phase_t phases[] = {
        ESP8266_PHYSICAL_IDLE, ESP8266_PHYSICAL_ARM_HOLD,
        ESP8266_PHYSICAL_HOLD, ESP8266_PHYSICAL_RETIRE_RX,
        ESP8266_PHYSICAL_RELEASE, ESP8266_PHYSICAL_ARM_SETTLE,
        ESP8266_PHYSICAL_SETTLE, ESP8266_PHYSICAL_DONE,
        ESP8266_PHYSICAL_CONTROL_UNKNOWN
    };
    const uint32_t origins[] = {0u, 1u, UINT32_MAX - 2u, UINT32_MAX};
    const int32_t offsets[] = {-9, -1, 0, 1, 9};
    unsigned int cases = 0u;
    for (size_t t = 0u; t < sizeof(origins) / sizeof(origins[0]); ++t) {
        tick = origins[t];
        for (size_t p = 0u; p < sizeof(phases) / sizeof(phases[0]); ++p) {
            for (unsigned int owner = 0u; owner < 2u; ++owner) {
                for (size_t a = 0u; a < sizeof(offsets) / sizeof(offsets[0]); ++a) {
                    for (size_t g = 0u; g < sizeof(offsets) / sizeof(offsets[0]); ++g) {
                        esp8266_handle_t h = {
                            .port = port, .state = ESP8266_STATE_RECOVERING
                        };
                        const uint32_t admission = tick + (uint32_t)offsets[a];
                        h.start_phase = owner ? ESP8266_START_ACTIVE : ESP8266_START_FINISHED;
                        h.start_deadline_ms = admission;
                        h.recovery.deadline_valid = owner == 0u;
                        h.recovery.deadline_ms = admission;
                        h.recovery.physical_phase = phases[p];
                        h.recovery.physical_deadline_ms = tick + (uint32_t)offsets[g];
                        const bool guard = phases[p] == ESP8266_PHYSICAL_HOLD ||
                            phases[p] == ESP8266_PHYSICAL_SETTLE;
                        const int32_t earliest = guard && offsets[g] < offsets[a] ?
                            offsets[g] : offsets[a];
                        check(&h, ESP8266_OK, tick + (uint32_t)earliest);
                        ++cases;
                        /* A retained physical phase after containment is not armed. */
                        h.state = ESP8266_STATE_FAULT;
                        h.start_phase = ESP8266_START_FINISHED;
                        h.recovery.deadline_valid = false;
                        check(&h, ESP8266_ERROR_NO_DATA, 0u);
                        ++cases;
                    }
                }
            }
        }
    }
    printf("PASS: %u physical deadline/containment combinations\n", cases);
}

/* Exercise the complete deadline array, including optional retry storage. */
static void test_physical_deadline_capacity(const esp8266_port_t *port)
{
    esp8266_handle_t h = {.port = port, .state = ESP8266_STATE_RECOVERING};
    const int32_t offsets[] = {9, 8, 7, 6, 5, 4};
    tick = UINT32_MAX - 2u;
    assign(&h, 63u, offsets);
    h.terminal.state = ESP8266_MAILBOX_RESERVED;
    h.recovery.physical_phase = ESP8266_PHYSICAL_HOLD;
    h.recovery.physical_deadline_ms = tick - 1u;
    check(&h, ESP8266_OK, tick - 1u);
}

int main(void)
{
    esp8266_port_t port = {.required.now_ms = now};
    esp8266_handle_t handle = {.port = &port};
    uint32_t output = 7u;
    assert(esp8266_next_deadline(NULL, &output) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_next_deadline(&handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(output == 7u);
    check(&handle, ESP8266_ERROR_NOT_INITIALIZED, 0u);
    handle.state = ESP8266_STATE_READY;
    handle.port = NULL;
    check(&handle, ESP8266_ERROR_INVALID_STATE, 0u);
    handle.port = &port;
    port.required.now_ms = NULL;
    check(&handle, ESP8266_ERROR_INVALID_STATE, 0u);
    port.required.now_ms = now;
    const uint32_t origins[] = {0u, 1u, UINT32_MAX - 2u, UINT32_MAX};
    const int32_t values[] = {-INT32_MAX, -9, -1, 0, 1, 9, INT32_MAX};
    const unsigned sources = 5u + ESP8266_ENABLE_AUTO_RECOVERY;
    unsigned combinations = 0u;
    for (size_t t = 0u; t < sizeof(origins) / sizeof(origins[0]); ++t) {
        tick = origins[t];
        for (unsigned m = 0u; m < (1u << sources); ++m) {
            for (unsigned p = 0u; p < 7u; ++p) {
                for (unsigned mailbox = 0u; mailbox < 3u; ++mailbox) {
                    int32_t offsets[6];
                    for (unsigned j = 0u; j < 6u; ++j) {
                        offsets[j] = values[(p + j) % 7u];
                    }
                    assign(&handle, m, offsets);
                    handle.terminal.state = (esp8266_mailbox_state_t)mailbox;
                    if (p & 1u && (m & 1u)) {
                        handle.start_phase = ESP8266_START_ACTIVE;
                    }
                    unsigned valid = mailbox == ESP8266_MAILBOX_RESERVED ? m : m & ~24u;
                    if (mailbox != ESP8266_MAILBOX_EMPTY) {
                        valid &= ~32u;
                    }
                    int32_t earliest = INT32_MAX;
                    for (unsigned j = 0u; j < sources; ++j) {
                        if ((valid & (1u << j)) && offsets[j] < earliest) {
                            earliest = offsets[j];
                        }
                    }
                    check(&handle, valid ? ESP8266_OK : ESP8266_ERROR_NO_DATA,
                          tick + (uint32_t)earliest);
                    ++combinations;
                }
            }
        }
    }
    /* A valid zero deadline and stale transaction/attach deadlines. */
    handle = (esp8266_handle_t){.port = &port, .state = ESP8266_STATE_FAULT};
    tick = UINT32_MAX;
    handle.recovery.deadline_valid = true;
    check(&handle, ESP8266_OK, 0u);
    handle.recovery.deadline_valid = false;
    handle.transaction.phase_deadline_valid = true;
    handle.start_phase = ESP8266_START_FINISHED;
    check(&handle, ESP8266_ERROR_NO_DATA, 0u);
    test_physical_deadlines(&port);
    test_physical_deadline_capacity(&port);
    printf("PASS: %u scheduler combinations, immutable handle\n", combinations);
    return 0;
}
