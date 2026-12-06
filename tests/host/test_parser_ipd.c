/** @file test_parser_ipd.c
 * @brief Active IPD header boundary and malformed-input tests.
 */
#include "esp8266_parser.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#define TEST_CAPACITY 80u

typedef struct {
    esp8266_parser_context_t parser;
    uint8_t bytes[TEST_CAPACITY + 2u];
    esp8266_buffer_t line;
} fixture_t;

static void esp8266_test_init(fixture_t *fixture, size_t capacity)
{
    *fixture = (fixture_t){0};
    memset(fixture->bytes, 0xa5, sizeof(fixture->bytes));
    fixture->line = (esp8266_buffer_t){.data = &fixture->bytes[1], .capacity = capacity};
}

static void esp8266_test_guard(const fixture_t *fixture)
{
    assert(fixture->bytes[0] == 0xa5u);
    for (size_t i = fixture->line.capacity + 1u; i < sizeof(fixture->bytes); ++i) {
        assert(fixture->bytes[i] == 0xa5u);
    }
}

static esp8266_ipd_result_t esp8266_test_feed(
    fixture_t *fixture,
    const esp8266_ipd_grammar_t *grammar,
    const char *input,
    size_t length
)
{
    esp8266_ipd_result_t result = {0};
    for (size_t i = 0u; i < length; ++i) {
        if (fixture->parser.state == ESP8266_PARSER_TEXT) {
            const esp8266_parse_result_t text = esp8266_parser_text_step(
                &fixture->parser, &fixture->line, (uint8_t)input[i], false);
            result.kind = text.kind;
        } else {
            result = esp8266_parser_ipd_step(
                &fixture->parser, &fixture->line, grammar, (uint8_t)input[i]);
        }
        esp8266_test_guard(fixture);
        if (result.kind != ESP8266_PARSE_MORE && result.kind != ESP8266_PARSE_HEADER) {
            assert(i + 1u == length || result.kind != ESP8266_PARSE_FRAME_START);
            return result;
        }
    }
    return result;
}

typedef struct {
    const char *input;
    const char *address;
    uint32_t length;
    uint16_t link;
    uint16_t port;
    bool multiple;
    bool remote;
} valid_case_t;

static const valid_case_t valid_cases[] = {
    {"+IPD,8:", NULL, 8u, 0u, 0u, false, false},
    {"+IPD,0:", NULL, 0u, 0u, 0u, false, false},
    {"+IPD,4,123:", NULL, 123u, 4u, 0u, true, false},
    {"+IPD,65535,4294967295:", NULL, UINT32_MAX, UINT16_MAX, 0u, true, false},
    {"+IPD,8,\"192.0.2.1\",443:", "192.0.2.1", 8u, 0u, 443u, false, true},
    {"+IPD,4,6,\"2001:db8::1\",65535:", "2001:db8::1", 6u, 4u, UINT16_MAX, true, true},
    {"+IPD,00004,0000000000,\"::\",00000:", "::", 0u, 4u, 0u, true, true},
    {"+IPD,65535,4294967295,\"ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255\",65535:",
     "ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255", UINT32_MAX, UINT16_MAX,
     UINT16_MAX, true, true}
};

static void esp8266_test_result(
    fixture_t *fixture,
    const valid_case_t *expected,
    esp8266_ipd_result_t result
)
{
    assert(result.kind == ESP8266_PARSE_FRAME_START);
    assert(result.length == expected->length);
    assert(result.link_id == expected->link);
    assert(result.remote_port == expected->port);
    assert(fixture->parser.frame_length == expected->length);
    assert(fixture->parser.frame_remaining == expected->length);
    assert(fixture->parser.state ==
           (expected->length ? ESP8266_PARSER_BINARY : ESP8266_PARSER_TEXT));
    assert(!fixture->parser.line_length && !fixture->parser.header_quoted);
    if (expected->address) {
        assert(result.remote_ip.length == strlen(expected->address));
        assert(memcmp(result.remote_ip.data, expected->address, result.remote_ip.length) == 0);
    } else {
        assert(!result.remote_ip.data && !result.remote_ip.length);
    }
    if (expected->length) {
        const esp8266_parse_result_t blocked = esp8266_parser_text_step(
            &fixture->parser, &fixture->line, (uint8_t)'O', false);
        assert(blocked.kind == ESP8266_PARSE_BLOCKED);
    }
}

static size_t esp8266_test_valid(void)
{
    size_t count = 0u;
    for (size_t i = 0u; i < sizeof(valid_cases) / sizeof(valid_cases[0]); ++i) {
        const valid_case_t *test = &valid_cases[i];
        const size_t length = strlen(test->input);
        const esp8266_ipd_grammar_t grammar = {
            .max_frame_length = test->length, .max_link_id = test->link,
            .multiple = test->multiple, .remote_info = test->remote
        };
        /* Every two-chunk split, with exact and oversized workspace. */
        for (size_t cap = length - 1u; cap <= TEST_CAPACITY; cap += TEST_CAPACITY - length + 1u) {
            for (size_t split = 0u; split < length; ++split) {
                fixture_t fixture;
                esp8266_test_init(&fixture, cap);
                const esp8266_ipd_result_t first = esp8266_test_feed(
                    &fixture, &grammar, test->input, split);
                assert(first.kind == ESP8266_PARSE_MORE || first.kind == ESP8266_PARSE_HEADER);
                const esp8266_ipd_result_t result = esp8266_test_feed(
                    &fixture, &grammar, test->input + split, length - split);
                esp8266_test_result(&fixture, test, result);
                ++count;
            }
        }
    }
    return count;
}

typedef struct {
    const char *input;
    bool multiple;
    bool remote;
} invalid_case_t;

static void esp8266_test_invalid(void)
{
    static const invalid_case_t cases[] = {
        {"+IPD:", false, false}, {"+IPD,:", false, false},
        {"+IPD,-1:", false, false}, {"+IPD,+1:", false, false},
        {"+IPD,1001:", false, false}, {"+IPD,4294967296:", false, false},
        {"+IPD,00000000000:", false, false}, {"+IPD,1,2:", false, false},
        {"+IPD,5,1:", true, false}, {"+IPD,000000,1:", true, false},
        {"+IPD,,1:", true, false}, {"+IPD,4,:", true, false},
        {"+IPD,1:", true, false}, {"+IPD,1\r\n", false, false},
        {"+IPD,1:", false, true}, {"+IPD,1,192.0.2.1,80:", false, true},
        {"+IPD,1,\"\",80:", false, true}, {"+IPD,1,\"a,b\",80:", false, true},
        {"+IPD,1,\"2001:db8::1\",65536:", false, true},
        {"+IPD,1,\"::\",000000:", false, true}, {"+IPD,1,\"::\",:", false, true},
        {"+IPD,1,\"::\",80,1:", false, true}, {"+IPD,1,\"::1,80:\r", false, true},
        {"+IPD,1,\"::\",80:", false, false},
        {"+IPD,1,\"fe80::1%1\",80:", false, true},
        {"+IPD,1,\"1111111111111111111111111111111111111111111111\",80:", false, true}
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        fixture_t fixture;
        esp8266_test_init(&fixture, TEST_CAPACITY);
        const esp8266_ipd_grammar_t grammar = {
            .max_frame_length = 1000u, .max_link_id = 4u,
            .multiple = cases[i].multiple, .remote_info = cases[i].remote
        };
        const esp8266_ipd_result_t result = esp8266_test_feed(
            &fixture, &grammar, cases[i].input, strlen(cases[i].input));
        assert(result.kind == ESP8266_PARSE_FRAMING_ERROR ||
               result.kind == ESP8266_PARSE_LINE_OVERFLOW);
        assert(!result.length && !result.remote_ip.data && !result.remote_port && !result.link_id);
        assert(fixture.parser.state == ESP8266_PARSER_LOST);
        assert(!fixture.parser.frame_remaining);
        assert(esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &grammar, ':').kind ==
               ESP8266_PARSE_BLOCKED);
    }
}

static void esp8266_test_bounds(void)
{
    const esp8266_ipd_grammar_t grammar = {.max_frame_length = UINT32_MAX, .remote_info = true};
    for (size_t capacity = 4u; capacity <= 80u; ++capacity) {
        fixture_t fixture;
        esp8266_test_init(&fixture, capacity);
        assert(esp8266_test_feed(&fixture, &grammar, "+IPD", 4u).kind == ESP8266_PARSE_HEADER);
        esp8266_ipd_result_t result = {0};
        const size_t limit = capacity < 75u ? capacity : 75u;
        for (size_t j = 4u; j <= limit; ++j) {
            result = esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &grammar, '0');
            assert(result.kind == (j == limit ? ESP8266_PARSE_LINE_OVERFLOW : ESP8266_PARSE_MORE));
            esp8266_test_guard(&fixture);
        }
        assert(fixture.parser.state == ESP8266_PARSER_LOST);
    }
    /* Every possible octet in a length field, after '+IPD,'. */
    const esp8266_ipd_grammar_t plain = {.max_frame_length = UINT32_MAX};
    for (unsigned int b = 0u; b <= 255u; ++b) {
        fixture_t fixture;
        esp8266_test_init(&fixture, TEST_CAPACITY);
        assert(esp8266_test_feed(&fixture, &plain, "+IPD,", 5u).kind == ESP8266_PARSE_MORE);
        esp8266_ipd_result_t result = esp8266_parser_ipd_step(
            &fixture.parser, &fixture.line, &plain, (uint8_t)b);
        if (result.kind == ESP8266_PARSE_MORE) {
            result = esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &plain, ':');
            if (result.kind == ESP8266_PARSE_MORE) {
                result = esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &plain, '\r');
            }
        }
        assert(result.kind == ESP8266_PARSE_FRAME_START ? b >= 48u && b <= 57u :
               (b < 48u || b > 57u) && result.kind == ESP8266_PARSE_FRAMING_ERROR);
        esp8266_test_guard(&fixture);
    }
}

/* Isolate numeric representation limits from a smaller profile limit. */
static void esp8266_test_numeric_limits(void)
{
    static const char *const invalid[] = {
        "+IPD,65536,1:", "+IPD,65535,4294967296:",
        "+IPD,65535,00000000000:"
    };
    const esp8266_ipd_grammar_t grammar = {
        .max_frame_length = UINT32_MAX, .max_link_id = UINT16_MAX, .multiple = true
    };
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        fixture_t fixture;
        esp8266_test_init(&fixture, TEST_CAPACITY);
        assert(esp8266_test_feed(&fixture, &grammar, invalid[i], strlen(invalid[i])).kind ==
               ESP8266_PARSE_FRAMING_ERROR);
        assert(fixture.parser.state == ESP8266_PARSER_LOST);
        assert(!fixture.parser.frame_remaining);
    }
}

static void esp8266_test_reject(void)
{
    fixture_t fixture;
    esp8266_test_init(&fixture, TEST_CAPACITY);
    const esp8266_ipd_grammar_t grammar = {0};
    assert(esp8266_parser_ipd_step(NULL, &fixture.line, &grammar, ',').kind ==
           ESP8266_PARSE_INVALID_ARG);
    assert(esp8266_parser_ipd_step(&fixture.parser, &fixture.line, NULL, ',').kind ==
           ESP8266_PARSE_INVALID_ARG);
    assert(esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &grammar, ',').kind ==
           ESP8266_PARSE_BLOCKED);
    assert(esp8266_test_feed(&fixture, &grammar, "+CIPRECVDATA", 12u).kind == ESP8266_PARSE_HEADER);
    assert(esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &grammar, ':').kind ==
           ESP8266_PARSE_BLOCKED);
    assert(fixture.parser.line_length == 12u);
    fixture.parser.line_length = 3u;
    assert(esp8266_parser_ipd_step(&fixture.parser, &fixture.line, &grammar, ':').kind ==
           ESP8266_PARSE_INVALID_ARG);
}

int main(void)
{
    const size_t cases = esp8266_test_valid();
    esp8266_test_invalid();
    esp8266_test_bounds();
    esp8266_test_numeric_limits();
    esp8266_test_reject();
    printf("P04 PASS: %zu two-chunk/capacity cases, "
           "29 malformed/overflow headers, 77 capacities, 256 octets\n",
           cases);
    return 0;
}
