/**
 * @file esp8266_io.c
 * @brief Bounded RX/TX port calls and explicit TX retirement evidence.
 */
#include "esp8266_io.h"
#include "esp8266_parser.h"

/* Check the binding before dereferencing any callback. */
static esp8266_status_t esp8266_io_bound(const esp8266_handle_t *handle)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    return handle->port ? ESP8266_OK : ESP8266_ERROR_INVALID_STATE;
}

/* Distinguish invalid callback geometry from a valid backend failure. */
static bool esp8266_io_rx_valid(esp8266_rx_result_t result, size_t capacity)
{
    if (result.count > capacity) {
        return false;
    }
    switch (result.status) {
    case ESP8266_IO_OK:
    case ESP8266_IO_ERROR:
        return true;
    case ESP8266_IO_BUSY:
        return !result.count && !result.faults;
    default:
        return false;
    }
}

/* Loss takes priority over time in the guard; no clock observation is required. */
static void esp8266_io_rx_invalidate(esp8266_parser_context_t *parser)
{
    (void)esp8266_parser_guard(parser, 0u, true);
    parser->chunk_offset = 0u;
    parser->chunk_length = 0u;
}

/* Classify one observation and publish only a clean newly copied chunk. */
static esp8266_io_rx_result_t esp8266_io_rx_finish(
    esp8266_parser_context_t *parser,
    esp8266_rx_result_t result,
    size_t capacity
)
{
    esp8266_io_rx_result_t out = {.faults = result.faults};
    if (!esp8266_io_rx_valid(result, capacity)) {
        esp8266_io_rx_invalidate(parser);
        out.status = ESP8266_ERROR_PORT;
        return out;
    }
    out.count = result.count;
    if (result.faults || result.status == ESP8266_IO_ERROR) {
        esp8266_io_rx_invalidate(parser);
        out.status = result.faults ? ESP8266_ERROR_DATA_LOSS : ESP8266_ERROR_UART;
        return out;
    }
    if (parser->state == ESP8266_PARSER_LOST) {
        out.status = ESP8266_ERROR_SYNC_LOST;
        return out;
    }
    if (result.status == ESP8266_IO_BUSY) {
        out.status = ESP8266_ERROR_BUSY;
        return out;
    }
    if (capacity) {
        parser->chunk_offset = 0u;
        parser->chunk_length = result.count;
    }
    return out;
}

/* =========================================================================
 * Internal T01: esp8266_io_rx
 * ========================================================================= */
esp8266_io_rx_result_t esp8266_io_rx(esp8266_handle_t *handle, size_t max_bytes)
{
    const esp8266_status_t status = esp8266_io_bound(handle);
    if (status != ESP8266_OK) {
        return (esp8266_io_rx_result_t){.status = status};
    }
    const esp8266_port_t *port = handle->port;
    esp8266_parser_context_t *parser = &handle->parser;
    const esp8266_buffer_t *rx = &handle->config.workspace.rx_chunk;
    if (!port->required.read_rx) {
        return (esp8266_io_rx_result_t){.status = ESP8266_ERROR_PORT};
    }
    if (!rx->data || !rx->capacity || parser->chunk_offset > parser->chunk_length ||
        parser->chunk_length > rx->capacity ||
        (unsigned int)parser->state > (unsigned int)ESP8266_PARSER_LOST) {
        return (esp8266_io_rx_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    size_t capacity = 0u;
    if (parser->state != ESP8266_PARSER_LOST && parser->chunk_offset == parser->chunk_length) {
        capacity = max_bytes < rx->capacity ? max_bytes : rx->capacity;
    }
    const esp8266_rx_result_t result = port->required.read_rx(
        port->context, capacity ? rx->data : NULL, capacity
    );
    return esp8266_io_rx_finish(parser, result, capacity);
}

/* Check public transaction ownership without authorizing a protocol transition. */
static bool esp8266_io_tx_owner_valid(const esp8266_handle_t *handle, bool transaction_owned)
{
    if (!transaction_owned) {
        return handle->terminal.state == ESP8266_MAILBOX_EMPTY;
    }
    return handle->terminal.state == ESP8266_MAILBOX_RESERVED &&
        (handle->transaction.state == ESP8266_TRANSACTION_COMMAND_TX ||
         handle->transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX);
}

/* Classify a copy-accept observation; do not infer wire completion. */
static esp8266_io_tx_result_t esp8266_io_tx_finish(esp8266_tx_result_t result, size_t length)
{
    if (result.accepted > length || (result.status == ESP8266_IO_BUSY && result.accepted)) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_PORT};
    }
    switch (result.status) {
    case ESP8266_IO_OK:
        return (esp8266_io_tx_result_t){
            .accepted = result.accepted,
            .status = result.accepted ? ESP8266_OK : ESP8266_ERROR_BUSY
        };
    case ESP8266_IO_BUSY:
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_BUSY};
    case ESP8266_IO_ERROR:
        return (esp8266_io_tx_result_t){.accepted = result.accepted, .status = ESP8266_ERROR_UART};
    default:
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_PORT};
    }
}

/* =========================================================================
 * Internal T01: esp8266_io_tx
 * ========================================================================= */
esp8266_io_tx_result_t esp8266_io_tx(
    esp8266_handle_t *handle,
    const esp8266_const_buffer_t *source,
    size_t max_bytes,
    bool transaction_owned
)
{
    const esp8266_status_t status = esp8266_io_bound(handle);
    if (status != ESP8266_OK || !source || (!source->data && source->length)) {
        return (esp8266_io_tx_result_t){
            .status = status != ESP8266_OK ? status : ESP8266_ERROR_INVALID_ARG
        };
    }
    if (!handle->port->required.write_tx) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_PORT};
    }
    if ((unsigned int)handle->parser.state >= (unsigned int)ESP8266_PARSER_LOST ||
        !esp8266_io_tx_owner_valid(handle, transaction_owned)) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    const size_t length = max_bytes < source->length ? max_bytes : source->length;
    if (!length) {
        return (esp8266_io_tx_result_t){.status = ESP8266_ERROR_NO_DATA};
    }
    const bool old_quiescence = handle->tx_quiescence_required;
    const bool old_exposure = handle->transaction.wire_exposed;
    handle->tx_quiescence_required = true;
    if (transaction_owned) {
        handle->transaction.wire_exposed = true;
    }
    const esp8266_tx_result_t result = handle->port->required.write_tx(
        handle->port->context, source->data, length
    );
    if (result.status == ESP8266_IO_BUSY && !result.accepted) {
        handle->tx_quiescence_required = old_quiescence;
        handle->transaction.wire_exposed = old_exposure;
    }
    return esp8266_io_tx_finish(result, length);
}

/* =========================================================================
 * Internal T01: esp8266_io_tx_quiesce
 * ========================================================================= */
esp8266_status_t esp8266_io_tx_quiesce(esp8266_handle_t *handle)
{
    const esp8266_status_t status = esp8266_io_bound(handle);
    if (status != ESP8266_OK || !handle->tx_quiescence_required) {
        return status;
    }
    const esp8266_port_t *port = handle->port;
    if (!(port->capabilities & ESP8266_HW_TX_QUIESCENCE)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!port->optional.query_tx_idle) {
        return ESP8266_ERROR_PORT;
    }
    switch (port->optional.query_tx_idle(port->context)) {
    case ESP8266_IO_OK:
        handle->tx_quiescence_required = false;
        return ESP8266_OK;
    case ESP8266_IO_BUSY:
        return ESP8266_ERROR_BUSY;
    default:
        return ESP8266_ERROR_PORT;
    }
}
