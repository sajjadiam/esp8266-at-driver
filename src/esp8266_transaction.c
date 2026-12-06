/**
 * @file esp8266_transaction.c
 * @brief Bounded standard command execution and completion qualification (T03).
 */
#include "esp8266_transaction.h"

/* Require current ownership and a live, trusted session. */
static esp8266_status_t esp8266_transaction_check(
    const esp8266_handle_t *handle,
    esp8266_transaction_state_t phase,
    esp8266_time_t now
)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    const esp8266_transaction_context_t *t = &handle->transaction;
    if (!handle->port || handle->terminal.state != ESP8266_MAILBOX_RESERVED ||
        t->state != phase || !t->id || !t->phase_deadline_valid ||
        !t->overall_deadline_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (handle->state != ESP8266_STATE_READY || !handle->synchronized ||
        handle->fault.latched || !handle->session_id ||
        t->session_id != handle->session_id ||
        (unsigned int)handle->parser.state >= (unsigned int)ESP8266_PARSER_LOST) {
        return ESP8266_ERROR_SYNC_LOST;
    }
    if ((uint32_t)(now - t->overall_deadline_ms) <= ESP8266_INTERVAL_MAX ||
        (uint32_t)(now - t->phase_deadline_ms) <= ESP8266_INTERVAL_MAX) {
        return ESP8266_ERROR_TIMEOUT;
    }
    if (t->cancel_requested) {
        return ESP8266_ERROR_CANCELED;
    }
    if (t->command.completion != ESP8266_COMPLETION_OK_ERROR || !handle->profile ||
        (handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return ESP8266_OK;
}

/* The staged command includes CR/LF, unlike the admitted text descriptor. */
static bool esp8266_transaction_command_valid(const esp8266_handle_t *handle)
{
    const esp8266_transaction_context_t *t = &handle->transaction;
    const esp8266_buffer_t *w = &handle->config.workspace.command;
    return w->data && t->command.command.data == w->data &&
        t->command_length >= 3u && t->command_length <= w->capacity &&
        t->command.command.length == t->command_length - 2u &&
        t->command_offset <= t->command_length &&
        w->data[t->command_length - 2u] == (uint8_t)'\r' &&
        w->data[t->command_length - 1u] == (uint8_t)'\n';
}

/* Do not transmit while an earlier received token or frame is incomplete. */
static bool esp8266_transaction_rx_boundary(const esp8266_parser_context_t *p)
{
    return p->state == ESP8266_PARSER_TEXT && !p->line_length && !p->cr_pending &&
        !p->header_quoted && !p->frame_remaining && !p->frame_deadline_valid &&
        p->chunk_offset == p->chunk_length;
}

/* =========================================================================
 * Internal T03: esp8266_transaction_command_step
 * ========================================================================= */
esp8266_io_tx_result_t esp8266_transaction_command_step(
    esp8266_handle_t *handle,
    esp8266_time_t now,
    size_t max_bytes
)
{
    const esp8266_status_t status = esp8266_transaction_check(
        handle, ESP8266_TRANSACTION_COMMAND_TX, now
    );
    if (status != ESP8266_OK) {
        return (esp8266_io_tx_result_t){.status = status};
    }
    esp8266_transaction_context_t *t = &handle->transaction;
    const uint32_t interval = t->command.options.response_timeout_ms;
    if (!esp8266_transaction_command_valid(handle) ||
        t->command_offset == t->command_length || !interval ||
        interval > ESP8266_INTERVAL_MAX) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    if (!esp8266_transaction_rx_boundary(&handle->parser)) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_BUSY};
    }
    const esp8266_const_buffer_t source = {
        .data = t->command.command.data + t->command_offset,
        .length = t->command_length - t->command_offset
    };
    const esp8266_io_tx_result_t result = esp8266_io_tx(handle, &source, max_bytes, true);
    t->command_offset += result.accepted;
    if (result.status == ESP8266_OK && t->command_offset == t->command_length) {
        t->state = ESP8266_TRANSACTION_WAIT_RESPONSE;
        t->phase_deadline_ms = (esp8266_time_t)(now + interval);
    }
    return result;
}

/* Qualify lexical candidates without consuming a mailbox reservation. */
static esp8266_transaction_decision_t esp8266_transaction_decide(esp8266_response_kind_t kind)
{
    switch (kind) {
    case ESP8266_RESPONSE_OK:
        return (esp8266_transaction_decision_t){ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED};
    case ESP8266_RESPONSE_ERROR:
    case ESP8266_RESPONSE_FAIL:
        return (esp8266_transaction_decision_t){ESP8266_ERROR_FIRMWARE, ESP8266_OUTCOME_FAILED};
    case ESP8266_RESPONSE_READY:
    case ESP8266_RESPONSE_RESTART:
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_SYNC_LOST};
    case ESP8266_RESPONSE_INFORMATION:
    case ESP8266_RESPONSE_WIFI_CONNECTED:
    case ESP8266_RESPONSE_WIFI_DISCONNECT:
    case ESP8266_RESPONSE_WIFI_GOT_IP:
    case ESP8266_RESPONSE_WIFI_GOT_IPV6_LL:
    case ESP8266_RESPONSE_WIFI_GOT_IPV6_GL:
    case ESP8266_RESPONSE_CONNECT:
    case ESP8266_RESPONSE_CLOSED:
        return (esp8266_transaction_decision_t){.status = ESP8266_PENDING};
    default:
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_PROTOCOL};
    }
}

/* =========================================================================
 * Internal T03: esp8266_transaction_response
 * ========================================================================= */
esp8266_transaction_decision_t esp8266_transaction_response(
    const esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
)
{
    if (!response) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_ARG};
    }
    const esp8266_status_t status = esp8266_transaction_check(
        handle, ESP8266_TRANSACTION_WAIT_RESPONSE, now
    );
    if (status != ESP8266_OK) {
        return (esp8266_transaction_decision_t){.status = status};
    }
    const esp8266_transaction_context_t *t = &handle->transaction;
    if (!esp8266_transaction_command_valid(handle) ||
        t->command_offset != t->command_length || !t->wire_exposed ||
        handle->parser.state != ESP8266_PARSER_TEXT || handle->parser.line_length ||
        handle->parser.cr_pending || handle->parser.header_quoted ||
        handle->parser.frame_remaining || handle->parser.frame_deadline_valid) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    if (response->status != ESP8266_OK) {
        return (esp8266_transaction_decision_t){.status = response->status};
    }
    return esp8266_transaction_decide(response->kind);
}
