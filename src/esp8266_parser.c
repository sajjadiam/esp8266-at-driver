/**
 * @file esp8266_parser.c
 * @brief Incremental framing primitives for a qualified normal-mode AT stream.
 */
#include "esp8266_parser.h"

/* Compare only at a fixed prefix length; never rescan an accumulating line. */
static bool esp8266_parser_prefix(
    const esp8266_buffer_t *line,
    size_t length,
    const char *prefix,
    size_t prefix_length
)
{
    if (length != prefix_length) {
        return false;
    }

    for (size_t i = 0u; i < prefix_length; ++i) {
        if (line->data[i] != (uint8_t)prefix[i]) {
            return false;
        }
    }

    return true;
}

/* Guard both documented TCP/IP data-bearing prefixes before the delimiter. */
static bool esp8266_parser_data_prefix(
    const esp8266_buffer_t *line,
    size_t length
)
{
    return esp8266_parser_prefix(line, length, "+IPD", sizeof("+IPD") - 1u) ||
        esp8266_parser_prefix(line, length, "+CIPRECVDATA", sizeof("+CIPRECVDATA") - 1u);
}

/* Framing loss is sticky; never scan forward for a plausible response. */
static esp8266_parse_result_t esp8266_parser_lose(
    esp8266_parser_context_t *parser,
    esp8266_parse_kind_t kind
)
{
    parser->state = ESP8266_PARSER_LOST;
    parser->frame_deadline_valid = false;
    parser->frame_deadline_ms = 0u;
    parser->cr_pending = false;
    parser->header_quoted = false;
    return (esp8266_parse_result_t){.kind = kind};
}

/* Resolve a split CR/LF without using a byte of line storage for CR. */
static esp8266_parse_result_t esp8266_parser_end_line(
    esp8266_parser_context_t *parser,
    uint8_t byte
)
{
    if (byte != (uint8_t)'\n') {
        return esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }

    const size_t length = parser->line_length;
    parser->cr_pending = false;
    parser->line_length = 0u;

    return (esp8266_parse_result_t){
        .length = length,
        .kind = length ? ESP8266_PARSE_LINE : ESP8266_PARSE_MORE
    };
}

/* Reject control bytes other than HT; framing and prompt are handled separately. */
static bool esp8266_parser_text_byte(uint8_t byte)
{
    return (byte >= UINT8_C(0x20) || byte == UINT8_C(0x09)) &&
        byte != UINT8_C(0x7f);
}

/* =========================================================================
 * Internal P02: esp8266_parser_text_step
 * ========================================================================= */

esp8266_parse_result_t esp8266_parser_text_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    uint8_t byte,
    bool prompt_expected
)
{
    if (!parser || !line || !line->data || !line->capacity) {
        return (esp8266_parse_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->state != ESP8266_PARSER_TEXT) {
        return (esp8266_parse_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (parser->line_length > line->capacity) {
        return (esp8266_parse_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->cr_pending) {
        return esp8266_parser_end_line(parser, byte);
    }
    if (byte == (uint8_t)'\r') {
        parser->cr_pending = true;
        return (esp8266_parse_result_t){.kind = ESP8266_PARSE_MORE};
    }
    if (!parser->line_length && byte == (uint8_t)'>') {
        if (!prompt_expected) {
            return esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        }
        return (esp8266_parse_result_t){.kind = ESP8266_PARSE_PROMPT};
    }
    if (!esp8266_parser_text_byte(byte)) {
        return esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (parser->line_length == line->capacity) {
        return esp8266_parser_lose(parser, ESP8266_PARSE_LINE_OVERFLOW);
    }

    line->data[parser->line_length++] = byte;
    if (esp8266_parser_data_prefix(line, parser->line_length)) {
        parser->state = ESP8266_PARSER_HEADER;
        parser->header_quoted = false;
        return (esp8266_parse_result_t){
            .length = parser->line_length, .kind = ESP8266_PARSE_HEADER
        };
    }

    return (esp8266_parse_result_t){.kind = ESP8266_PARSE_MORE};
}

/* =========================================================================
 * Internal P03: esp8266_parser_decimal_step
 * ========================================================================= */

esp8266_decimal_result_t esp8266_parser_decimal_step(
    uint32_t *value,
    uint32_t maximum,
    uint8_t byte
)
{
    if (!value || byte < UINT8_C(0x30) || byte > UINT8_C(0x39)) {
        return ESP8266_DECIMAL_INVALID;
    }

    const uint32_t digit = (uint32_t)byte - UINT32_C(0x30);

    if (digit > maximum || *value > (maximum - digit) / UINT32_C(10)) {
        return ESP8266_DECIMAL_OVERFLOW;
    }

    *value = *value * UINT32_C(10) + digit;
    return ESP8266_DECIMAL_OK;
}

/* Maximum retained header: prefix, link, length, quoted IP, port. */
enum {
    ESP8266_IPD_PREFIX_LENGTH = 4,
    ESP8266_IPD_HEADER_MAX = 75,
    ESP8266_IPD_ADDRESS_MAX = 45
};

/* A bounded read-only cursor over the completed header, excluding final colon. */
typedef struct {
    const uint8_t *data;
    size_t length;
    size_t offset;
} esp8266_header_cursor_t;

/* Consume one exact delimiter if present. */
static bool esp8266_header_expect(esp8266_header_cursor_t *cursor, uint8_t byte)
{
    if (cursor->offset == cursor->length || cursor->data[cursor->offset] != byte) {
        return false;
    }
    ++cursor->offset;
    return true;
}

/* Read a nonempty decimal field, with independent digit and numeric limits. */
static bool esp8266_header_decimal(
    esp8266_header_cursor_t *cursor,
    uint32_t maximum,
    size_t max_digits,
    uint32_t *value
)
{
    uint32_t result = 0u;
    size_t digits = 0u;
    while (cursor->offset < cursor->length) {
        const uint8_t byte = cursor->data[cursor->offset];
        if (byte < UINT8_C(0x30) || byte > UINT8_C(0x39)) {
            break;
        }
        if (digits == max_digits ||
            esp8266_parser_decimal_step(&result, maximum, byte) != ESP8266_DECIMAL_OK) {
            return false;
        }
        ++digits;
        ++cursor->offset;
    }
    if (!digits) {
        return false;
    }
    *value = result;
    return true;
}

/* Accept only lexical IP octets; semantic IPv4/IPv6 decoding is separate. */
static bool esp8266_header_address_byte(uint8_t byte)
{
    return (byte >= UINT8_C(0x30) && byte <= UINT8_C(0x39)) ||
        (byte >= UINT8_C(0x41) && byte <= UINT8_C(0x46)) ||
        (byte >= UINT8_C(0x61) && byte <= UINT8_C(0x66)) ||
        byte == (uint8_t)'.' || byte == (uint8_t)':';
}

/* Read a bounded quoted address and port, returning a borrowed text span. */
static bool esp8266_header_remote(
    esp8266_header_cursor_t *cursor,
    esp8266_ipd_result_t *result
)
{
    if (!esp8266_header_expect(cursor, (uint8_t)',') ||
        !esp8266_header_expect(cursor, (uint8_t)'"')) {
        return false;
    }
    const size_t start = cursor->offset;
    while (cursor->offset < cursor->length &&
           esp8266_header_address_byte(cursor->data[cursor->offset])) {
        if (cursor->offset - start == ESP8266_IPD_ADDRESS_MAX) {
            return false;
        }
        ++cursor->offset;
    }
    const size_t length = cursor->offset - start;
    uint32_t port = 0u;
    if (!length || !esp8266_header_expect(cursor, (uint8_t)'"') ||
        !esp8266_header_expect(cursor, (uint8_t)',') ||
        !esp8266_header_decimal(cursor, UINT16_MAX, 5u, &port)) {
        return false;
    }
    result->remote_ip = (esp8266_const_buffer_t){.data = &cursor->data[start], .length = length};
    result->remote_port = (uint16_t)port;
    return true;
}

/* Validate exactly one explicitly selected grammar, not alternative interpretations. */
static bool esp8266_header_ipd_decode(
    esp8266_header_cursor_t *cursor,
    const esp8266_ipd_grammar_t *grammar,
    esp8266_ipd_result_t *result
)
{
    if (!esp8266_header_expect(cursor, (uint8_t)',')) {
        return false;
    }
    if (grammar->multiple) {
        uint32_t link = 0u;
        if (!esp8266_header_decimal(cursor, grammar->max_link_id, 5u, &link) ||
            !esp8266_header_expect(cursor, (uint8_t)',')) {
            return false;
        }
        result->link_id = (esp8266_link_id_t)link;
    }
    if (!esp8266_header_decimal(cursor, grammar->max_frame_length, 10u, &result->length)) {
        return false;
    }
    if (grammar->remote_info && !esp8266_header_remote(cursor, result)) {
        return false;
    }
    return cursor->offset == cursor->length;
}

/* Framing loss must never publish partially decoded metadata. */
static esp8266_ipd_result_t esp8266_ipd_lose(
    esp8266_parser_context_t *parser,
    esp8266_parse_kind_t kind
)
{
    (void)esp8266_parser_lose(parser, kind);
    return (esp8266_ipd_result_t){.kind = kind};
}

/* Commit the exact binary boundary only after successful full-header decoding. */
static esp8266_ipd_result_t esp8266_ipd_finish(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_ipd_grammar_t *grammar
)
{
    esp8266_header_cursor_t cursor = {
        .data = line->data, .length = parser->line_length, .offset = ESP8266_IPD_PREFIX_LENGTH
    };
    esp8266_ipd_result_t result = {0};
    if (!esp8266_header_ipd_decode(&cursor, grammar, &result)) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    parser->frame_length = result.length;
    parser->frame_remaining = result.length;
    parser->line_length = 0u;
    parser->header_quoted = false;
    parser->state = result.length ? ESP8266_PARSER_BINARY : ESP8266_PARSER_TEXT;
    if (!result.length) {
        parser->frame_deadline_valid = false;
        parser->frame_deadline_ms = 0u;
    }
    result.kind = ESP8266_PARSE_FRAME_START;
    return result;
}

/* =========================================================================
 * Internal P04: esp8266_parser_ipd_step
 * ========================================================================= */

esp8266_ipd_result_t esp8266_parser_ipd_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_ipd_grammar_t *grammar,
    uint8_t byte
)
{
    if (!parser || !line || !line->data || !line->capacity || !grammar) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->state != ESP8266_PARSER_HEADER) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (parser->line_length < ESP8266_IPD_PREFIX_LENGTH ||
        parser->line_length > line->capacity || parser->cr_pending ||
        parser->frame_remaining || parser->line_length > ESP8266_IPD_HEADER_MAX) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (!esp8266_parser_prefix(line, ESP8266_IPD_PREFIX_LENGTH, "+IPD",
                               ESP8266_IPD_PREFIX_LENGTH)) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (byte == (uint8_t)':' && !parser->header_quoted) {
        return esp8266_ipd_finish(parser, line, grammar);
    }
    if (byte < UINT8_C(0x21) || byte > UINT8_C(0x7e) ||
        (byte == (uint8_t)'"' && !grammar->remote_info)) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (parser->line_length == line->capacity ||
        parser->line_length == ESP8266_IPD_HEADER_MAX) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_LINE_OVERFLOW);
    }
    if (byte == (uint8_t)'"') {
        parser->header_quoted = !parser->header_quoted;
    }
    line->data[parser->line_length++] = byte;
    return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_MORE};
}

/* Check the known-length binary invariant without inspecting payload bytes. */
static bool esp8266_binary_valid(const esp8266_parser_context_t *parser)
{
    return parser->frame_remaining != 0u &&
        parser->frame_remaining <= parser->frame_length &&
        !parser->line_length && !parser->cr_pending && !parser->header_quoted;
}

/* =========================================================================
 * Internal P05: esp8266_parser_binary_commit
 * ========================================================================= */

esp8266_binary_result_t esp8266_parser_binary_commit(
    esp8266_parser_context_t *parser,
    size_t available
)
{
    if (!parser) {
        return (esp8266_binary_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->state != ESP8266_PARSER_BINARY &&
        parser->state != ESP8266_PARSER_DISCARD_BINARY) {
        return (esp8266_binary_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (!esp8266_binary_valid(parser)) {
        return (esp8266_binary_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }

    /* Compare before narrowing; also safe when size_t is narrower than uint32_t. */
    const size_t consumed = available > parser->frame_remaining ?
        (size_t)parser->frame_remaining : available;
    parser->frame_remaining -= (uint32_t)consumed;
    if (parser->frame_remaining) {
        return (esp8266_binary_result_t){.consumed = consumed, .kind = ESP8266_PARSE_MORE};
    }

    parser->frame_length = 0u;
    parser->frame_deadline_ms = 0u;
    parser->frame_deadline_valid = false;
    parser->state = ESP8266_PARSER_TEXT;
    return (esp8266_binary_result_t){.consumed = consumed, .kind = ESP8266_PARSE_FRAME_END};
}

/* =========================================================================
 * Internal P05: esp8266_parser_binary_discard
 * ========================================================================= */

esp8266_status_t esp8266_parser_binary_discard(esp8266_parser_context_t *parser)
{
    if (!parser) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if ((parser->state != ESP8266_PARSER_BINARY &&
         parser->state != ESP8266_PARSER_DISCARD_BINARY) || !esp8266_binary_valid(parser)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    parser->state = ESP8266_PARSER_DISCARD_BINARY;
    return ESP8266_OK;
}

#if ESP8266_ENABLE_PASSIVE_RX
/* P06 retained header bounds exclude the terminal LF or comma. */
enum {
    ESP8266_PENDING_HEADER_MAX = 21,
    ESP8266_RECVDATA_PREFIX_LENGTH = sizeof("+CIPRECVDATA") - 1u,
    ESP8266_RECVDATA_HEADER_MAX = 77
};

/* Restore a complete header boundary with no outstanding binary payload. */
static void esp8266_header_complete_empty(esp8266_parser_context_t *parser)
{
    parser->line_length = 0u;
    parser->frame_length = 0u;
    parser->frame_remaining = 0u;
    parser->frame_deadline_ms = 0u;
    parser->frame_deadline_valid = false;
    parser->cr_pending = false;
    parser->header_quoted = false;
    parser->state = ESP8266_PARSER_TEXT;
}

/* Decode only the notification grammar; never establish a payload frame. */
static esp8266_ipd_result_t esp8266_pending_finish(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_pending_grammar_t *grammar,
    uint8_t byte
)
{
    const esp8266_ipd_grammar_t fields = {
        .max_frame_length = grammar->max_pending_length,
        .max_link_id = grammar->max_link_id, .multiple = grammar->multiple
    };
    esp8266_header_cursor_t cursor = {
        .data = line->data, .length = parser->line_length, .offset = ESP8266_IPD_PREFIX_LENGTH
    };
    esp8266_ipd_result_t result = {0};
    if (byte != (uint8_t)'\n' || !esp8266_header_ipd_decode(&cursor, &fields, &result)) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    esp8266_header_complete_empty(parser);
    result.kind = ESP8266_PARSE_PENDING_DATA;
    return result;
}

/* =========================================================================
 * Internal P06: esp8266_parser_pending_step
 * ========================================================================= */

esp8266_ipd_result_t esp8266_parser_pending_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_pending_grammar_t *grammar,
    uint8_t byte
)
{
    if (!parser || !line || !line->data || !line->capacity || !grammar) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->state != ESP8266_PARSER_HEADER) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (parser->line_length < ESP8266_IPD_PREFIX_LENGTH ||
        parser->line_length > line->capacity || parser->header_quoted ||
        parser->frame_remaining || parser->line_length > ESP8266_PENDING_HEADER_MAX) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (!esp8266_parser_prefix(line, ESP8266_IPD_PREFIX_LENGTH, "+IPD",
                               ESP8266_IPD_PREFIX_LENGTH)) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (parser->cr_pending) {
        return esp8266_pending_finish(parser, line, grammar, byte);
    }
    if (byte == (uint8_t)'\r') {
        parser->cr_pending = true;
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_MORE};
    }
    if (byte != (uint8_t)',' && (byte < UINT8_C(0x30) || byte > UINT8_C(0x39))) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (parser->line_length == line->capacity ||
        parser->line_length == ESP8266_PENDING_HEADER_MAX) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_LINE_OVERFLOW);
    }
    line->data[parser->line_length++] = byte;
    return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_MORE};
}

/* Decode the response fields only at the qualified final comma. */
static esp8266_ipd_result_t esp8266_recvdata_finish(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_recvdata_grammar_t *grammar
)
{
    esp8266_header_cursor_t cursor = {
        .data = line->data, .length = parser->line_length,
        .offset = ESP8266_RECVDATA_PREFIX_LENGTH
    };
    esp8266_ipd_result_t result = {.link_id = grammar->link_id};
    if (!esp8266_header_expect(&cursor, (uint8_t)':') ||
        !esp8266_header_decimal(&cursor, grammar->max_actual_length, 10u, &result.length) ||
        (grammar->remote_info && !esp8266_header_remote(&cursor, &result)) ||
        cursor.offset != cursor.length) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (!result.length) {
        esp8266_header_complete_empty(parser);
    } else {
        parser->line_length = 0u;
        parser->header_quoted = false;
        parser->frame_length = result.length;
        parser->frame_remaining = result.length;
        parser->state = ESP8266_PARSER_BINARY;
    }
    result.kind = ESP8266_PARSE_FRAME_START;
    return result;
}

/* A qualified remote header has two stored commas; commas inside IP are invalid. */
static bool esp8266_recvdata_final_comma(
    const esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_recvdata_grammar_t *grammar
)
{
    if (!grammar->remote_info) {
        return true;
    }
    size_t commas = 0u;
    for (size_t i = ESP8266_RECVDATA_PREFIX_LENGTH; i < parser->line_length; ++i) {
        if (line->data[i] == (uint8_t)',') {
            ++commas;
        }
    }
    return commas >= 2u;
}

/* Reject delimiter ambiguity; only quoted IP may contain additional colons. */
static bool esp8266_recvdata_byte_valid(
    const esp8266_parser_context_t *parser,
    const esp8266_recvdata_grammar_t *grammar,
    uint8_t byte
)
{
    if (parser->line_length == ESP8266_RECVDATA_PREFIX_LENGTH) {
        return byte == (uint8_t)':';
    }
    if (parser->header_quoted) {
        return byte == (uint8_t)'"' || esp8266_header_address_byte(byte);
    }
    return (byte >= UINT8_C(0x30) && byte <= UINT8_C(0x39)) ||
        byte == (uint8_t)',' || (grammar->remote_info && byte == (uint8_t)'"');
}

/* =========================================================================
 * Internal P06: esp8266_parser_recvdata_step
 * ========================================================================= */

esp8266_ipd_result_t esp8266_parser_recvdata_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_recvdata_grammar_t *grammar,
    uint8_t byte
)
{
    if (!parser || !line || !line->data || !line->capacity || !grammar) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (parser->state != ESP8266_PARSER_HEADER) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (parser->line_length < ESP8266_RECVDATA_PREFIX_LENGTH ||
        parser->line_length > line->capacity || parser->cr_pending ||
        parser->frame_remaining || parser->line_length > ESP8266_RECVDATA_HEADER_MAX) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (!esp8266_parser_prefix(line, ESP8266_RECVDATA_PREFIX_LENGTH, "+CIPRECVDATA",
                               ESP8266_RECVDATA_PREFIX_LENGTH)) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_BLOCKED};
    }
    if (!grammar->response_expected) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (!grammar->max_actual_length || grammar->max_actual_length > INT32_MAX) {
        return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    if (!esp8266_recvdata_byte_valid(parser, grammar, byte)) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
    if (byte == (uint8_t)',' && !parser->header_quoted &&
        esp8266_recvdata_final_comma(parser, line, grammar)) {
        return esp8266_recvdata_finish(parser, line, grammar);
    }
    if (parser->line_length == line->capacity ||
        parser->line_length == ESP8266_RECVDATA_HEADER_MAX) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_LINE_OVERFLOW);
    }
    if (byte == (uint8_t)'"') {
        parser->header_quoted = !parser->header_quoted;
    }
    line->data[parser->line_length++] = byte;
    return (esp8266_ipd_result_t){.kind = ESP8266_PARSE_MORE};
}

#endif

/* =========================================================================
 * Internal P07: esp8266_parser_frame_arm
 * ========================================================================= */

esp8266_status_t esp8266_parser_frame_arm(
    esp8266_parser_context_t *parser,
    esp8266_time_t now,
    uint32_t interval_ms
)
{
    if (!parser || !interval_ms || interval_ms > ESP8266_INTERVAL_MAX) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (parser->state != ESP8266_PARSER_HEADER || parser->frame_deadline_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    parser->frame_deadline_ms = (esp8266_time_t)(now + interval_ms);
    parser->frame_deadline_valid = true;

    return ESP8266_OK;
}

/* =========================================================================
 * Internal P07: esp8266_parser_guard
 * ========================================================================= */

esp8266_status_t esp8266_parser_guard(
    esp8266_parser_context_t *parser,
    esp8266_time_t now,
    bool stream_lost
)
{
    if (!parser) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (parser->state == ESP8266_PARSER_LOST) {
        return ESP8266_ERROR_SYNC_LOST;
    }
    if (stream_lost) {
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return ESP8266_ERROR_DATA_LOSS;
    }
    if (parser->frame_deadline_valid &&
        (uint32_t)(now - parser->frame_deadline_ms) <= ESP8266_INTERVAL_MAX) {
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return ESP8266_ERROR_TIMEOUT;
    }

    return ESP8266_OK;
}

/* Map a consumed framing result to the driver's error domain. */
static esp8266_status_t esp8266_dispatch_status(esp8266_parse_kind_t kind)
{
    switch (kind) {
    case ESP8266_PARSE_LINE_OVERFLOW:
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    case ESP8266_PARSE_FRAMING_ERROR:
        return ESP8266_ERROR_PARSER;
    case ESP8266_PARSE_BLOCKED:
    case ESP8266_PARSE_INVALID_ARG:
        return ESP8266_ERROR_INVALID_STATE;
    default:
        return ESP8266_OK;
    }
}

#if ESP8266_ENABLE_NETWORK
/* Dispatch only a known prefix under explicitly qualified grammar. */
static esp8266_ipd_result_t esp8266_dispatch_header(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_dispatch_input_t *input,
    uint8_t byte
)
{
#if ESP8266_ENABLE_PASSIVE_RX
    if (parser->line_length >= ESP8266_RECVDATA_PREFIX_LENGTH &&
        esp8266_parser_prefix(line, ESP8266_RECVDATA_PREFIX_LENGTH, "+CIPRECVDATA",
                               ESP8266_RECVDATA_PREFIX_LENGTH)) {
        return esp8266_parser_recvdata_step(parser, line, &input->recvdata, byte);
    }
#else
    /* Keep prefix recognition, but never authorize a passive binary response. */
    if (parser->line_length < ESP8266_IPD_PREFIX_LENGTH ||
        !esp8266_parser_prefix(line, ESP8266_IPD_PREFIX_LENGTH, "+IPD",
                               ESP8266_IPD_PREFIX_LENGTH)) {
        return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
    }
#endif
    if (input->ipd_mode == ESP8266_DISPATCH_IPD_ACTIVE) {
        return esp8266_parser_ipd_step(parser, line, &input->active, byte);
    }
#if ESP8266_ENABLE_PASSIVE_RX
    if (input->ipd_mode == ESP8266_DISPATCH_IPD_PASSIVE) {
        return esp8266_parser_pending_step(parser, line, &input->passive, byte);
    }
#endif
    return esp8266_ipd_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
}

#endif

/* Account for one consumed octet, never for a rejected primitive input. */
static void esp8266_dispatch_account(
    esp8266_parser_context_t *parser,
    esp8266_dispatch_result_t *result
)
{
    result->status = esp8266_dispatch_status(result->kind);
    if (result->kind == ESP8266_PARSE_BLOCKED ||
        result->kind == ESP8266_PARSE_INVALID_ARG) {
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return;
    }
    ++parser->chunk_offset;
    result->consumed = 1u;
}

/* Dispatch a text or header octet, arm a new header deadline immediately. */
static esp8266_dispatch_result_t esp8266_dispatch_octet(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_dispatch_input_t *input,
    uint8_t byte
)
{
    esp8266_dispatch_result_t result = {0};
    if (parser->state == ESP8266_PARSER_TEXT) {
        const esp8266_parse_result_t text =
            esp8266_parser_text_step(parser, line, byte, input->prompt_expected);
        result.kind = text.kind;
        if (text.kind == ESP8266_PARSE_LINE) {
            result.bytes = (esp8266_const_buffer_t){.data = line->data, .length = text.length};
        }
        if (text.kind == ESP8266_PARSE_HEADER) {
            const esp8266_status_t status =
                esp8266_parser_frame_arm(parser, input->now, input->frame_ms);
            if (status != ESP8266_OK) {
                (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
                result.kind = ESP8266_PARSE_FRAMING_ERROR;
            } else {
                result.kind = ESP8266_PARSE_MORE;
            }
        }
    } else {
#if ESP8266_ENABLE_NETWORK
        result.header = esp8266_dispatch_header(parser, line, input, byte);
        result.kind = result.header.kind;
#else
        /* A text-only build cannot authorize a data-bearing header. */
        result.kind = esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR).kind;
#endif
    }
    esp8266_dispatch_account(parser, &result);
    return result;
}

#if ESP8266_ENABLE_NETWORK
/* Offer a bounded prefix, or commit a previously selected exact discard. */
static esp8266_dispatch_result_t esp8266_dispatch_binary(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *rx,
    size_t available
)
{
    if (!esp8266_binary_valid(parser)) {
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return (esp8266_dispatch_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    const size_t count = available > parser->frame_remaining ?
        (size_t)parser->frame_remaining : available;
    if (parser->state == ESP8266_PARSER_BINARY) {
        return (esp8266_dispatch_result_t){
            .bytes = {.data = rx->data + parser->chunk_offset, .length = count},
            .kind = ESP8266_PARSE_PAYLOAD
        };
    }
    const esp8266_binary_result_t result = esp8266_parser_binary_commit(parser, count);
    parser->chunk_offset += result.consumed;
    return (esp8266_dispatch_result_t){.consumed = result.consumed, .kind = result.kind};
}

#endif

/* =========================================================================
 * Internal P08: esp8266_parser_dispatch
 * ========================================================================= */

esp8266_dispatch_result_t esp8266_parser_dispatch(
    esp8266_parser_context_t *parser,
    const esp8266_workspace_t *workspace,
    const esp8266_dispatch_input_t *input
)
{
    if (!parser || !workspace || !input || !workspace->line.data ||
        !workspace->line.capacity || !workspace->rx_chunk.data ||
        !workspace->rx_chunk.capacity || !input->frame_ms ||
        input->frame_ms > ESP8266_INTERVAL_MAX) {
        return (esp8266_dispatch_result_t){.status = ESP8266_ERROR_INVALID_ARG};
    }
    const esp8266_status_t status =
        esp8266_parser_guard(parser, input->now, input->stream_lost);
    if (status != ESP8266_OK) {
        return (esp8266_dispatch_result_t){.status = status};
    }
    if (parser->chunk_offset > parser->chunk_length ||
        parser->chunk_length > workspace->rx_chunk.capacity ||
        parser->line_length > workspace->line.capacity ||
        (unsigned int)parser->state > (unsigned int)ESP8266_PARSER_DISCARD_BINARY) {
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return (esp8266_dispatch_result_t){.status = ESP8266_ERROR_INVALID_STATE};
    }
    size_t available = parser->chunk_length - parser->chunk_offset;
    if (available > input->max_bytes) {
        available = input->max_bytes;
    }
    if (!available) {
        return (esp8266_dispatch_result_t){.status = ESP8266_ERROR_NO_DATA};
    }
    if (parser->state == ESP8266_PARSER_BINARY ||
        parser->state == ESP8266_PARSER_DISCARD_BINARY) {
#if ESP8266_ENABLE_NETWORK
        return esp8266_dispatch_binary(parser, &workspace->rx_chunk, available);
#else
        (void)esp8266_parser_lose(parser, ESP8266_PARSE_FRAMING_ERROR);
        return (esp8266_dispatch_result_t){.status = ESP8266_ERROR_PARSER,
                                          .kind = ESP8266_PARSE_FRAMING_ERROR};
#endif
    }
    return esp8266_dispatch_octet(parser, &workspace->line, input,
                                  workspace->rx_chunk.data[parser->chunk_offset]);
}

/* =========================================================================
 * Internal P08: esp8266_parser_dispatch_commit
 * ========================================================================= */

esp8266_binary_result_t esp8266_parser_dispatch_commit(
    esp8266_parser_context_t *parser,
    const esp8266_dispatch_result_t *offer,
    size_t accepted
)
{
#if ESP8266_ENABLE_NETWORK
    if (!parser || !offer || offer->status != ESP8266_OK ||
        offer->kind != ESP8266_PARSE_PAYLOAD || !offer->bytes.data ||
        !offer->bytes.length || accepted > offer->bytes.length ||
        parser->state != ESP8266_PARSER_BINARY ||
        parser->chunk_offset > parser->chunk_length ||
        offer->bytes.length > parser->chunk_length - parser->chunk_offset ||
        offer->bytes.length > parser->frame_remaining) {
        return (esp8266_binary_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
    }
    const esp8266_binary_result_t result = esp8266_parser_binary_commit(parser, accepted);
    parser->chunk_offset += result.consumed;
    return result;
#else
    (void)parser;
    (void)offer;
    (void)accepted;
    return (esp8266_binary_result_t){.kind = ESP8266_PARSE_INVALID_ARG};
#endif
}
