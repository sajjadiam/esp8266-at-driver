/** @file test_terminal.c
 * @brief T05 exactly-once terminal publication, certainty and diagnostic ownership.
 */
#include "esp8266_transaction.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define NOW UINT32_C(3)
static const esp8266_profile_t profile = {.grammar = ESP8266_GRAMMAR_ESP_AT_2_3};

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t command[4], response[8], payload[8];
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[2];
#endif
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t stats;
#endif
#if ESP8266_ENABLE_LOGGING
    unsigned int logs;
    esp8266_log_record_t completion;
#endif
} fixture_t;

#if ESP8266_ENABLE_LOGGING
static void log_record(void *context, const esp8266_log_record_t *record)
{
    fixture_t *f = context;
    assert(f->h.terminal.state == ESP8266_MAILBOX_PENDING);
    assert(!f->h.transaction.command.response.data && !f->h.transaction.command.payload.data);
    if (record->code == ESP8266_LOG_CODE_COMMAND_COMPLETED) {
        f->completion = *record;
        ++f->logs;
    }
}
#endif

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    memset(f->response, 0xA5, sizeof(f->response));
    memset(f->payload, 0xA5, sizeof(f->payload));
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->session_id = 7u;
    h->synchronized = true;
    h->tx_quiescence_required = true;
    h->terminal.state = ESP8266_MAILBOX_RESERVED;
    h->fault.valid = true; /* Historical root cause, not latched. */
    h->fault.status = ESP8266_ERROR_UART;
    h->last_error = ESP8266_ERROR_UART;
    h->transaction = (esp8266_transaction_context_t){
        .command = {.command = {f->command, 2u}, .response = {f->response, 8u}},
        .command_length = 4u, .command_offset = 4u, .response_length = 3u,
        .state = ESP8266_TRANSACTION_WAIT_RESPONSE, .id = 42u, .session_id = 7u,
        .wire_exposed = true, .started_ms = UINT32_MAX - 2u,
        .phase_deadline_valid = true, .overall_deadline_valid = true,
        .phase_deadline_ms = 9u, .overall_deadline_ms = 15u
    };
#if ESP8266_ENABLE_NETWORK
    h->network.table_valid = true;
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    h->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    h->config.event_storage = (esp8266_event_storage_t){f->events, 2u};
#endif
#if ESP8266_ENABLE_STATISTICS
    h->config.features |= ESP8266_FEATURE_STATISTICS;
    h->config.statistics = &f->stats;
#endif
#if ESP8266_ENABLE_LOGGING
    h->config.features |= ESP8266_FEATURE_LOGGING;
    h->config.logging = (esp8266_log_config_t){
        .callback = log_record, .user_context = f, .level = ESP8266_LOG_INFO
    };
#endif
}

static void reject(fixture_t *f, esp8266_transaction_decision_t d, esp8266_time_t now)
{
    unsigned char before[sizeof(*f)];
    memcpy(before, f, sizeof(*f));
    assert(esp8266_transaction_publish(&f->h, &d, now) != ESP8266_OK);
    assert(memcmp(before, f, sizeof(*f)) == 0);
}

static void finish(fixture_t *f, esp8266_transaction_decision_t d, bool trusted)
{
    esp8266_handle_t *h = &f->h;
    const esp8266_transaction_context_t old = h->transaction;
    const bool quiescence = h->tx_quiescence_required;
    assert(esp8266_transaction_publish(h, &d, NOW) == ESP8266_OK);
    assert(h->terminal.state == ESP8266_MAILBOX_PENDING);
    assert(h->transaction.state == ESP8266_TRANSACTION_TERMINAL);
    assert(!h->transaction.command.command.data && !h->transaction.command.response.data);
    assert(!h->transaction.command.payload.data && !h->transaction.phase_deadline_valid);
    assert(!h->transaction.overall_deadline_valid && !h->transaction.wire_exposed);
    assert(h->tx_quiescence_required == quiescence && h->synchronized == trusted);
    assert(h->fault.valid && h->fault.status == ESP8266_ERROR_UART);
    assert(h->last_error == ESP8266_ERROR_UART);
    assert(h->parser.state == (trusted ? ESP8266_PARSER_TEXT : ESP8266_PARSER_LOST));
    assert(h->state == (trusted ? ESP8266_STATE_READY : ESP8266_STATE_UNSYNCHRONIZED));
#if ESP8266_ENABLE_NETWORK
    assert(h->network.table_valid == trusted);
#endif
    const esp8266_transaction_result_t *r = &h->terminal.result;
    assert(r->status == d.status && r->outcome == d.outcome && r->phase == old.state);
    assert(r->bytes_accepted == old.payload_offset && r->response_length == old.response_length);
    assert(r->transaction_id == old.id && r->session_id == old.session_id && r->timestamp_ms == NOW);
    assert(!r->firmware_error_valid && !r->response_truncated);
    assert(!r->bytes_confirmed_valid && !r->bytes_confirmed);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f->events[0].type == ESP8266_EVENT_COMMAND_COMPLETED);
    assert(f->events[0].data.transaction_id == old.id);
    assert(h->event_queue.count == (trusted ? 1u : 2u));
    if (!trusted) {
        assert(f->events[1].type == ESP8266_EVENT_STATE_CHANGED);
    }
#endif
#if ESP8266_ENABLE_STATISTICS
    assert(f->stats.transaction.completed == 1u);
    assert(f->stats.transaction.succeeded == (unsigned int)(d.outcome == ESP8266_OUTCOME_SUCCEEDED));
    assert(f->stats.transaction.failed == (unsigned int)(d.outcome == ESP8266_OUTCOME_FAILED));
    assert(f->stats.transaction.unknown_outcomes == (unsigned int)(d.outcome == ESP8266_OUTCOME_UNKNOWN));
    assert(f->stats.transaction.max_duration_ms == 6u);
#endif
#if ESP8266_ENABLE_LOGGING
    assert(f->logs == 1u && f->completion.status == d.status);
#endif
    reject(f, d, NOW); /* Cannot overwrite or republish diagnostics. */
    esp8266_transaction_result_t taken;
    assert(esp8266_take_result(h, &taken) == ESP8266_OK && taken.transaction_id == old.id);
    assert(h->terminal.state == ESP8266_MAILBOX_EMPTY && h->synchronized == trusted);
    assert(esp8266_take_result(h, &taken) == ESP8266_ERROR_NO_DATA);
    for (size_t i = 0u; i < sizeof(f->response); ++i) {
        assert(f->response[i] == 0xA5u && f->payload[i] == 0xA5u);
    }
}

static void test_completion(void)
{
    fixture_t f;
    setup(&f);
    finish(&f, (esp8266_transaction_decision_t){ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED}, true);
    setup(&f);
    finish(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_FIRMWARE, ESP8266_OUTCOME_FAILED}, true);
    const esp8266_status_t errors[] = {ESP8266_ERROR_TIMEOUT, ESP8266_ERROR_UART,
        ESP8266_ERROR_CANCELED, ESP8266_ERROR_SYNC_LOST, ESP8266_ERROR_PROTOCOL};
    for (size_t i = 0u; i < sizeof(errors) / sizeof(errors[0]); ++i) {
        setup(&f);
        f.h.transaction.state = ESP8266_TRANSACTION_PAYLOAD_TX;
        f.h.transaction.payload_offset = 3u;
        f.h.transaction.command.payload = (esp8266_const_buffer_t){f.payload, sizeof(f.payload)};
        finish(&f, (esp8266_transaction_decision_t){errors[i], ESP8266_OUTCOME_UNKNOWN}, false);
    }
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
    setup(&f);
    f.h.transaction.state = ESP8266_TRANSACTION_WAIT_SEND_RESULT;
    f.h.transaction.command.completion = ESP8266_COMPLETION_PROMPT_SEND;
    f.h.transaction.command.payload = (esp8266_const_buffer_t){f.payload, sizeof(f.payload)};
    f.h.transaction.payload_offset = sizeof(f.payload);
    finish(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_SEND_FAILED, ESP8266_OUTCOME_FAILED}, false);
#endif
    setup(&f);
    f.h.transaction.state = ESP8266_TRANSACTION_COMMAND_TX;
    f.h.transaction.command_offset = 0u;
    f.h.transaction.response_length = 0u;
    f.h.transaction.wire_exposed = false;
    f.h.tx_quiescence_required = false;
    reject(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_TIMEOUT,
        ESP8266_OUTCOME_NOT_EXECUTED}, NOW);
    f.h.transaction.phase_deadline_ms = NOW;
    finish(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_TIMEOUT, ESP8266_OUTCOME_NOT_EXECUTED}, true);
}

static void test_rejections(void)
{
    fixture_t f;
    const esp8266_transaction_decision_t ok = {ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED};
    for (unsigned int i = 0u; i < 12u; ++i) {
        setup(&f);
        switch (i) {
        case 0u: f.h.terminal.state = ESP8266_MAILBOX_EMPTY; break;
        case 1u: f.h.terminal.state = ESP8266_MAILBOX_PENDING; break;
        case 2u: f.h.transaction.id = 0u; break;
        case 3u: f.h.transaction.session_id = 8u; break;
        case 4u: f.h.transaction.state = ESP8266_TRANSACTION_COMMAND_TX; break;
        case 5u: f.h.transaction.command_offset = 2u; break;
        case 6u: f.h.transaction.wire_exposed = false; break;
        case 7u: f.h.transaction.cancel_requested = true; break;
        case 8u: f.h.parser.state = ESP8266_PARSER_LOST; break;
        case 9u: f.h.transaction.response_length = 9u; break;
        case 10u: f.h.fault.latched = true; break;
        default: f.h.transaction.phase_deadline_ms = NOW; break;
        }
        reject(&f, ok, NOW);
    }
    setup(&f);
    reject(&f, (esp8266_transaction_decision_t){ESP8266_PENDING, ESP8266_OUTCOME_UNKNOWN}, NOW);
    reject(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_BUSY, ESP8266_OUTCOME_UNKNOWN}, NOW);
    reject(&f, (esp8266_transaction_decision_t){ESP8266_OK, ESP8266_OUTCOME_UNKNOWN}, NOW);
    reject(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_CANCELED, ESP8266_OUTCOME_NOT_EXECUTED}, NOW);
    reject(&f, (esp8266_transaction_decision_t){ESP8266_ERROR_UART, ESP8266_OUTCOME_FAILED}, NOW);
}

static void test_optional(void)
{
    fixture_t f;
    setup(&f);
#if ESP8266_ENABLE_EVENT_QUEUE
    f.h.event_queue = (esp8266_event_queue_context_t){.count = 2u};
    f.events[0].session_id = 123u;
    f.h.dropped_events = UINT32_MAX - 1u;
#endif
#if ESP8266_ENABLE_STATISTICS
    f.stats.transaction.completed = UINT32_MAX - 1u;
    f.stats.transaction.unknown_outcomes = UINT32_MAX;
#endif
    const esp8266_transaction_decision_t timeout = {ESP8266_ERROR_TIMEOUT, ESP8266_OUTCOME_UNKNOWN};
    assert(esp8266_transaction_publish(&f.h, &timeout, NOW) == ESP8266_OK);
    assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f.h.dropped_events == UINT32_MAX && f.h.event_loss);
    assert(f.h.event_queue.count == 2u && f.events[0].session_id == 123u);
#endif
#if ESP8266_ENABLE_STATISTICS
    assert(f.stats.saturated && f.stats.transaction.completed == UINT32_MAX);
    assert(f.stats.transaction.unknown_outcomes == UINT32_MAX && f.stats.transaction.timeouts == 1u);
#endif
}

int main(void)
{
    test_completion();
    test_rejections();
    test_optional();
    puts("T05 PASS: completion paths, 18 rejections, duplicate publication and optional diagnostics");
    return 0;
}
