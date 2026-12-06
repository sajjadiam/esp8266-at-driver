/**
 * @file esp8266_parser.c
 * @brief Incremental text framing for a qualified normal-mode AT stream.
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
    parser->cr_pending = false;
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
