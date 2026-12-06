/** @file test_cancel.c
 * @brief Owner-only cancellation tests; injected phases do not emulate the AT engine.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    uint8_t payload[8], response[8], wire[8];
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[2];
#endif
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t stats;
#endif
#if ESP8266_ENABLE_LOGGING
    esp8266_log_record_t log;
    unsigned logs;
#endif
    unsigned clocks;
    esp8266_time_t now;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clocks;
    return f->now;
}

#if ESP8266_ENABLE_LOGGING
static void log_record(void *context, const esp8266_log_record_t *record)
{
    fixture_t *f = context;
    ++f->logs;
    f->log = *record;
    assert(f->handle.terminal.state == ESP8266_MAILBOX_PENDING);
    assert(f->handle.transaction.command.payload.data == NULL);
}
#endif

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    memset(f->wire, 0xA5, sizeof(f->wire));
    memset(f->payload, 0xA5, sizeof(f->payload));
    memset(f->response, 0xA5, sizeof(f->response));
    f->port.context = f;
    f->port.required.now_ms = clock_now;
    f->now = 3u;
    esp8266_handle_t *h = &f->handle;
    h->port = &f->port;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->next_transaction_id = 43u;
    h->terminal.state = ESP8266_MAILBOX_RESERVED;
    h->transaction = (esp8266_transaction_context_t){
        .command = {.command = {f->wire, 6u}, .payload = {f->payload, sizeof(f->payload)},
                    .response = {f->response, sizeof(f->response)}},
        .command_length = 8u, .id = 42u, .session_id = 7u,
        .started_ms = UINT32_MAX - 2u, .phase_deadline_ms = 1u,
        .overall_deadline_ms = 100u, .state = ESP8266_TRANSACTION_COMMAND_TX,
        .phase_deadline_valid = true, .overall_deadline_valid = true
    };
#if ESP8266_ENABLE_EVENT_QUEUE
    h->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    h->config.event_storage = (esp8266_event_storage_t){f->events, 2u};
#endif
#if ESP8266_ENABLE_STATISTICS
    h->config.features |= ESP8266_FEATURE_STATISTICS;
    h->config.statistics = &f->stats;
    f->stats.transaction.accepted = 1u;
#endif
#if ESP8266_ENABLE_LOGGING
    h->config.features |= ESP8266_FEATURE_LOGGING;
    h->config.logging = (esp8266_log_config_t){
        .callback = log_record, .user_context = f, .level = ESP8266_LOG_INFO
    };
#endif
}

static void reject(fixture_t *f, esp8266_transaction_id_t id, esp8266_status_t expected)
{
    unsigned char before[sizeof(*f)];
    memcpy(before, f, sizeof(*f));
    assert(esp8266_cancel(&f->handle, id) == expected);
    assert(memcmp(before, f, sizeof(*f)) == 0);
}

static void test_rejections(void)
{
    fixture_t f;
    setup(&f);
    assert(esp8266_cancel(NULL, 1u) == ESP8266_ERROR_INVALID_ARG);
    reject(&f, 0u, ESP8266_ERROR_INVALID_ARG);
    reject(&f, 41u, ESP8266_ERROR_NO_DATA);
    f.handle.state = ESP8266_STATE_UNINITIALIZED;
    reject(&f, 42u, ESP8266_ERROR_NOT_INITIALIZED);
    setup(&f);
    f.handle.port = NULL;
    reject(&f, 42u, ESP8266_ERROR_INVALID_STATE);
    setup(&f);
    f.port.required.now_ms = NULL;
    reject(&f, 42u, ESP8266_ERROR_INVALID_STATE);
    setup(&f);
    f.handle.terminal.state = ESP8266_MAILBOX_EMPTY;
    reject(&f, 42u, ESP8266_ERROR_NO_DATA);
    f.handle.terminal.state = ESP8266_MAILBOX_PENDING;
    reject(&f, 42u, ESP8266_ERROR_NO_DATA);
    f.handle.terminal.state = ESP8266_MAILBOX_RESERVED;
    f.handle.transaction.state = ESP8266_TRANSACTION_IDLE;
    reject(&f, 42u, ESP8266_ERROR_INVALID_STATE);
    f.handle.transaction.state = ESP8266_TRANSACTION_TERMINAL;
    reject(&f, 42u, ESP8266_ERROR_INVALID_STATE);
}

static void check_terminal(const fixture_t *f)
{
    const esp8266_handle_t *h = &f->handle;
    const esp8266_transaction_result_t *r = &h->terminal.result;
    assert(h->terminal.state == ESP8266_MAILBOX_PENDING);
    assert(h->transaction.state == ESP8266_TRANSACTION_TERMINAL);
    assert(!h->transaction.phase_deadline_valid && !h->transaction.overall_deadline_valid);
    assert(h->transaction.command.command.data == NULL);
    assert(h->transaction.command.payload.data == NULL);
    assert(h->transaction.command.response.data == NULL);
#if ESP8266_ENABLE_TX_STREAM
    assert(h->transaction.command.provider == NULL);
    assert(h->transaction.command.provider_context == NULL);
#endif
    assert(r->transaction_id == 42u && r->session_id == 7u && r->timestamp_ms == 3u);
    assert(r->status == ESP8266_ERROR_CANCELED && r->outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(r->phase == ESP8266_TRANSACTION_COMMAND_TX && r->bytes_accepted == 0u);
    assert(!r->bytes_confirmed_valid && !r->firmware_error_valid && !r->response_truncated);
    assert(r->response_length == 0u && f->clocks == 1u && h->next_transaction_id == 43u);
    assert(h->state == ESP8266_STATE_READY && h->synchronized && !h->tx_quiescence_required);
    for (size_t i = 0u; i < sizeof(f->payload); ++i) {
        assert(f->payload[i] == 0xA5u && f->response[i] == 0xA5u && f->wire[i] == 0xA5u);
    }
}

static void test_immediate(void)
{
    fixture_t f;
    setup(&f);
    f.handle.parser.line_length = 2u; /* Unrelated buffered RX must be preserved. */
    f.handle.last_error = ESP8266_ERROR_TIMEOUT;
    f.handle.fault.valid = true;
    assert(esp8266_cancel(&f.handle, 42u) == ESP8266_PENDING);
    check_terminal(&f);
    assert(f.handle.parser.line_length == 2u && f.handle.fault.valid);
    assert(f.handle.last_error == ESP8266_ERROR_TIMEOUT);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f.handle.event_queue.count == 1u && f.handle.event_queue.head == 1u);
    assert(f.events[0].type == ESP8266_EVENT_COMMAND_COMPLETED);
    assert(f.events[0].data.transaction_id == 42u && f.events[0].session_id == 7u);
#endif
#if ESP8266_ENABLE_STATISTICS
    assert(f.stats.transaction.completed == 1u && f.stats.transaction.canceled == 1u);
    assert(f.stats.transaction.failed == 0u && f.stats.transaction.max_duration_ms == 6u);
#endif
#if ESP8266_ENABLE_LOGGING
    assert(f.logs == 1u && f.log.status == ESP8266_ERROR_CANCELED);
    assert(f.log.code == ESP8266_LOG_CODE_COMMAND_COMPLETED && f.log.transaction_id == 42u);
#endif
    reject(&f, 42u, ESP8266_ERROR_NO_DATA);
    assert(esp8266_deinit(&f.handle) == ESP8266_ERROR_BUSY);
}

static void test_deferred_matrix(void)
{
    unsigned cases = 0u;
    for (unsigned phase = ESP8266_TRANSACTION_COMMAND_TX;
         phase <= ESP8266_TRANSACTION_CANCELING; ++phase) {
        for (unsigned mask = 0u; mask < 32u; ++mask) {
            fixture_t f;
            setup(&f);
            esp8266_handle_t *h = &f.handle;
            h->transaction.state = (esp8266_transaction_state_t)phase;
            h->transaction.command_offset = (mask & 1u) ? 1u : 0u;
            h->transaction.payload_offset = (mask & 2u) ? 1u : 0u;
            h->transaction.response_length = (mask & 4u) ? 1u : 0u;
            h->transaction.wire_exposed = (mask & 8u) != 0u;
            h->tx_quiescence_required = (mask & 16u) != 0u;
            if (phase == ESP8266_TRANSACTION_COMMAND_TX && mask == 0u) {
                continue;
            }
            unsigned char before[sizeof(f)];
            memcpy(before, &f, sizeof(f));
            const bool yes = true;
            if (phase != ESP8266_TRANSACTION_CANCELING) {
                const size_t offset = offsetof(fixture_t, handle) +
                    offsetof(esp8266_handle_t, transaction) +
                    offsetof(esp8266_transaction_context_t, cancel_requested);
                memcpy(before + offset, &yes, sizeof(yes));
            }
            assert(esp8266_cancel(h, 42u) == ESP8266_PENDING);
            assert(memcmp(before, &f, sizeof(f)) == 0);
            assert(esp8266_cancel(h, 42u) == ESP8266_PENDING);
            assert(memcmp(before, &f, sizeof(f)) == 0);
            ++cases;
        }
    }
    printf("%u injected deferred combinations; ", cases);
}

static void test_optional(void)
{
    fixture_t f;
    setup(&f);
#if ESP8266_ENABLE_EVENT_QUEUE
    f.handle.event_queue = (esp8266_event_queue_context_t){.head = 1u, .tail = 1u, .count = 2u};
    f.handle.dropped_events = UINT32_MAX;
    f.events[1].session_id = 123u;
#endif
#if ESP8266_ENABLE_STATISTICS
    f.stats.transaction.completed = UINT32_MAX - 1u;
    f.stats.transaction.canceled = UINT32_MAX;
#endif
    assert(esp8266_cancel(&f.handle, 42u) == ESP8266_PENDING);
    check_terminal(&f);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f.handle.event_loss && f.handle.dropped_events == UINT32_MAX);
    assert(f.handle.event_queue.count == 2u && f.events[1].session_id == 123u);
    setup(&f);
    f.handle.event_queue.head = 1u;
    f.handle.event_queue.tail = 1u;
    assert(esp8266_cancel(&f.handle, 42u) == ESP8266_PENDING);
    assert(f.handle.event_queue.head == 0u && f.events[1].data.transaction_id == 42u);
#endif
#if ESP8266_ENABLE_STATISTICS
    setup(&f);
    f.stats.transaction.completed = UINT32_MAX - 1u;
    f.stats.transaction.canceled = UINT32_MAX;
    assert(esp8266_cancel(&f.handle, 42u) == ESP8266_PENDING);
    assert(f.stats.transaction.completed == UINT32_MAX && f.stats.saturated);
    assert(f.stats.transaction.canceled == UINT32_MAX);
#endif
    setup(&f);
    f.handle.config.features = 0u;
    assert(esp8266_cancel(&f.handle, 42u) == ESP8266_PENDING);
    check_terminal(&f);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f.handle.event_queue.count == 0u);
#endif
#if ESP8266_ENABLE_STATISTICS
    assert(f.stats.transaction.completed == 0u);
#endif
#if ESP8266_ENABLE_LOGGING
    assert(f.logs == 0u);
#endif
}

#if ESP8266_ENABLE_CUSTOM_AT
/* Exercise actual API 06 admission followed by API 07 before the first TX. */
static void test_submit_cancel(void)
{
    static const char *const stems[ESP8266_CMD_COUNT] = {[ESP8266_CMD_AT] = "AT"};
    static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
        [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {.supported = true}
    };
    static const esp8266_profile_t profile = {
        .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
        .limits = {.max_command_length = 256u}, .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    fixture_t f;
    setup(&f);
    esp8266_handle_t *h = &f.handle;
    h->transaction = (esp8266_transaction_context_t){0};
    h->terminal = (esp8266_terminal_mailbox_t){0};
    h->profile = &profile;
    h->firmware_caps = (esp8266_firmware_caps_t){caps, caps};
    h->config.features = ESP8266_FEATURE_CUSTOM_AT;
    h->config.workspace.command = (esp8266_buffer_t){f.wire, sizeof(f.wire)};
    h->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 5u, .command_ms = 20u, .overall_ms = 100u
    };
    const esp8266_command_t command = {
        .command = {(const uint8_t *)"AT", 2u}, .response = {f.response, sizeof(f.response)}
    };
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(h, &command, &id) == ESP8266_PENDING);
    assert(id == 43u && !h->transaction.wire_exposed);
    assert(esp8266_cancel(h, id) == ESP8266_PENDING);
    assert(h->terminal.result.transaction_id == id && h->next_transaction_id == 44u);
    assert(h->terminal.result.outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(h->terminal.state == ESP8266_MAILBOX_PENDING && f.clocks == 2u);
    assert(memcmp(f.wire, "AT\r\n", 4u) == 0);
    assert(esp8266_submit(h, &command, &id) == ESP8266_ERROR_BUSY);
    assert(id == 43u);
}
#endif

int main(void)
{
    test_rejections();
    test_immediate();
    test_deferred_matrix();
    test_optional();
#if ESP8266_ENABLE_CUSTOM_AT
    test_submit_cancel();
#endif
    puts("cancel PASS");
    return 0;
}
