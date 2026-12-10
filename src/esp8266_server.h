/** @file esp8266_server.h
 * @brief Internal TCP server planning; no I/O or transaction admission.
 */
#ifndef ESP8266_SERVER_H
#define ESP8266_SERVER_H

#include "esp8266.h"
#include "esp8266_profile_rules.h"

#if ESP8266_ENABLE_TCP_SERVER

/* A uint16_t needs at most five decimal digits. */
static inline size_t esp8266_server_decimal(uint8_t *dst, uint16_t value)
{
    uint8_t reverse[5];
    size_t n = 0u;
    do {
        reverse[n++] = (uint8_t)('0' + value % 10u);
        value = (uint16_t)(value / 10u);
    } while (value);
    for (size_t i = 0u; i < n; ++i) {
        dst[i] = reverse[n - 1u - i];
    }
    return n;
}

/* Reuse the profile-aware builder; an override must match canonical syntax. */
static inline esp8266_status_t esp8266_server_build(
    const esp8266_handle_t *h,
    const esp8266_command_request_t *request,
    const char *stem,
    esp8266_server_text_t *text
)
{
    const bool query = request->type == ESP8266_AT_QUERY;
    const size_t length = request->parameters.length;
    const uint8_t *parameters = request->parameters.data;
    const esp8266_command_rule_t *rule = esp8266_profile_rule(h->profile,
        request->id, request->type);
    if (!rule || rule->syntax != ESP8266_AT_SYNTAX_STANDARD ||
        rule->completion != ESP8266_COMPLETION_OK_ERROR ||
        rule->effects != (query ? ESP8266_AT_EFFECT_NONE : ESP8266_AT_EFFECT_NETWORK)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    esp8266_buffer_t dest = {text->data, sizeof(text->data)};
    const esp8266_command_output_t output = {
        .destination = &dest, .written = &text->length
    };
    const esp8266_status_t status = esp8266_build_command(h, request, &output);
    if (status != ESP8266_OK) {
        return status;
    }
    size_t i = 0u;
    while (stem[i] && i < text->length && text->data[i] == (uint8_t)stem[i]) {
        ++i;
    }
    if (stem[i] || i == text->length || text->data[i++] != (uint8_t)(query ? '?' : '=') ||
        text->length - i != length) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    for (size_t j = 0u; j < length; ++j) {
        if (text->data[i + j] != parameters[j]) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
    }
    const esp8266_buffer_t *work = &h->config.workspace.command;
    if (!work->data || work->capacity < 2u || text->length > work->capacity - 2u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    return ESP8266_OK;
}

#if ESP8266_ENABLE_SERVER_SHARED_RX
/* A single initial policy for multiple records explicitly selects shared RX. */
static inline bool esp8266_server_shared_rx(const esp8266_network_config_t *n)
{
    return n->initial_rx_count == 1u && n->connections.capacity > 1u;
}
#endif

static inline bool esp8266_server_slot_ready(const esp8266_connection_t *c, uint32_t features)
{
    if (c->state != ESP8266_CONNECTION_UNKNOWN || c->handle.session_id ||
        c->handle.generation || c->buffered_rx_bytes || c->firmware_pending_rx_bytes ||
        c->rx_data_lost || c->pending_rx_valid) {
        return false;
    }
#if ESP8266_ENABLE_UDP
    if (c->datagram_count) {
        return false;
    }
#endif
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    if (!c->rx.buffer.data || !c->rx.buffer.capacity ||
        c->rx_read_offset || c->rx_write_offset) {
        return false;
    }
#endif
    (void)features;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
    if (c->rx.mode == ESP8266_RX_STORAGE_LINEAR && (features & ESP8266_FEATURE_RX_LINEAR)) {
        return true;
    }
#endif
#if ESP8266_ENABLE_RX_RING_BUFFER
    if (c->rx.mode == ESP8266_RX_STORAGE_RING && (features & ESP8266_FEATURE_RX_RING)) {
        return true;
    }
#endif
    return false;
}

/* Initial exclusive server policy: all firmware-assigned link IDs must have
 * prebound stream storage, even if the requested concurrent limit is smaller.
 * OK means local planning only, not proof that the remote listener is absent.
 * The future executor must query it, own URCs before START TX, and revalidate
 * at each transition. Output must be disjoint from all bound driver storage.
 */
/* Private staging: caller owns a zero-initialized, disjoint plan. On
 * failure it may be partially written; never publish it before success.
 */
static inline esp8266_status_t esp8266_server_plan_stage(
    const esp8266_handle_t *h,
    const esp8266_server_start_request_t *request,
    esp8266_server_plan_t *plan
)
{
    if (!h || !request || !plan || !request->config.port ||
        !request->config.max_connections || request->timeout_s > 7200u) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_server_config_t *config = &request->config;
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (h->transaction.state != ESP8266_TRANSACTION_IDLE ||
        h->terminal.state != ESP8266_MAILBOX_EMPTY || h->recovery.deadline_valid) {
        return ESP8266_ERROR_BUSY;
    }
    if (!h->port || h->state != ESP8266_STATE_READY || !h->synchronized ||
        !h->session_id || h->fault.latched || h->tx_quiescence_required ||
        h->parser.state != ESP8266_PARSER_TEXT || h->parser.line_length ||
        h->parser.cr_pending || h->parser.chunk_offset != h->parser.chunk_length ||
        h->parser.frame_remaining || h->parser.frame_deadline_valid ||
        !h->network.table_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!h->next_transaction_id) {
        return ESP8266_ERROR_ID_EXHAUSTED;
    }
    const uint32_t required = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE |
        ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX;
    const uint32_t caps = h->firmware_caps.known & h->firmware_caps.supported;
    if (config->transport != ESP8266_TRANSPORT_TCP || !h->profile ||
        h->profile->family != ESP8266_FIRMWARE_ESP_AT ||
        h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 ||
        !(h->config.features & ESP8266_FEATURE_TCP) ||
        (caps & required) != required ||
        !(h->profile->capabilities.known & h->profile->capabilities.supported &
          ESP8266_FW_TCP_SERVER) ||
        h->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE ||
        h->network.rx_mode != ESP8266_RX_MODE_ACTIVE ||
        !h->network.remote_info_known || h->network.remote_info) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const esp8266_connection_storage_t *s = &h->config.network.connections;
    const size_t count = h->profile->limits.max_connections;
    if (!count || config->max_connections > count || !s->data || s->capacity < count) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
#if ESP8266_ENABLE_SERVER_SHARED_RX
    if (esp8266_server_shared_rx(&h->config.network) && config->max_connections != 1u) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
#endif
    for (size_t i = 0u; i < count; ++i) {
        if (!esp8266_server_slot_ready(&s->data[i], h->config.features)) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    }
    uint8_t parameters[7];
    esp8266_command_request_t command = {
        .id = ESP8266_CMD_CIPSERVER, .type = ESP8266_AT_QUERY
    };
    esp8266_status_t status = esp8266_server_build(h, &command,
        "AT+CIPSERVER", &plan->query);
    if (status != ESP8266_OK) {
        return status;
    }
    size_t n = esp8266_server_decimal(parameters, config->max_connections);
    command = (esp8266_command_request_t){
        .id = ESP8266_CMD_CIPSERVERMAXCONN, .type = ESP8266_AT_SET,
        .parameters = {parameters, n}
    };
    status = esp8266_server_build(h, &command, "AT+CIPSERVERMAXCONN", &plan->limit);
    if (status != ESP8266_OK) {
        return status;
    }
    parameters[0] = '1';
    parameters[1] = ',';
    n = 2u + esp8266_server_decimal(parameters + 2u, config->port);
    command.id = ESP8266_CMD_CIPSERVER;
    command.parameters.length = n;
    status = esp8266_server_build(h, &command, "AT+CIPSERVER", &plan->start);
    if (status != ESP8266_OK) {
        return status;
    }
    n = esp8266_server_decimal(parameters, request->timeout_s);
    command.id = ESP8266_CMD_CIPSTO;
    command.parameters.length = n;
    status = esp8266_server_build(h, &command, "AT+CIPSTO", &plan->timeout);
    if (status != ESP8266_OK) {
        return status;
    }
    /* Stop accepting without implicitly destroying existing connections. */
    static const uint8_t stop[] = "0,0";
    command.id = ESP8266_CMD_CIPSERVER;
    command.parameters = (esp8266_const_buffer_t){stop, sizeof(stop) - 1u};
    return esp8266_server_build(h, &command, "AT+CIPSERVER", &plan->stop);
}

/* Standalone planner preserves the output on any failure. The executor
 * already owns private staging and does not need a second complete plan.
 */
static inline esp8266_status_t esp8266_server_plan(
    const esp8266_handle_t *h,
    const esp8266_server_start_request_t *request,
    esp8266_server_plan_t *plan
)
{
    if (!plan) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    esp8266_server_plan_t next = {0};
    const esp8266_status_t status = esp8266_server_plan_stage(h, request, &next);
    if (status == ESP8266_OK) {
        *plan = next;
    }
    return status;
}

#endif /* ESP8266_ENABLE_TCP_SERVER */
#endif /* ESP8266_SERVER_H */
