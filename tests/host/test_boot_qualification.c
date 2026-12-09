/** @file test_boot_qualification.c
 * @brief T08C1 physical boot boundary; no AT transmission or session commit.
 */
#include "esp8266_recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    esp8266_time_t now;
    unsigned int boot_calls;
    unsigned int clock_calls;
    esp8266_io_status_t result;
    bool ready;
    bool command_mode;
    bool boundary;
} fixture_t;

static const esp8266_recovery_method_t methods[] = {
    ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_POWER_CYCLE
};

static esp8266_io_status_t qualify(void *context)
{
    fixture_t *f = context;
    ++f->boot_calls;
    if (f->result != ESP8266_IO_OK) {
        return f->result;
    }
    return f->ready && f->command_mode && f->boundary ? ESP8266_IO_OK : ESP8266_IO_BUSY;
}

static uint32_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clock_calls;
    return f->now;
}

static void setup(fixture_t *f, size_t method, bool start, esp8266_time_t now)
{
    *f = (fixture_t){0};
    f->port.context = f;
    f->port.required.now_ms = clock_now;
    f->port.optional.qualify_boot = qualify;
    f->port.capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE | ESP8266_HW_POWER |
        ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_RETIREMENT | ESP8266_HW_BOOT_QUALIFICATION;
    f->port.timing = (esp8266_port_timing_t){1u, 2u, 3u, 4u};
    esp8266_handle_t *h = &f->handle;
    h->port = &f->port;
    h->state = ESP8266_STATE_RECOVERING;
    h->parser.state = ESP8266_PARSER_LOST;
    h->session_id = 9u;
    h->fault = (esp8266_fault_info_t){.latched = true, .valid = true,
        .status = ESP8266_ERROR_DATA_LOSS, .session_id = 9u, .timestamp_ms = 1u};
    h->config.recovery.methods = methods;
    h->config.recovery.method_count = sizeof(methods) / sizeof(methods[0]);
    h->config.timeouts.boot_ms = 10u;
    h->recovery.method_index = method;
    h->recovery.physical_phase = ESP8266_PHYSICAL_DONE;
    h->recovery.deadline_ms = (esp8266_time_t)(now + 30u);
    h->recovery.deadline_valid = !start;
    h->start_phase = start ? ESP8266_START_ACTIVE : ESP8266_START_FINISHED;
    h->start_deadline_ms = h->recovery.deadline_ms;
    f->now = now;
}

static esp8266_status_t step(fixture_t *f, esp8266_time_t now)
{
    const unsigned int calls = f->boot_calls;
    const unsigned int clocks = f->clock_calls;
    const esp8266_status_t status = esp8266_recovery_boot_step(&f->handle, now);
    assert(f->boot_calls - calls <= 1u && f->clock_calls == clocks);
    assert(f->handle.state == ESP8266_STATE_RECOVERING);
    assert(!f->handle.synchronized && f->handle.session_id == 9u);
    assert(f->handle.fault.latched && f->handle.fault.status == ESP8266_ERROR_DATA_LOSS);
    assert(f->handle.terminal.state == ESP8266_MAILBOX_EMPTY);
    return status;
}

static void test_sequences(void)
{
    for (size_t method = 0u; method < (ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u); ++method) {
        for (unsigned int owner = 0u; owner < 2u; ++owner) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                fixture_t f;
                const esp8266_time_t now = wrap ? UINT32_MAX - 3u : 7u;
                setup(&f, method, owner != 0u, now);
                assert(step(&f, now) == ESP8266_PENDING && f.boot_calls == 0u);
                assert(f.handle.recovery.boot_phase == ESP8266_BOOT_WAIT);
                const esp8266_time_t deadline = (esp8266_time_t)(now + 10u);
                assert(f.handle.recovery.physical_deadline_ms == deadline);
                esp8266_time_t next = 0u;
                assert(esp8266_next_deadline(&f.handle, &next) == ESP8266_OK);
                assert(next == deadline && f.clock_calls == 1u);
                /* Ready is not mode evidence; even mode is not RX boundary evidence. */
                for (unsigned int flags = 0u; flags < 8u; ++flags) {
                    f.ready = (flags & 1u) != 0u;
                    f.command_mode = (flags & 2u) != 0u;
                    f.boundary = (flags & 4u) != 0u;
                    if (flags != 7u) {
                        assert(step(&f, (esp8266_time_t)(now + 9u)) == ESP8266_ERROR_BUSY);
                        assert(f.handle.parser.state == ESP8266_PARSER_LOST);
                        assert(f.handle.recovery.boot_phase == ESP8266_BOOT_WAIT);
                        assert(f.handle.recovery.physical_deadline_ms == deadline);
                    } else {
                        assert(step(&f, (esp8266_time_t)(now + 9u)) == ESP8266_OK);
                    }
                }
                assert(f.boot_calls == 8u && f.handle.recovery.boot_phase == ESP8266_BOOT_QUALIFIED);
                assert(f.handle.parser.state == ESP8266_PARSER_TEXT);
                assert(f.handle.parser.line_length == 0u && !f.handle.parser.cr_pending);
                assert(!f.handle.parser.chunk_length && !f.handle.parser.frame_deadline_valid);
                assert(esp8266_next_deadline(&f.handle, &next) == ESP8266_OK);
                assert(next == (esp8266_time_t)(now + 30u));
                assert(step(&f, (esp8266_time_t)(now + 9u)) == ESP8266_ERROR_INVALID_STATE);
                assert(f.boot_calls == 8u);
            }
        }
    }
}

static void test_guards(void)
{
    fixture_t f;
    assert(esp8266_recovery_boot_step(NULL, 0u) == ESP8266_ERROR_INVALID_ARG);

    setup(&f, 0u, false, 0u);
    f.handle.recovery.physical_phase = ESP8266_PHYSICAL_RELEASE;
    assert(step(&f, 0u) == ESP8266_ERROR_INVALID_STATE && f.boot_calls == 0u);
    setup(&f, 0u, false, 0u);
    f.handle.tx_quiescence_required = true;
    assert(step(&f, 0u) == ESP8266_ERROR_INVALID_STATE && f.boot_calls == 0u);
    setup(&f, 0u, false, 0u);
    f.port.capabilities &= ~ESP8266_HW_BOOT_QUALIFICATION;
    assert(step(&f, 0u) == ESP8266_ERROR_UNSUPPORTED && f.boot_calls == 0u);
    setup(&f, 0u, false, 0u);
    f.port.optional.qualify_boot = NULL;
    assert(step(&f, 0u) == ESP8266_ERROR_PORT && f.boot_calls == 0u);
    setup(&f, 0u, false, 0u);
    f.handle.config.timeouts.boot_ms = 0u;
    assert(step(&f, 0u) == ESP8266_ERROR_INVALID_CONFIG && f.boot_calls == 0u);
    setup(&f, 0u, false, 0u);
    assert(step(&f, 30u) == ESP8266_ERROR_TIMEOUT && f.boot_calls == 0u);

    if (!ESP8266_ENABLE_POWER_CYCLE) {
        setup(&f, 2u, false, 0u);
        assert(step(&f, 0u) == ESP8266_ERROR_UNSUPPORTED && !f.boot_calls);
    }
    setup(&f, 0u, false, UINT32_MAX - 3u);
    assert(step(&f, UINT32_MAX - 3u) == ESP8266_PENDING);
    assert(step(&f, 5u) == ESP8266_ERROR_BUSY);
    assert(step(&f, 6u) == ESP8266_ERROR_TIMEOUT && f.boot_calls == 1u);
    assert(f.handle.recovery.boot_phase == ESP8266_BOOT_FAILED);
    assert(step(&f, 7u) == ESP8266_ERROR_INVALID_STATE && f.boot_calls == 1u);

    setup(&f, 0u, true, 0u);
    assert(step(&f, 25u) == ESP8266_PENDING);
    assert(step(&f, 30u) == ESP8266_ERROR_TIMEOUT && f.boot_calls == 0u);
    assert(f.handle.start_deadline_ms == 30u);

    setup(&f, 0u, false, 0u);
    assert(step(&f, 0u) == ESP8266_PENDING);
    f.result = ESP8266_IO_ERROR;
    assert(step(&f, 1u) == ESP8266_ERROR_PORT && f.boot_calls == 1u);
    assert(f.handle.recovery.boot_phase == ESP8266_BOOT_FAILED);
    assert(f.handle.parser.state == ESP8266_PARSER_LOST);
    assert(step(&f, 2u) == ESP8266_ERROR_INVALID_STATE && f.boot_calls == 1u);

    setup(&f, 0u, false, 0u);
    assert(step(&f, 0u) == ESP8266_PENDING);
    const esp8266_fault_observation_t fault = {
        0u, ESP8266_ERROR_PORT, ESP8266_ERROR_SOURCE_RECOVERY
    };
    assert(esp8266_fault_latch(&f.handle, &fault, 1u) == ESP8266_OK);
    esp8266_time_t next = 0u;
    assert(esp8266_next_deadline(&f.handle, &next) == ESP8266_ERROR_NO_DATA);
    assert(f.clock_calls == 0u && f.boot_calls == 0u);
    assert(f.handle.fault.status == ESP8266_ERROR_DATA_LOSS);
}

int main(void)
{
    test_sequences();
    test_guards();
    puts("PASS T08C1: configured boot sequences, evidence combinations and guards");
    return 0;
}
