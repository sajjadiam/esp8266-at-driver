/**
 * @file esp8266_transaction.c
 * @brief Bounded command and normal-mode send execution (T03/T04).
 */
#include "esp8266_transaction.h"
#if ESP8266_ENABLE_TCP_SERVER
#include "esp8266_server_links.h"
#endif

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
    if ((t->command.completion != ESP8266_COMPLETION_OK_ERROR &&
         t->command.completion != ESP8266_COMPLETION_PROMPT_SEND) || !handle->profile ||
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

/* Complete lexical tokens may leave trailing bytes retained in the RX workspace. */
static bool esp8266_transaction_token_boundary(const esp8266_parser_context_t *p)
{
    return p->state == ESP8266_PARSER_TEXT && !p->line_length && !p->cr_pending &&
        !p->header_quoted && !p->frame_remaining && !p->frame_deadline_valid;
}

/* Do not transmit while an earlier received token or frame is incomplete. */
static bool esp8266_transaction_rx_boundary(const esp8266_parser_context_t *p)
{
    return esp8266_transaction_token_boundary(p) && p->chunk_offset == p->chunk_length;
}

/* A drained, partial text token may be the echo of the accepted command
 * prefix. CR is retained separately by the parser, not in line storage.
 * Never grant this exception to a new command, header or binary frame. */
bool esp8266_transaction_command_boundary(const esp8266_handle_t *h)
{
    const esp8266_parser_context_t *p = &h->parser;
    const esp8266_transaction_context_t *t = &h->transaction;
    if (esp8266_transaction_rx_boundary(p)) {
        return true;
    }
    const esp8266_buffer_t *line = &h->config.workspace.line;
    if (h->terminal.state != ESP8266_MAILBOX_RESERVED ||
        t->state != ESP8266_TRANSACTION_COMMAND_TX || !t->wire_exposed ||
        !t->command_offset || t->echo_seen ||
        !esp8266_transaction_command_valid(h) ||
        t->command_offset >= t->command_length ||
        p->state != ESP8266_PARSER_TEXT || p->header_quoted ||
        p->frame_remaining || p->frame_deadline_valid ||
        p->chunk_offset != p->chunk_length ||
        !line->data || p->line_length > line->capacity ||
        p->line_length > t->command.command.length ||
        p->line_length > t->command_offset) {
        return false;
    }
    if (p->cr_pending && (p->line_length != t->command.command.length ||
        p->line_length >= t->command_offset)) {
        return false;
    }
    for (size_t i = 0u; i < p->line_length; ++i) {
        if (line->data[i] != t->command.command.data[i]) {
            return false;
        }
    }
    return true;
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
#if ESP8266_ENABLE_UDP
bool esp8266_udp_qualified(const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    const uint32_t cap = ESP8266_FW_UDP | ESP8266_FW_UDP_DATAGRAM | ESP8266_FW_ACTIVE_RX;
    return c->transport == ESP8266_TRANSPORT_UDP && c->role == ESP8266_ROLE_DATAGRAM &&
        (h->config.features & ESP8266_FEATURE_UDP) &&
        (h->firmware_caps.known & h->firmware_caps.supported & cap) == cap &&
        h->profile && (h->profile->capabilities.known & h->profile->capabilities.supported & cap) == cap &&
        h->network.rx_mode == ESP8266_RX_MODE_ACTIVE;
}

#endif

/* Check the configured transport and its qualified firmware capability. */
static bool esp8266_send_transport_valid(
    const esp8266_handle_t *handle,
    const esp8266_connection_t *connection
)
{
#if ESP8266_ENABLE_UDP
    if (connection->transport == ESP8266_TRANSPORT_UDP) {
        return esp8266_udp_qualified(handle, connection);
    }
#endif
    const bool tcp = ESP8266_ENABLE_TCP && connection->transport == ESP8266_TRANSPORT_TCP &&
        (handle->config.features & ESP8266_FEATURE_TCP);
    const bool tls = ESP8266_ENABLE_TLS && connection->transport == ESP8266_TRANSPORT_TLS &&
        (handle->config.features & ESP8266_FEATURE_TLS);
    if (connection->role == ESP8266_ROLE_SERVER_ACCEPTED) {
#if ESP8266_ENABLE_TCP_SERVER
        return tcp && esp8266_server_socket_ready(handle, connection);
#else
        return false;
#endif
    }
    if ((!(ESP8266_ENABLE_TCP_CLIENT && tcp) && !tls) ||
        connection->role != ESP8266_ROLE_CLIENT) {
        return false;
    }
    const uint32_t cap = tcp ? ESP8266_FW_TCP_CLIENT : ESP8266_FW_TLS_CLIENT;
    return (handle->firmware_caps.known & cap) && (handle->firmware_caps.supported & cap);
}

/* Resolve a unique, current open record. Never cache across owner steps. */
const esp8266_connection_t *esp8266_transaction_send_target(
    const esp8266_handle_t *handle, uint32_t link
)
{
    const esp8266_connection_storage_t *storage = &handle->config.network.connections;
    if (!handle->network.table_valid || !storage->data ||
        link >= handle->profile->limits.max_connections) {
        return NULL;
    }
    const esp8266_connection_t *found = NULL;
    for (size_t i = 0u; i < storage->capacity; ++i) {
        const esp8266_connection_t *c = &storage->data[i];
        if (c->handle.link_id != link || c->state != ESP8266_CONNECTION_OPEN) {
            continue;
        }
        if (found || c->handle.session_id != handle->session_id ||
            !c->handle.generation || c->rx_data_lost ||
            !esp8266_send_transport_valid(handle, c)) {
            return NULL;
        }
        found = c;
    }
    return found;
}

/* Recheck the admitted identity after resolving the live record. */
static bool esp8266_send_target_valid(const esp8266_handle_t *handle)
{
    const esp8266_connection_handle_t *target = &handle->transaction.target;
    if (!target->generation || target->session_id != handle->session_id) {
        return false;
    }
    const esp8266_connection_t *c = esp8266_transaction_send_target(handle, target->link_id);
    return c && c->handle.generation == target->generation;
}

/* Resolve the exact admitted payload length without narrowing a wide size_t. */
static uint32_t esp8266_send_length(const esp8266_command_t *c)
{
#if ESP8266_ENABLE_TX_STREAM
    if (c->tx_mode == ESP8266_TX_STREAM) {
        return c->stream_length;
    }
#endif
#if SIZE_MAX > UINT32_MAX
    if (c->payload.length > UINT32_MAX) {
        return 0u;
    }
#endif
    return (uint32_t)c->payload.length;
}

/* Validate storage and selected ownership before any send-related callback. */
static bool esp8266_send_storage_valid(const esp8266_handle_t *h)
{
    const esp8266_transaction_context_t *t = &h->transaction;
    const esp8266_command_t *c = &t->command;
    switch (c->tx_mode) {
    case ESP8266_TX_BORROWED:
        return c->payload.data != NULL;
#if ESP8266_ENABLE_TX_COPY
    case ESP8266_TX_COPY:
        return (h->config.features & ESP8266_FEATURE_TX_COPY) && c->payload.data &&
            c->payload.data == h->config.workspace.tx_chunk.data &&
            c->payload.length <= h->config.workspace.tx_chunk.capacity;
#endif
#if ESP8266_ENABLE_TX_STREAM
    case ESP8266_TX_STREAM:
        return (h->config.features & ESP8266_FEATURE_TX_STREAM) && c->provider &&
            !c->payload.length && h->config.workspace.tx_chunk.data &&
            h->config.workspace.tx_chunk.capacity && t->tx_chunk_offset <= t->tx_chunk_length &&
            t->tx_chunk_length <= h->config.workspace.tx_chunk.capacity &&
            t->tx_chunk_length - t->tx_chunk_offset <= c->stream_length - t->payload_offset;
#endif
    default:
        return false;
    }
}
#endif

/* Requalify the admitted normal-mode send and all captured connection identity. */
static esp8266_status_t esp8266_send_check(const esp8266_handle_t *h)
{
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    const esp8266_transaction_context_t *t = &h->transaction;
    const esp8266_command_t *c = &t->command;
    if (c->completion != ESP8266_COMPLETION_PROMPT_SEND || !t->target.generation ||
        h->profile->family != ESP8266_FIRMWARE_ESP_AT) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    uint32_t caps = ESP8266_FW_NORMAL_MODE;
    if (h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE) {
        caps |= ESP8266_FW_MULTI_CONNECTION;
    } else if (h->network.mode != ESP8266_CONNECTION_MODE_SINGLE || t->target.link_id) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    if ((h->firmware_caps.known & caps) != caps || (h->firmware_caps.supported & caps) != caps ||
        !esp8266_send_target_valid(h)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    const uint32_t length = esp8266_send_length(c);
    if (!length || length > h->profile->limits.max_send_length ||
        t->payload_offset > length || !h->config.network.max_tx_chunk_size ||
        !esp8266_send_storage_valid(h)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return ESP8266_OK;
#else
    (void)h;
    return ESP8266_ERROR_UNSUPPORTED;
#endif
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
    if (t->command.completion == ESP8266_COMPLETION_PROMPT_SEND) {
        const esp8266_status_t send = esp8266_send_check(handle);
        if (send != ESP8266_OK) {
            return (esp8266_io_tx_result_t){.status = send};
        }
    }
    const uint32_t interval = t->command.options.response_timeout_ms;
    if (!esp8266_transaction_command_valid(handle) ||
        t->command_offset == t->command_length || !interval ||
        interval > ESP8266_INTERVAL_MAX) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    if (!esp8266_transaction_command_boundary(handle)) {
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
    case ESP8266_RESPONSE_ERROR_CODE:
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
    if (t->command.completion != ESP8266_COMPLETION_OK_ERROR) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_UNSUPPORTED};
    }
    if (!esp8266_transaction_command_valid(handle) ||
        t->command_offset != t->command_length || !t->wire_exposed ||
        !esp8266_transaction_token_boundary(&handle->parser)) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    if (response->status != ESP8266_OK) {
        return (esp8266_transaction_decision_t){.status = response->status};
    }
    if (t->firmware_error_code && response->kind != ESP8266_RESPONSE_ERROR) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_PROTOCOL};
    }
    return esp8266_transaction_decide(response->kind);
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/* Shared send-phase qualification; the caller must observe RX faults first. */
static esp8266_status_t esp8266_send_phase(
    const esp8266_handle_t *h,
    esp8266_transaction_state_t phase,
    esp8266_time_t now
)
{
    const esp8266_status_t status = esp8266_transaction_check(h, phase, now);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!esp8266_transaction_command_valid(h) || !h->transaction.wire_exposed ||
        h->transaction.command_offset != h->transaction.command_length) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return esp8266_send_check(h);
}

/* Enter a new phase without extending the admission-wide deadline. */
static esp8266_status_t esp8266_send_transition(
    esp8266_transaction_context_t *t,
    esp8266_transaction_state_t phase,
    esp8266_time_t now,
    uint32_t interval
)
{
    if (!interval || interval > ESP8266_INTERVAL_MAX) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    t->state = phase;
    t->phase_deadline_ms = (esp8266_time_t)(now + interval);
    return ESP8266_OK;
}

/* Resolve only phase-qualified send completion candidates. */
static esp8266_transaction_decision_t esp8266_send_decide(
    esp8266_transaction_context_t *t,
    esp8266_response_kind_t kind,
    esp8266_time_t now
)
{
    if (kind == ESP8266_RESPONSE_OK && t->state == ESP8266_TRANSACTION_WAIT_RESPONSE) {
        const esp8266_status_t status = esp8266_send_transition(t,
            ESP8266_TRANSACTION_WAIT_PROMPT, now, t->command.options.prompt_timeout_ms);
        return (esp8266_transaction_decision_t){.status = status == ESP8266_OK ?
            ESP8266_PENDING : status};
    }
    if (t->state == ESP8266_TRANSACTION_WAIT_SEND_RESULT) {
        if (t->payload_offset != esp8266_send_length(&t->command)) {
            return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_STATE};
        }
        if (kind == ESP8266_RESPONSE_SEND_OK) {
            return (esp8266_transaction_decision_t){ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED};
        }
        if (kind == ESP8266_RESPONSE_SEND_FAIL || kind == ESP8266_RESPONSE_ERROR) {
            return (esp8266_transaction_decision_t){ESP8266_ERROR_SEND_FAILED, ESP8266_OUTCOME_FAILED};
        }
    }
    const esp8266_transaction_decision_t d = esp8266_transaction_decide(kind);
    if (d.outcome != ESP8266_OUTCOME_UNKNOWN &&
        !(t->state == ESP8266_TRANSACTION_WAIT_RESPONSE && d.outcome == ESP8266_OUTCOME_FAILED)) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_PROTOCOL};
    }
    return d;
}

/* =========================================================================
 * Internal T04: esp8266_transaction_send_response
 * ========================================================================= */
esp8266_transaction_decision_t esp8266_transaction_send_response(
    esp8266_handle_t *h,
    const esp8266_response_result_t *response,
    esp8266_time_t now
)
{
    if (!h || !response) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_ARG};
    }
    const esp8266_transaction_state_t phase = h->transaction.state;
    if (phase != ESP8266_TRANSACTION_WAIT_RESPONSE && phase != ESP8266_TRANSACTION_WAIT_PROMPT &&
        phase != ESP8266_TRANSACTION_PAYLOAD_TX && phase != ESP8266_TRANSACTION_WAIT_SEND_RESULT) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    const esp8266_status_t status = esp8266_send_phase(h, phase, now);
    if (status != ESP8266_OK || !esp8266_transaction_token_boundary(&h->parser)) {
        return (esp8266_transaction_decision_t){.status = status != ESP8266_OK ? status :
            ESP8266_ERROR_INVALID_STATE};
    }
    if (response->status != ESP8266_OK) {
        return (esp8266_transaction_decision_t){.status = response->status};
    }
    if (response->kind == ESP8266_RESPONSE_CLOSED && response->link_id_valid &&
        response->link_id == h->transaction.target.link_id) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_CONNECTION_LOST};
    }
    if ((h->transaction.firmware_error_code && response->kind != ESP8266_RESPONSE_ERROR) ||
        (response->kind == ESP8266_RESPONSE_ERROR_CODE && phase != ESP8266_TRANSACTION_WAIT_RESPONSE)) {
        return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_PROTOCOL};
    }
    if (response->kind == ESP8266_RESPONSE_RECV_BYTES) {
        esp8266_transaction_context_t *t = &h->transaction;
        if (phase != ESP8266_TRANSACTION_WAIT_SEND_RESULT || t->recv_seen ||
            t->payload_offset != esp8266_send_length(&t->command) ||
            response->recv_bytes != t->payload_offset) {
            return (esp8266_transaction_decision_t){.status = ESP8266_ERROR_PROTOCOL};
        }
        t->recv_seen = true;
        return (esp8266_transaction_decision_t){.status = ESP8266_PENDING};
    }
    return esp8266_send_decide(&h->transaction, response->kind, now);
}

/* =========================================================================
 * Internal T04: esp8266_transaction_prompt_expected
 * ========================================================================= */
bool esp8266_transaction_prompt_expected(const esp8266_handle_t *h, esp8266_time_t now)
{
    return esp8266_send_phase(h, ESP8266_TRANSACTION_WAIT_PROMPT, now) == ESP8266_OK &&
        !h->transaction.payload_offset && esp8266_transaction_token_boundary(&h->parser);
}

/* =========================================================================
 * Internal T04: esp8266_transaction_prompt
 * ========================================================================= */
esp8266_status_t esp8266_transaction_prompt(esp8266_handle_t *h, esp8266_time_t now)
{
    const esp8266_status_t status = esp8266_send_phase(h, ESP8266_TRANSACTION_WAIT_PROMPT, now);
    if (status != ESP8266_OK) {
        return status;
    }
    if (h->transaction.payload_offset || !esp8266_transaction_token_boundary(&h->parser)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return esp8266_send_transition(&h->transaction, ESP8266_TRANSACTION_PAYLOAD_TX,
        now, h->transaction.command.options.tx_timeout_ms);
}

#if ESP8266_ENABLE_TX_STREAM
/* Produce once into the staging slice. No UART call in this scheduler step. */
static esp8266_status_t esp8266_send_produce(esp8266_handle_t *h, size_t limit)
{
    esp8266_transaction_context_t *t = &h->transaction;
    esp8266_buffer_t slice = h->config.workspace.tx_chunk;
    if (slice.capacity > limit) {
        slice.capacity = limit;
    }
    const esp8266_buffer_t expected = slice;
    size_t written = 0u;
    const esp8266_status_t status = t->command.provider(t->command.provider_context,
        t->payload_offset, &slice, &written);
    if (slice.data != expected.data || slice.capacity != expected.capacity ||
        written > expected.capacity || (status == ESP8266_OK ? !written : written != 0u) ||
        status == ESP8266_PENDING || status == ESP8266_ERROR_NO_DATA ||
        (unsigned int)status > (unsigned int)ESP8266_ERROR_ID_EXHAUSTED) {
        return ESP8266_ERROR_PORT;
    }
    if (status != ESP8266_OK) {
        return status;
    }
    t->tx_chunk_offset = 0u;
    t->tx_chunk_length = written;
    return ESP8266_PENDING;
}
#endif

/* Offer a retained stream prefix or an immutable contiguous payload prefix. */
static esp8266_io_tx_result_t esp8266_send_write(esp8266_handle_t *h, size_t limit)
{
    esp8266_transaction_context_t *t = &h->transaction;
#if ESP8266_ENABLE_TX_STREAM
    if (t->command.tx_mode == ESP8266_TX_STREAM) {
        if (t->tx_chunk_offset == t->tx_chunk_length) {
            return (esp8266_io_tx_result_t){.status = esp8266_send_produce(h, limit)};
        }
        const esp8266_const_buffer_t source = {
            h->config.workspace.tx_chunk.data + t->tx_chunk_offset,
            t->tx_chunk_length - t->tx_chunk_offset
        };
        const esp8266_io_tx_result_t result = esp8266_io_tx(h, &source, limit, true);
        t->tx_chunk_offset += result.accepted;
        return result;
    }
#endif
    const esp8266_const_buffer_t source = {
        t->command.payload.data + (size_t)t->payload_offset,
        t->command.payload.length - (size_t)t->payload_offset
    };
    return esp8266_io_tx(h, &source, limit, true);
}

/* =========================================================================
 * Internal T04: esp8266_transaction_payload_step
 * ========================================================================= */
esp8266_io_tx_result_t esp8266_transaction_payload_step(
    esp8266_handle_t *h,
    esp8266_time_t now,
    size_t max_bytes
)
{
    const esp8266_status_t status = esp8266_send_phase(h, ESP8266_TRANSACTION_PAYLOAD_TX, now);
    if (status != ESP8266_OK) {
        return (esp8266_io_tx_result_t){.status = status};
    }
    esp8266_transaction_context_t *t = &h->transaction;
    const uint32_t remaining = esp8266_send_length(&t->command) - t->payload_offset;
    const uint32_t interval = t->command.options.send_timeout_ms;
    if (!remaining || !interval || interval > ESP8266_INTERVAL_MAX) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    if (!esp8266_transaction_rx_boundary(&h->parser)) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_BUSY};
    }
    size_t limit = max_bytes < h->config.network.max_tx_chunk_size ?
        max_bytes : h->config.network.max_tx_chunk_size;
    if (limit > remaining) {
        limit = (size_t)remaining;
    }
    if (!limit) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_NO_DATA};
    }
    const esp8266_io_tx_result_t result = esp8266_send_write(h, limit);
    t->payload_offset += (uint32_t)result.accepted;
    if (result.status == ESP8266_OK && t->payload_offset == esp8266_send_length(&t->command)) {
        (void)esp8266_send_transition(t, ESP8266_TRANSACTION_WAIT_SEND_RESULT, now, interval);
    }
    return result;
}
#endif /* ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP */
