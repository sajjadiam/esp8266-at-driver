/** @file test_physical_recovery.c
 * @brief T08B physical control, RX retirement and timing invariants.
 */
#include "esp8266_recovery.h"
#include <assert.h>
#include <stdio.h>

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    esp8266_io_status_t control_status;
    esp8266_io_status_t rx_status;
    size_t method;
    unsigned int control_calls;
    unsigned int retire_calls;
    bool inactive;
    bool retired;
} fixture_t;

static const esp8266_recovery_method_t methods[] = {
    ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_POWER_CYCLE
};

static esp8266_io_status_t control(fixture_t *f, size_t method, bool value)
{
    assert(method == f->method);
    ++f->control_calls;
    if (f->control_status != ESP8266_IO_OK) {
        return f->control_status;
    }
    const bool inactive = method == 0u ? value : !value;
    assert(inactive != f->inactive);
    if (!inactive) {
        assert(f->retired);
    }
    f->inactive = inactive;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t reset(void *context, bool value)
{
    return control(context, 0u, value);
}

static esp8266_io_status_t enable(void *context, bool value)
{
    return control(context, 1u, value);
}

static esp8266_io_status_t power(void *context, bool value)
{
    return control(context, 2u, value);
}

static esp8266_io_status_t retire(void *context)
{
    fixture_t *f = context;
    assert(f->inactive);
    ++f->retire_calls;
    if (f->rx_status == ESP8266_IO_OK) {
        f->retired = true;
    }
    return f->rx_status;
}

static void setup(fixture_t *f, size_t method, bool start, esp8266_time_t now)
{
    *f = (fixture_t){0};
    f->method = method;
    f->port.context = f;
    f->port.capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE |
        ESP8266_HW_POWER | ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_RETIREMENT |
        ESP8266_HW_BOOT_QUALIFICATION;
    f->port.optional.set_reset_asserted = reset;
    f->port.optional.set_enabled = enable;
    f->port.optional.set_powered = power;
    f->port.optional.retire_rx = retire;
    f->port.optional.qualify_boot = retire; /* Must never be invoked in physical step. */
    f->port.timing = (esp8266_port_timing_t){3u, 4u, 5u, 7u};
    esp8266_handle_t *h = &f->handle;
    h->port = &f->port;
    h->state = ESP8266_STATE_RECOVERING;
    h->session_id = 9u;
    h->fault.latched = true;
    h->fault.status = ESP8266_ERROR_DATA_LOSS;
    h->parser.state = ESP8266_PARSER_LOST;
    h->parser.line_length = 4u;
    h->parser.chunk_length = 6u;
    h->parser.frame_deadline_valid = true;
    h->config.recovery.methods = methods;
    h->config.recovery.method_count = sizeof(methods) / sizeof(methods[0]);
    h->recovery.method_index = method;
    h->recovery.deadline_ms = (esp8266_time_t)(now + 100u);
    h->recovery.deadline_valid = !start;
    h->start_phase = start ? ESP8266_START_QUEUED : ESP8266_START_FINISHED;
    h->start_deadline_ms = h->recovery.deadline_ms;
}

/* Every call checks bounded backend work and the invariant that no session is committed. */
static esp8266_status_t step(fixture_t *f, esp8266_time_t now)
{
    const unsigned int before = f->control_calls + f->retire_calls;
    const esp8266_status_t s = esp8266_recovery_physical_step(&f->handle, now);
    assert(f->control_calls + f->retire_calls - before <= 1u);
    assert(f->handle.state == ESP8266_STATE_RECOVERING);
    assert(!f->handle.synchronized && f->handle.session_id == 9u);
    assert(f->handle.fault.latched && f->handle.fault.status == ESP8266_ERROR_DATA_LOSS);
    return s;
}

static void hold_complete(fixture_t *f, esp8266_time_t now)
{
    const uint32_t hold = (uint32_t)(3u + f->method);
    assert(step(f, now) == ESP8266_PENDING);
    assert(f->inactive && f->control_calls == 1u);
    assert(f->handle.recovery.physical_phase == ESP8266_PHYSICAL_ARM_HOLD);
    /* Simulate a callback that took 11 ms; hold starts at post-control observation. */
    now = (esp8266_time_t)(now + 11u);
    assert(step(f, now) == ESP8266_PENDING);
    assert(f->handle.recovery.physical_deadline_ms == (esp8266_time_t)(now + hold));
    assert(step(f, (esp8266_time_t)(now + hold - 1u)) == ESP8266_PENDING);
    assert(f->handle.recovery.physical_phase == ESP8266_PHYSICAL_HOLD);
    assert(step(f, (esp8266_time_t)(now + hold)) == ESP8266_PENDING);
    assert(f->handle.recovery.physical_phase == ESP8266_PHYSICAL_RETIRE_RX);
    assert(f->retire_calls == 0u);
}

static void test_sequences(void)
{
    for (size_t method = 0u; method < (ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u); ++method) {
        for (unsigned int owner = 0u; owner < 2u; ++owner) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                fixture_t f;
                const esp8266_time_t now = wrap ? UINT32_MAX - 8u : 7u;
                setup(&f, method, owner != 0u, now);
                hold_complete(&f, now);
                const esp8266_time_t t = (esp8266_time_t)(now + 20u);
                f.rx_status = ESP8266_IO_BUSY;
                assert(step(&f, t) == ESP8266_ERROR_BUSY && f.inactive);
                assert(f.handle.parser.line_length == 4u && !f.retired);
                f.rx_status = ESP8266_IO_OK;
                assert(step(&f, t) == ESP8266_PENDING && f.retired);
                assert(f.handle.parser.state == ESP8266_PARSER_LOST);
                assert(f.handle.parser.line_length == 0u && f.handle.parser.chunk_length == 0u);
                assert(!f.handle.parser.frame_deadline_valid);
                f.control_status = ESP8266_IO_BUSY;
                assert(step(&f, t) == ESP8266_ERROR_BUSY && f.inactive);
                f.control_status = ESP8266_IO_OK;
                assert(step(&f, t) == ESP8266_PENDING && !f.inactive);
                if (method == 2u) {
                    assert(f.handle.recovery.physical_phase == ESP8266_PHYSICAL_ARM_SETTLE);
                    assert(step(&f, (esp8266_time_t)(t + 4u)) == ESP8266_PENDING);
                    assert(f.handle.recovery.physical_deadline_ms == (esp8266_time_t)(t + 11u));
                    assert(step(&f, (esp8266_time_t)(t + 10u)) == ESP8266_PENDING);
                    assert(step(&f, (esp8266_time_t)(t + 11u)) == ESP8266_OK);
                }
                assert(f.handle.recovery.physical_phase == ESP8266_PHYSICAL_DONE);
                assert(step(&f, (esp8266_time_t)(t + 12u)) == ESP8266_OK);
                assert(f.control_calls == 3u && f.retire_calls == 2u);
                assert(f.handle.recovery.attempt == 1u);
                assert(f.handle.recovery.deadline_ms == (esp8266_time_t)(now + 100u));
            }
        }
    }
}

static void test_guards(void)
{
    fixture_t f;
    setup(&f, 0u, false, 0u);
    f.handle.tx_quiescence_required = true;
    assert(step(&f, 0u) == ESP8266_ERROR_BUSY && !f.control_calls);
    setup(&f, 0u, false, 0u);
    assert(step(&f, 100u) == ESP8266_ERROR_TIMEOUT && !f.control_calls);
    setup(&f, 0u, false, 0u);
    f.control_status = ESP8266_IO_BUSY;
    assert(step(&f, 0u) == ESP8266_ERROR_BUSY && !f.inactive);
    assert(f.handle.recovery.physical_phase == ESP8266_PHYSICAL_IDLE && !f.handle.recovery.attempt);
    f.control_status = ESP8266_IO_ERROR;
    assert(step(&f, 1u) == ESP8266_ERROR_PORT);
    assert(f.handle.recovery.physical_phase == ESP8266_PHYSICAL_CONTROL_UNKNOWN);
    assert(f.handle.recovery.attempt == 1u);
    assert(step(&f, 2u) == ESP8266_ERROR_INVALID_STATE && f.control_calls == 2u);
    setup(&f, 0u, false, 0u);
    hold_complete(&f, 0u);
    f.rx_status = ESP8266_IO_ERROR;
    assert(step(&f, 20u) == ESP8266_ERROR_PORT && f.inactive && !f.retired);
    assert(f.control_calls == 1u && f.handle.recovery.physical_phase == ESP8266_PHYSICAL_RETIRE_RX);
    setup(&f, 0u, true, UINT32_MAX - 8u);
    hold_complete(&f, UINT32_MAX - 8u);
    assert(step(&f, 91u) == ESP8266_ERROR_TIMEOUT && f.inactive && !f.retire_calls);
    setup(&f, 0u, false, 0u);
    hold_complete(&f, 0u);
    assert(step(&f, 20u) == ESP8266_PENDING && f.retired);
    f.control_status = ESP8266_IO_ERROR;
    assert(step(&f, 21u) == ESP8266_ERROR_PORT);
    assert(f.handle.recovery.physical_phase == ESP8266_PHYSICAL_CONTROL_UNKNOWN);
    setup(&f, 0u, false, 0u);
    f.port.capabilities &= ~ESP8266_HW_RX_RETIREMENT;
    assert(step(&f, 0u) == ESP8266_ERROR_UNSUPPORTED && !f.control_calls);
    setup(&f, 0u, false, 0u);
    f.port.optional.retire_rx = NULL;
    assert(step(&f, 0u) == ESP8266_ERROR_PORT && !f.control_calls);
    setup(&f, 0u, false, 0u);
    f.port.optional.set_reset_asserted = NULL;
    assert(step(&f, 0u) == ESP8266_ERROR_PORT && !f.control_calls);
    if (!ESP8266_ENABLE_POWER_CYCLE) {
        setup(&f, 2u, false, 0u);
        assert(step(&f, 0u) == ESP8266_ERROR_UNSUPPORTED);
        assert(!f.control_calls && !f.retire_calls);
        setup(&f, 0u, false, 0u);
        f.handle.recovery.physical_phase = ESP8266_PHYSICAL_ARM_SETTLE;
        assert(step(&f, 0u) == ESP8266_ERROR_INVALID_STATE && !f.control_calls);
        f.handle.recovery.physical_phase = ESP8266_PHYSICAL_SETTLE;
        assert(step(&f, 0u) == ESP8266_ERROR_INVALID_STATE && !f.control_calls);
    }
    assert(esp8266_recovery_physical_step(NULL, 0u) == ESP8266_ERROR_INVALID_ARG);
}

int main(void)
{
    test_sequences();
    test_guards();
    puts("T08B physical step PASS (configured methods and guard scenarios)");
    return 0;
}
