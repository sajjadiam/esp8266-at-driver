/** @file test_take_result.c
 * @brief Owner-only terminal mailbox tests; injected results do not emulate firmware.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t handle;
    esp8266_port_t port;
    uint8_t response[16];
    uint8_t wire[16];
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[2];
#endif
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t stats;
#endif
    unsigned clocks;
} fixture_t;

static esp8266_time_t clock_now(void *context)
{
    fixture_t *fixture = context;
    ++fixture->clocks;
    return 17u;
}

static void setup(fixture_t *fixture)
{
    *fixture = (fixture_t){0};
    fixture->port.context = fixture;
    fixture->port.required.now_ms = clock_now;
    memset(fixture->response, 0xA5, sizeof(fixture->response));
    memset(fixture->wire, 0x5A, sizeof(fixture->wire));
    esp8266_handle_t *handle = &fixture->handle;
    handle->port = &fixture->port;
    handle->state = ESP8266_STATE_READY;
    handle->synchronized = true;
    handle->session_id = 7u;
    handle->next_transaction_id = 43u;
    handle->terminal.state = ESP8266_MAILBOX_PENDING;
    handle->transaction.state = ESP8266_TRANSACTION_TERMINAL;
    handle->terminal.result = (esp8266_transaction_result_t){
        .transaction_id = 42u, .session_id = 6u, .timestamp_ms = UINT32_MAX,
        .status = ESP8266_ERROR_SEND_FAILED, .outcome = ESP8266_OUTCOME_UNKNOWN,
        .phase = ESP8266_TRANSACTION_WAIT_SEND_RESULT,
        .bytes_accepted = 123u, .bytes_confirmed = 45u, .bytes_confirmed_valid = true,
        .response_length = 9u, .response_truncated = true,
        .firmware_error_code = 17u, .firmware_error_valid = true,
#if ESP8266_ENABLE_NETWORK
        .connection = {.session_id = 6u, .generation = 12u, .link_id = 2u},
        .connection_valid = true,
#endif
    };
    handle->parser.line_length = 3u;
    handle->fault.valid = true;
    handle->last_error = ESP8266_ERROR_UART;
    handle->event_loss = true;
    handle->dropped_events = 99u;
#if ESP8266_ENABLE_EVENT_QUEUE
    handle->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    handle->config.event_storage = (esp8266_event_storage_t){fixture->events, 2u};
    handle->event_queue = (esp8266_event_queue_context_t){.head = 1u, .count = 1u};
    fixture->events[0].type = ESP8266_EVENT_COMMAND_COMPLETED;
    fixture->events[0].data.transaction_id = 42u;
#endif
#if ESP8266_ENABLE_STATISTICS
    handle->config.features |= ESP8266_FEATURE_STATISTICS;
    handle->config.statistics = &fixture->stats;
    fixture->stats.transaction.completed = 19u;
#endif
}

static void check_result(
    const esp8266_transaction_result_t *actual,
    const esp8266_transaction_result_t *expected
)
{
    assert(actual->transaction_id == expected->transaction_id);
    assert(actual->session_id == expected->session_id);
    assert(actual->timestamp_ms == expected->timestamp_ms);
    assert(actual->status == expected->status && actual->outcome == expected->outcome);
    assert(actual->phase == expected->phase);
    assert(actual->bytes_accepted == expected->bytes_accepted);
    assert(actual->bytes_confirmed == expected->bytes_confirmed);
    assert(actual->bytes_confirmed_valid == expected->bytes_confirmed_valid);
    assert(actual->response_length == expected->response_length);
    assert(actual->response_truncated == expected->response_truncated);
    assert(actual->firmware_error_code == expected->firmware_error_code);
    assert(actual->firmware_error_valid == expected->firmware_error_valid);
#if ESP8266_ENABLE_NETWORK
    assert(actual->connection.session_id == expected->connection.session_id);
    assert(actual->connection.generation == expected->connection.generation);
    assert(actual->connection.link_id == expected->connection.link_id);
    assert(actual->connection_valid == expected->connection_valid);
#endif
}

static void reject(fixture_t *fixture, esp8266_status_t expected)
{
    unsigned char before[sizeof(*fixture)];
    esp8266_transaction_result_t result = {0};
    unsigned char output_before[sizeof(result)];
    memcpy(before, fixture, sizeof(before));
    memcpy(output_before, &result, sizeof(result));
    assert(esp8266_take_result(&fixture->handle, &result) == expected);
    assert(memcmp(before, fixture, sizeof(before)) == 0);
    assert(memcmp(output_before, &result, sizeof(result)) == 0);
}

static void test_invalid(void)
{
    fixture_t fixture;
    setup(&fixture);
    esp8266_transaction_result_t result = {0};
    assert(esp8266_take_result(NULL, &result) == ESP8266_ERROR_INVALID_ARG);
    unsigned char before[sizeof(fixture)];
    memcpy(before, &fixture, sizeof(before));
    assert(esp8266_take_result(&fixture.handle, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_take_result(&fixture.handle, &fixture.handle.terminal.result) ==
           ESP8266_ERROR_INVALID_ARG);
    assert(memcmp(before, &fixture, sizeof(before)) == 0);
    fixture.handle.port = NULL;
    reject(&fixture, ESP8266_ERROR_INVALID_STATE);
    fixture.handle.state = ESP8266_STATE_UNINITIALIZED;
    reject(&fixture, ESP8266_ERROR_NOT_INITIALIZED);
}

/* Compare outside the two mutable members, without inspecting aggregate padding. */
static void check_preserved(const fixture_t *fixture, const unsigned char *before)
{
    const size_t start = offsetof(fixture_t, handle) + offsetof(esp8266_handle_t, transaction);
    const size_t end = offsetof(fixture_t, handle) + offsetof(esp8266_handle_t, terminal) +
        sizeof(esp8266_terminal_mailbox_t);
    const unsigned char *actual = (const unsigned char *)fixture;
    assert(memcmp(before, actual, start) == 0);
    assert(memcmp(before + end, actual + end, sizeof(*fixture) - end) == 0);
}

static void consume(fixture_t *fixture)
{
    unsigned char before[sizeof(*fixture)];
    const esp8266_transaction_result_t expected = fixture->handle.terminal.result;
    esp8266_transaction_result_t result = {0};
    memcpy(before, fixture, sizeof(before));
    assert(esp8266_take_result(&fixture->handle, &result) == ESP8266_OK);
    check_result(&result, &expected);
    check_preserved(fixture, before);
    const esp8266_handle_t *handle = &fixture->handle;
    const esp8266_transaction_result_t empty = {0};
    check_result(&handle->terminal.result, &empty);
    assert(handle->terminal.state == ESP8266_MAILBOX_EMPTY);
    assert(handle->transaction.state == ESP8266_TRANSACTION_IDLE);
    assert(handle->transaction.id == 0u && handle->transaction.session_id == 0u);
    assert(!handle->transaction.phase_deadline_valid && !handle->transaction.overall_deadline_valid);
    assert(!handle->transaction.cancel_requested && !handle->transaction.wire_exposed);
    assert(!handle->transaction.command.command.data && !handle->transaction.command.payload.data);
    assert(!handle->transaction.command.response.data);
#if ESP8266_ENABLE_TX_STREAM
    assert(!handle->transaction.command.provider && !handle->transaction.command.provider_context);
#endif
    reject(fixture, ESP8266_ERROR_NO_DATA);
    assert(esp8266_take_result(&fixture->handle, &result) == ESP8266_ERROR_NO_DATA);
    check_result(&result, &expected);
}

static void test_matrix(void)
{
    unsigned count = 0u;
    for (unsigned state = ESP8266_STATE_UNINITIALIZED; state <= ESP8266_STATE_FAULT; ++state) {
        for (unsigned mailbox = ESP8266_MAILBOX_EMPTY; mailbox <= ESP8266_MAILBOX_PENDING + 1u;
             ++mailbox) {
            for (unsigned phase = ESP8266_TRANSACTION_IDLE;
                 phase <= ESP8266_TRANSACTION_TERMINAL + 1u; ++phase) {
                fixture_t fixture;
                setup(&fixture);
                esp8266_handle_t *handle = &fixture.handle;
                handle->state = (esp8266_state_t)state;
                handle->terminal.state = (esp8266_mailbox_state_t)mailbox;
                handle->transaction.state = (esp8266_transaction_state_t)phase;
                if (state == ESP8266_STATE_UNINITIALIZED) {
                    reject(&fixture, ESP8266_ERROR_NOT_INITIALIZED);
                } else if (mailbox <= ESP8266_MAILBOX_RESERVED) {
                    reject(&fixture, ESP8266_ERROR_NO_DATA);
                } else if (mailbox == ESP8266_MAILBOX_PENDING &&
                           phase == ESP8266_TRANSACTION_TERMINAL) {
                    consume(&fixture);
                } else {
                    reject(&fixture, ESP8266_ERROR_INVALID_STATE);
                }
                ++count;
            }
        }
    }
    printf("%u injected mailbox/lifecycle/phase combinations; ", count);
}

static void test_outcomes(void)
{
    static const esp8266_status_t statuses[] = {
        ESP8266_OK, ESP8266_ERROR_CANCELED, ESP8266_ERROR_TIMEOUT, ESP8266_ERROR_FIRMWARE
    };
    static const esp8266_outcome_t outcomes[] = {
        ESP8266_OUTCOME_SUCCEEDED, ESP8266_OUTCOME_NOT_EXECUTED,
        ESP8266_OUTCOME_UNKNOWN, ESP8266_OUTCOME_FAILED
    };
    for (size_t i = 0u; i < sizeof(statuses) / sizeof(statuses[0]); ++i) {
        fixture_t fixture;
        setup(&fixture);
        fixture.handle.state = ESP8266_STATE_FAULT;
        fixture.handle.synchronized = false;
        fixture.handle.tx_quiescence_required = true;
        fixture.handle.fault.latched = true;
        fixture.handle.terminal.result.status = statuses[i];
        fixture.handle.terminal.result.outcome = outcomes[i];
        consume(&fixture);
        assert(esp8266_deinit(&fixture.handle) == ESP8266_ERROR_UNSUPPORTED);
    }
}

#if ESP8266_ENABLE_CUSTOM_AT
static void test_submit_cancel_take(void)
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
    fixture_t fixture;
    setup(&fixture);
    esp8266_handle_t *handle = &fixture.handle;
    handle->parser = (esp8266_parser_context_t){0};
    handle->fault = (esp8266_fault_info_t){0};
    handle->transaction = (esp8266_transaction_context_t){0};
    handle->terminal = (esp8266_terminal_mailbox_t){0};
    handle->profile = &profile;
    handle->firmware_caps = (esp8266_firmware_caps_t){caps, caps};
    handle->config.features = ESP8266_FEATURE_CUSTOM_AT;
    handle->config.workspace.command = (esp8266_buffer_t){fixture.wire, sizeof(fixture.wire)};
    handle->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 5u, .command_ms = 20u, .overall_ms = 100u
    };
    const esp8266_command_t command = {
        .command = {(const uint8_t *)"AT", 2u},
        .response = {fixture.response, sizeof(fixture.response)}
    };
    esp8266_transaction_id_t id = 0u;
    esp8266_transaction_result_t result = {0};
    assert(esp8266_submit(handle, &command, &id) == ESP8266_PENDING && id == 43u);
    reject(&fixture, ESP8266_ERROR_NO_DATA);
    assert(esp8266_cancel(handle, id) == ESP8266_PENDING);
    assert(esp8266_submit(handle, &command, &id) == ESP8266_ERROR_BUSY);
    assert(esp8266_deinit(handle) == ESP8266_ERROR_BUSY);
    assert(esp8266_take_result(handle, &result) == ESP8266_OK);
    assert(result.transaction_id == 43u && result.status == ESP8266_ERROR_CANCELED);
    assert(result.outcome == ESP8266_OUTCOME_NOT_EXECUTED && fixture.clocks == 2u);
    reject(&fixture, ESP8266_ERROR_NO_DATA);
    assert(esp8266_submit(handle, &command, &id) == ESP8266_PENDING && id == 44u);
    assert(esp8266_cancel(handle, 43u) == ESP8266_ERROR_NO_DATA);
    assert(esp8266_cancel(handle, id) == ESP8266_PENDING);
    assert(esp8266_take_result(handle, &result) == ESP8266_OK);
    assert(result.transaction_id == 44u && fixture.clocks == 4u);
    assert(esp8266_deinit(handle) == ESP8266_OK);
}
#endif

int main(void)
{
    test_invalid();
    test_matrix();
    test_outcomes();
#if ESP8266_ENABLE_CUSTOM_AT
    test_submit_cancel_take();
#endif
    puts("take_result PASS");
    return 0;
}
