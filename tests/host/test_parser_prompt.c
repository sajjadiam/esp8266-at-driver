/** @file test_parser_prompt.c
 * @brief P02 prompt permission, framing precedence and fragmentation.
 */
#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Verify a prompt consumes one byte, without touching line storage or context. */
static void test_exact_prompt(void)
{
    uint8_t memory[] = {0xa5u, 0x5au, 0xa5u};
    const esp8266_buffer_t line = {&memory[1], 1u};
    esp8266_parser_context_t parser = {.chunk_length = 3u, .chunk_offset = 1u};
    unsigned char before[sizeof(parser)];
    memcpy(before, &parser, sizeof(before));
    const esp8266_parse_result_t result =
        esp8266_parser_text_step(&parser, &line, (uint8_t)'>', true);
    assert(result.kind == ESP8266_PARSE_PROMPT && result.length == 0u);
    assert(memcmp(before, &parser, sizeof(before)) == 0);
    assert(memory[0] == 0xa5u && memory[1] == 0x5au && memory[2] == 0xa5u);

    /* Dispatcher revokes permission immediately after the first token. */
    assert(esp8266_parser_text_step(&parser, &line, (uint8_t)'>', false).kind ==
           ESP8266_PARSE_FRAMING_ERROR);
    assert(parser.state == ESP8266_PARSER_LOST);
    assert(esp8266_parser_text_step(&parser, &line, (uint8_t)'>', true).kind ==
           ESP8266_PARSE_BLOCKED);
}

/* Independently derive the result for all text octets at a valid boundary. */
static esp8266_parse_kind_t test_expected_octet(unsigned int byte, bool permitted)
{
    if (byte == 62u) {
        return permitted ? ESP8266_PARSE_PROMPT : ESP8266_PARSE_FRAMING_ERROR;
    }
    if (byte == 9u || byte == 13u || (byte >= 32u && byte != 127u)) {
        return ESP8266_PARSE_MORE;
    }
    return ESP8266_PARSE_FRAMING_ERROR;
}

/* Permission changes recognition of exactly one octet at the empty boundary. */
static void test_octets(void)
{
    for (unsigned int permit = 0u; permit < 2u; ++permit) {
        for (unsigned int byte = 0u; byte < 256u; ++byte) {
            uint8_t data = 0xa5u;
            const esp8266_buffer_t line = {&data, 1u};
            esp8266_parser_context_t parser = {0};
            const esp8266_parse_result_t result = esp8266_parser_text_step(
                &parser, &line, (uint8_t)byte, permit != 0u);
            const esp8266_parse_kind_t expected = test_expected_octet(byte, permit != 0u);
            assert(result.kind == expected && !result.length);
            assert(parser.state == (expected == ESP8266_PARSE_FRAMING_ERROR ?
                   ESP8266_PARSER_LOST : ESP8266_PARSER_TEXT));
            const bool stored = expected == ESP8266_PARSE_MORE && byte != 13u;
            assert(parser.line_length == (stored ? 1u : 0u));
            assert(data == (stored ? (uint8_t)byte : 0xa5u));
            assert(parser.cr_pending == (byte == 13u));
        }
    }
}

/* Derive '>' classification from boundary geometry, not parser implementation. */
static esp8266_parse_kind_t test_expected_geometry(
    esp8266_parser_state_t state,
    size_t length,
    bool cr_pending,
    bool permitted
)
{
    if (state != ESP8266_PARSER_TEXT) {
        return ESP8266_PARSE_BLOCKED;
    }
    if (length > 2u) {
        return ESP8266_PARSE_INVALID_ARG;
    }
    if (cr_pending) {
        return ESP8266_PARSE_FRAMING_ERROR;
    }
    if (length == 0u) {
        return permitted ? ESP8266_PARSE_PROMPT : ESP8266_PARSE_FRAMING_ERROR;
    }
    return length == 2u ? ESP8266_PARSE_LINE_OVERFLOW : ESP8266_PARSE_MORE;
}

/* Check one geometry and require non-consuming paths to preserve all bytes. */
static void test_geometry_case(
    esp8266_parser_state_t state,
    size_t length,
    bool cr_pending,
    bool permitted
)
{
    uint8_t memory[] = {0xa5u, 'X', 'Y', 0x5au};
    const esp8266_buffer_t line = {&memory[1], 2u};
    esp8266_parser_context_t parser = {
        .state = state, .line_length = length, .cr_pending = cr_pending
    };
    unsigned char before[sizeof(parser)];
    memcpy(before, &parser, sizeof(before));
    const esp8266_parse_result_t result =
        esp8266_parser_text_step(&parser, &line, (uint8_t)'>', permitted);
    const esp8266_parse_kind_t expected =
        test_expected_geometry(state, length, cr_pending, permitted);
    assert(result.kind == expected && result.length == 0u);
    assert(memory[0] == 0xa5u && memory[3] == 0x5au && memory[1] == 'X');
    if (expected == ESP8266_PARSE_MORE) {
        assert(memory[2] == '>' && parser.line_length == 2u);
    } else {
        assert(memory[2] == 'Y');
    }
    if (expected == ESP8266_PARSE_BLOCKED || expected == ESP8266_PARSE_INVALID_ARG ||
        expected == ESP8266_PARSE_PROMPT) {
        assert(memcmp(before, &parser, sizeof(before)) == 0);
    }
    if (expected == ESP8266_PARSE_FRAMING_ERROR || expected == ESP8266_PARSE_LINE_OVERFLOW) {
        assert(parser.state == ESP8266_PARSER_LOST && !parser.cr_pending);
    }
}

/* Five states, four lengths, two CR states, two permission states. */
static void test_geometries(void)
{
    for (unsigned int state = ESP8266_PARSER_TEXT; state <= ESP8266_PARSER_LOST; ++state) {
        for (size_t length = 0u; length < 4u; ++length) {
            for (unsigned int flags = 0u; flags < 4u; ++flags) {
                test_geometry_case((esp8266_parser_state_t)state, length,
                                   (flags & 1u) != 0u, (flags & 2u) != 0u);
            }
        }
    }
}

/* Model immediate dispatch: OK arms permission, prompt consumes it. */
static void test_transcript_partition(unsigned int mask)
{
    static const uint8_t input[] = "\r\nOK\r\n>\r\n";
    const size_t length = sizeof(input) - 1u;
    uint8_t data[2] = {0};
    const esp8266_buffer_t line = {data, sizeof(data)};
    esp8266_parser_context_t parser = {0};
    bool permitted = false;
    size_t start = 0u;
    unsigned int lines = 0u;
    unsigned int prompts = 0u;
    for (size_t end = 1u; end <= length; ++end) {
        if (end != length && !(mask & (1u << (end - 1u)))) {
            continue;
        }
        for (size_t i = start; i < end; ++i) {
            const esp8266_parse_result_t result = esp8266_parser_text_step(
                &parser, &line, input[i], permitted);
            assert(result.kind == (i == 5u ? ESP8266_PARSE_LINE :
                   i == 6u ? ESP8266_PARSE_PROMPT : ESP8266_PARSE_MORE));
            if (result.kind == ESP8266_PARSE_LINE) {
                assert(result.length == 2u && memcmp(data, "OK", 2u) == 0);
                ++lines;
                permitted = true;
            } else if (result.kind == ESP8266_PARSE_PROMPT) {
                assert(result.length == 0u && permitted);
                ++prompts;
                permitted = false;
            }
        }
        start = end;
    }
    assert(lines == 1u && prompts == 1u && !permitted);
    assert(parser.state == ESP8266_PARSER_TEXT && !parser.line_length && !parser.cr_pending);
}

/* Guard data prefixes even with permission armed; no implicit suffix swallowing. */
static void test_prefix_and_suffix(void)
{
    const char *const prefixes[] = {"+IPD", "+CIPRECVDATA"};
    uint8_t data[16] = {0};
    const esp8266_buffer_t line = {data, sizeof(data)};
    for (size_t i = 0u; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        esp8266_parser_context_t parser = {0};
        const size_t length = strlen(prefixes[i]);
        for (size_t j = 0u; j < length; ++j) {
            const esp8266_parse_result_t result = esp8266_parser_text_step(
                &parser, &line, (uint8_t)prefixes[i][j], true);
            assert(result.kind == (j + 1u == length ? ESP8266_PARSE_HEADER : ESP8266_PARSE_MORE));
        }
        assert(esp8266_parser_text_step(&parser, &line, (uint8_t)'>', true).kind ==
               ESP8266_PARSE_BLOCKED);
    }
    esp8266_parser_context_t parser = {0};
    assert(esp8266_parser_text_step(&parser, &line, (uint8_t)'>', true).kind ==
           ESP8266_PARSE_PROMPT);
    assert(esp8266_parser_text_step(&parser, &line, (uint8_t)' ', false).kind ==
           ESP8266_PARSE_MORE);
    assert(parser.line_length == 1u && data[0] == ' ');
    assert(esp8266_parser_text_step(&parser, &line, (uint8_t)'\r', false).kind ==
           ESP8266_PARSE_MORE);
    const esp8266_parse_result_t result =
        esp8266_parser_text_step(&parser, &line, (uint8_t)'\n', false);
    assert(result.kind == ESP8266_PARSE_LINE && result.length == 1u && data[0] == ' ');
}

int main(void)
{
    test_exact_prompt();
    test_octets();
    test_geometries();
    for (unsigned int mask = 0u; mask < 256u; ++mask) {
        test_transcript_partition(mask);
    }
    test_prefix_and_suffix();
    puts("P02 prompt recognition: PASS (512 octets, 80 geometries, 256 partitions)");
    return 0;
}
