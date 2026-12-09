/** @file test_recovery_execution.c
 * @brief T08A fault containment and old TX retirement; no reset simulation.
 */
#include "esp8266_recovery.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    esp8266_io_status_t abort_status;
    esp8266_io_status_t idle_status;
    unsigned int abort_calls;
    unsigned int idle_calls;
} fixture_t;

static const esp8266_recovery_method_t methods[] = {
    ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_ENABLE,
    ESP8266_RECOVERY_POWER_CYCLE, ESP8266_RECOVERY_SOFTWARE
};

static esp8266_io_status_t test_abort(void *context)
{
    fixture_t *f = context;
    ++f->abort_calls;
    return f->abort_status;
}

static esp8266_io_status_t test_idle(void *context)
{
    fixture_t *f = context;
    ++f->idle_calls;
    return f->idle_status;
}

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    f->port.context = f;
    f->port.capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE |
        ESP8266_HW_POWER | ESP8266_HW_ABORT | ESP8266_HW_TX_QUIESCENCE |
        ESP8266_HW_RX_RETIREMENT | ESP8266_HW_BOOT_QUALIFICATION;
    f->port.timing = (esp8266_port_timing_t){1u, 2u, 3u, 4u};
    f->port.optional.request_abort = test_abort;
    f->port.optional.query_tx_idle = test_idle;
    f->port.optional.retire_rx = test_idle;
    f->port.optional.qualify_boot = test_idle;
    f->handle.port = &f->port;
    f->handle.state = ESP8266_STATE_READY;
    f->handle.synchronized = true;
    f->handle.session_id = 9u;
    f->handle.config.recovery.methods = methods;
    f->handle.config.recovery.method_count = sizeof(methods) / sizeof(methods[0]);
    f->handle.tx_quiescence_required = true;
}

static void test_fault(void)
{
    const esp8266_fault_observation_t first = {
        ESP8266_RX_OVERRUN, ESP8266_ERROR_DATA_LOSS, ESP8266_ERROR_SOURCE_UART
    };
    const esp8266_fault_observation_t second = {
        0u, ESP8266_ERROR_PORT, ESP8266_ERROR_SOURCE_RECOVERY
    };
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        fixture_t f;
        setup(&f);
        esp8266_handle_t *h = &f.handle;
        h->terminal.state = (esp8266_mailbox_state_t)owner;
        if (owner == 1u) {
            h->transaction = (esp8266_transaction_context_t){
                .id = 17u, .session_id = 9u,
                .state = ESP8266_TRANSACTION_PAYLOAD_TX,
                .payload_offset = 3u, .wire_exposed = true
            };
        } else if (owner == 2u) {
            h->transaction.state = ESP8266_TRANSACTION_TERMINAL;
            h->terminal.result.transaction_id = 71u;
            h->terminal.result.outcome = ESP8266_OUTCOME_SUCCEEDED;
        }
        h->parser.chunk_length = 4u;
        h->parser.chunk_offset = 1u;
        h->recovery.deadline_valid = true;
        h->start_phase = ESP8266_START_ACTIVE;
        assert(esp8266_fault_latch(h, &first, 12u) == ESP8266_OK);
        assert(h->state == ESP8266_STATE_FAULT && !h->synchronized);
        assert(h->parser.state == ESP8266_PARSER_LOST && !h->parser.chunk_length);
        assert(h->fault.valid && h->fault.latched && h->fault.timestamp_ms == 12u);
        assert(h->fault.driver_state == ESP8266_STATE_READY);
        assert(h->fault.transaction_id == (owner == 1u ? 17u : 0u));
        assert(h->fault.uart_faults == ESP8266_RX_OVERRUN);
        assert(h->fault.session_id == 9u && h->tx_quiescence_required);
        assert(!h->recovery.deadline_valid && h->start_phase == ESP8266_START_FINISHED);
        assert(h->terminal.state == (owner ? ESP8266_MAILBOX_PENDING : ESP8266_MAILBOX_EMPTY));
        if (owner == 1u) {
            assert(h->terminal.result.outcome == ESP8266_OUTCOME_UNKNOWN);
            assert(h->terminal.result.bytes_accepted == 3u);
            assert(h->terminal.result.transaction_id == 17u);
        } else if (owner == 2u) {
            assert(h->terminal.result.transaction_id == 71u);
            assert(h->terminal.result.outcome == ESP8266_OUTCOME_SUCCEEDED);
        }
        unsigned char root[sizeof(h->fault)];
        memcpy(root, &h->fault, sizeof(root));
        assert(esp8266_fault_latch(h, &second, 20u) == ESP8266_OK);
        assert(!memcmp(root, &h->fault, sizeof(root)));
        assert(h->last_error == ESP8266_ERROR_PORT);
        assert(!f.abort_calls && !f.idle_calls);
    }
}

static void test_rejections(void)
{
    fixture_t f;
    setup(&f);
    const esp8266_fault_observation_t valid = {
        0u, ESP8266_ERROR_PROTOCOL, ESP8266_ERROR_SOURCE_PARSER
    };
    const esp8266_fault_observation_t invalid = {
        0u, ESP8266_ERROR_BUSY, ESP8266_ERROR_SOURCE_PORT
    };
    unsigned char before[sizeof(f.handle)];
    memcpy(before, &f.handle, sizeof(before));
    assert(esp8266_fault_latch(NULL, &valid, 0u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_fault_latch(&f.handle, NULL, 0u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_fault_latch(&f.handle, &invalid, 0u) == ESP8266_ERROR_INVALID_ARG);
    assert(!memcmp(before, &f.handle, sizeof(before)));
    f.handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    assert(esp8266_fault_latch(&f.handle, &valid, 0u) == ESP8266_ERROR_INVALID_STATE);
    assert(f.handle.state == ESP8266_STATE_FAULT && f.handle.fault.latched);
    assert(f.handle.terminal.state == ESP8266_MAILBOX_RESERVED);
}

static void recovery_setup(fixture_t *f, size_t method)
{
    setup(f);
    f->handle.state = ESP8266_STATE_RECOVERING;
    f->handle.synchronized = false;
    f->handle.parser.state = ESP8266_PARSER_LOST;
    f->handle.recovery.method_index = method;
    f->handle.recovery.deadline_ms = 5u;
    f->handle.recovery.deadline_valid = true;
    f->handle.start_phase = ESP8266_START_FINISHED;
}

static void test_tx_retirement(void)
{
    for (size_t method = 0u; method < (ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u); ++method) {
        for (unsigned int mode = 0u; mode < 2u; ++mode) {
            fixture_t f;
            recovery_setup(&f, method);
            esp8266_handle_t *h = &f.handle;
            if (mode) {
                h->start_phase = ESP8266_START_QUEUED;
                h->start_deadline_ms = 5u;
                h->recovery.deadline_valid = false;
            }
            f.abort_status = ESP8266_IO_BUSY;
            assert(esp8266_recovery_tx_step(h, UINT32_MAX, true) == ESP8266_ERROR_BUSY);
            assert(h->tx_quiescence_required && f.abort_calls == 1u);
            f.abort_status = ESP8266_IO_OK;
            assert(esp8266_recovery_tx_step(h, 0u, true) == ESP8266_PENDING);
            assert(h->tx_quiescence_required && f.abort_calls == 2u);
            f.idle_status = ESP8266_IO_BUSY;
            assert(esp8266_recovery_tx_step(h, 1u, false) == ESP8266_ERROR_BUSY);
            assert(h->tx_quiescence_required && f.idle_calls == 1u);
            f.idle_status = ESP8266_IO_ERROR;
            assert(esp8266_recovery_tx_step(h, 2u, false) == ESP8266_ERROR_PORT);
            assert(h->tx_quiescence_required && f.idle_calls == 2u);
            f.idle_status = ESP8266_IO_OK;
            assert(esp8266_recovery_tx_step(h, 3u, false) == ESP8266_OK);
            assert(!h->tx_quiescence_required && f.idle_calls == 3u);
            assert(esp8266_recovery_tx_step(h, 4u, false) == ESP8266_OK);
            assert(f.idle_calls == 3u && !h->synchronized && h->session_id == 9u);
            assert(esp8266_recovery_tx_step(h, 5u, false) == ESP8266_ERROR_TIMEOUT);
            assert(f.idle_calls == 3u && h->state == ESP8266_STATE_RECOVERING);
        }
    }
}

static void test_tx_guards(void)
{
    fixture_t f;
    if (!ESP8266_ENABLE_POWER_CYCLE) {
        recovery_setup(&f, 2u);
        assert(esp8266_recovery_tx_step(&f.handle, 0u, true) == ESP8266_ERROR_UNSUPPORTED);
        assert(!f.abort_calls && !f.idle_calls);
    }
    recovery_setup(&f, 3u);
    assert(esp8266_recovery_tx_step(&f.handle, 0u, false) == ESP8266_ERROR_UNSUPPORTED);
    recovery_setup(&f, 0u);
    f.port.capabilities &= ~ESP8266_HW_ABORT;
    assert(esp8266_recovery_tx_step(&f.handle, 0u, true) == ESP8266_ERROR_UNSUPPORTED);
    f.port.capabilities &= ~ESP8266_HW_TX_QUIESCENCE;
    assert(esp8266_recovery_tx_step(&f.handle, 0u, false) == ESP8266_ERROR_UNSUPPORTED);
    recovery_setup(&f, 0u);
    f.handle.terminal.state = ESP8266_MAILBOX_PENDING;
    assert(esp8266_recovery_tx_step(&f.handle, 0u, false) == ESP8266_ERROR_INVALID_STATE);
    f.handle.terminal.state = ESP8266_MAILBOX_EMPTY;
    f.port.optional.request_abort = NULL;
    assert(esp8266_recovery_tx_step(&f.handle, 0u, true) == ESP8266_ERROR_PORT);
    f.port.optional.query_tx_idle = NULL;
    assert(esp8266_recovery_tx_step(&f.handle, 0u, false) == ESP8266_ERROR_PORT);
    assert(f.handle.tx_quiescence_required && !f.abort_calls && !f.idle_calls);
}

int main(void)
{
    test_fault();
    test_rejections();
    test_tx_retirement();
    test_tx_guards();
    puts("T08A fault containment and TX retirement PASS");
    return 0;
}
