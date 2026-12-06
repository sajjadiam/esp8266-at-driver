/** @file test_parser_text.c
 * @brief P01 framing, fragmentation and fail-closed boundaries.
 */
#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Check one exact parser result. */
static void test_step(esp8266_parser_context_t *parser, const esp8266_buffer_t *line,
                      uint8_t byte, esp8266_parse_kind_t expected)
{
    const esp8266_parse_result_t result = esp8266_parser_text_step(parser, line, byte, false);
    assert(result.kind == expected);
    if (expected != ESP8266_PARSE_LINE && expected != ESP8266_PARSE_HEADER) {
        assert(result.length == 0u);
    }
}

/* Exhaust all chunk partitions of a short transcript. */
static void test_partitions(void)
{
    static const uint8_t input[] = "\r\nOK\r\nE\r\n";
    enum { INPUT_LENGTH = sizeof(input) - 1u };
    const unsigned int partitions = 1u << (INPUT_LENGTH - 1u);
    for (unsigned int mask = 0u; mask < partitions; ++mask) {
        uint8_t memory[4] = {0xa5u, 0u, 0u, 0x5au};
        const esp8266_buffer_t line = {&memory[1], 2u};
        esp8266_parser_context_t parser = {0};
        size_t start = 0u;
        size_t tokens = 0u;
        for (size_t end = 1u; end <= INPUT_LENGTH; ++end) {
            if (end != INPUT_LENGTH && !(mask & (1u << (end - 1u)))) {
                continue;
            }
            for (size_t i = start; i < end; ++i) {
                const esp8266_parse_result_t result =
                    esp8266_parser_text_step(&parser, &line, input[i], false);
                if (i == 5u || i == 8u) {
                    const size_t length = i == 5u ? 2u : 1u;
                    assert(result.kind == ESP8266_PARSE_LINE && result.length == length);
                    assert(memcmp(line.data, i == 5u ? "OK" : "E", length) == 0);
                    ++tokens;
                } else {
                    assert(result.kind == ESP8266_PARSE_MORE && !result.length);
                }
            }
            start = end;
            assert(memory[0] == 0xa5u && memory[3] == 0x5au);
        }
        assert(tokens == 2u && !parser.line_length && !parser.cr_pending);
        assert(parser.state == ESP8266_PARSER_TEXT);
    }
    printf("%u exhaustive chunk partitions\n", partitions);
}

/* Full line fits; CR/LF require no storage. Overflow is sticky. */
static void test_capacity(void)
{
    for (size_t capacity = 1u; capacity <= 32u; ++capacity) {
        uint8_t memory[34];
        memset(memory, 0xa5, sizeof(memory));
        const esp8266_buffer_t line = {&memory[1], capacity};
        esp8266_parser_context_t parser = {0};
        for (size_t i = 0u; i < capacity; ++i) {
            test_step(&parser, &line, (uint8_t)'X', ESP8266_PARSE_MORE);
        }
        test_step(&parser, &line, (uint8_t)'\r', ESP8266_PARSE_MORE);
        assert(parser.line_length == capacity && parser.cr_pending);
        const esp8266_parse_result_t result =
            esp8266_parser_text_step(&parser, &line, (uint8_t)'\n', false);
        assert(result.kind == ESP8266_PARSE_LINE && result.length == capacity);
        for (size_t i = 0u; i < capacity; ++i) {
            assert(line.data[i] == (uint8_t)'X');
            test_step(&parser, &line, (uint8_t)'Y', ESP8266_PARSE_MORE);
        }
        test_step(&parser, &line, (uint8_t)'Z', ESP8266_PARSE_LINE_OVERFLOW);
        assert(parser.state == ESP8266_PARSER_LOST);
        assert(memory[0] == 0xa5u && memory[capacity + 1u] == 0xa5u);
        assert(line.data[capacity - 1u] == (uint8_t)'Y');
    }
}

/* Independently enumerate the accepted text octets, at start and after CR. */
static void test_octets(void)
{
    uint8_t data[2];
    const esp8266_buffer_t line = {data, sizeof(data)};
    for (unsigned int i = 0u; i < 256u; ++i) {
        esp8266_parser_context_t parser = {0};
        const bool valid = i == 9u || i == 13u ||
            (i >= 32u && i != 127u && i != 62u);
        test_step(&parser, &line, (uint8_t)i,
                  valid ? ESP8266_PARSE_MORE : ESP8266_PARSE_FRAMING_ERROR);
        assert(parser.state == (valid ? ESP8266_PARSER_TEXT : ESP8266_PARSER_LOST));
        assert(parser.cr_pending == (i == 13u));
    }
    for (unsigned int i = 0u; i < 256u; ++i) {
        esp8266_parser_context_t parser = {0};
        test_step(&parser, &line, (uint8_t)'\r', ESP8266_PARSE_MORE);
        test_step(&parser, &line, (uint8_t)i,
                  i == 10u ? ESP8266_PARSE_MORE : ESP8266_PARSE_FRAMING_ERROR);
        assert(parser.state == (i == 10u ? ESP8266_PARSER_TEXT : ESP8266_PARSER_LOST));
    }
}

/* Verify all 256 octets are non-consuming outside TEXT. */
static void test_blocked(esp8266_parser_context_t *parser, const esp8266_buffer_t *line)
{
    unsigned char before[sizeof(*parser)];
    memcpy(before, parser, sizeof(before));
    uint8_t data[32];
    assert(line->capacity <= sizeof(data));
    memcpy(data, line->data, line->capacity);
    for (unsigned int i = 0u; i < 256u; ++i) {
        test_step(parser, line, (uint8_t)i, ESP8266_PARSE_BLOCKED);
        assert(memcmp(before, parser, sizeof(before)) == 0);
        assert(memcmp(data, line->data, line->capacity) == 0);
    }
}

/* Prefix guard stops before any delimiter, even in network-disabled builds. */
static void test_headers(void)
{
    const char *const prefixes[] = {"+IPD", "+CIPRECVDATA"};
    uint8_t data[32] = {0};
    const esp8266_buffer_t line = {data, sizeof(data)};
    for (size_t i = 0u; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        const size_t length = strlen(prefixes[i]);
        esp8266_parser_context_t parser = {0};
        for (size_t j = 0u; j < length; ++j) {
            const esp8266_parse_result_t result = esp8266_parser_text_step(
                &parser, &line, (uint8_t)prefixes[i][j], false);
            assert(result.kind == (j + 1u == length ? ESP8266_PARSE_HEADER : ESP8266_PARSE_MORE));
            assert(result.length == (j + 1u == length ? length : 0u));
        }
        assert(parser.state == ESP8266_PARSER_HEADER && parser.line_length == length);
        assert(memcmp(data, prefixes[i], length) == 0);
        test_blocked(&parser, &line);
    }
    for (unsigned int i = ESP8266_PARSER_BINARY; i <= ESP8266_PARSER_LOST; ++i) {
        esp8266_parser_context_t parser = {.state = (esp8266_parser_state_t)i};
        test_blocked(&parser, &line);
    }
}

/* Non-prefix colon/comma and non-leading '>' remain opaque text. */
static void test_opaque(void)
{
    static const uint8_t input[] = "AT+GMR\r\n+IPX:1,2>\r\nX+IPD\r\n";
    static const char *const expected[] = {"AT+GMR", "+IPX:1,2>", "X+IPD"};
    uint8_t memory[32];
    const esp8266_buffer_t line = {memory, sizeof(memory)};
    esp8266_parser_context_t parser = {0};
    size_t tokens = 0u;
    for (size_t i = 0u; i < sizeof(input) - 1u; ++i) {
        const esp8266_parse_result_t result = esp8266_parser_text_step(&parser, &line, input[i], false);
        if (result.kind == ESP8266_PARSE_LINE) {
            assert(tokens < sizeof(expected) / sizeof(expected[0]));
            assert(result.length == strlen(expected[tokens]));
            assert(memcmp(memory, expected[tokens], result.length) == 0);
            ++tokens;
        } else {
            assert(result.kind == ESP8266_PARSE_MORE);
        }
    }
    assert(tokens == 3u);
}

/* Isolated instances and invalid descriptors. */
static void test_instances(void)
{
    uint8_t data[2][4] = {{0}};
    esp8266_parser_context_t parser[2] = {{0}, {0}};
    const esp8266_buffer_t line[] = {{data[0], 4u}, {data[1], 4u}};
    test_step(&parser[0], &line[0], (uint8_t)'\r', ESP8266_PARSE_MORE);
    test_step(&parser[1], &line[1], (uint8_t)'O', ESP8266_PARSE_MORE);
    test_step(&parser[0], &line[0], (uint8_t)'X', ESP8266_PARSE_FRAMING_ERROR);
    test_step(&parser[1], &line[1], (uint8_t)'K', ESP8266_PARSE_MORE);
    test_step(&parser[1], &line[1], (uint8_t)'\r', ESP8266_PARSE_MORE);
    test_step(&parser[1], &line[1], (uint8_t)'\n', ESP8266_PARSE_LINE);
    assert(memcmp(data[1], "OK", 2u) == 0);
    test_blocked(&parser[0], &line[0]);
    test_step(NULL, &line[1], 0u, ESP8266_PARSE_INVALID_ARG);
    test_step(&parser[1], NULL, 0u, ESP8266_PARSE_INVALID_ARG);
    const esp8266_buffer_t bad = {NULL, 4u};
    const esp8266_buffer_t empty = {data[1], 0u};
    test_step(&parser[1], &bad, 0u, ESP8266_PARSE_INVALID_ARG);
    test_step(&parser[1], &empty, 0u, ESP8266_PARSE_INVALID_ARG);
    parser[1].line_length = 5u;
    test_step(&parser[1], &line[1], 0u, ESP8266_PARSE_INVALID_ARG);
    assert(parser[1].line_length == 5u && parser[1].state == ESP8266_PARSER_TEXT);
}

int main(void)
{
    test_partitions();
    test_capacity();
    test_octets();
    test_headers();
    test_opaque();
    test_instances();
    puts("P01 text framing: PASS (32 capacities, 512 octet cases, sticky boundaries)");
    return 0;
}
