/** @file test_parser_binary.c
 * @brief Exact binary consumption, discard, and trailing-text boundary tests.
 */
#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static void esp8266_test_counts(void)
{
    const uint32_t lengths[] = {1u, 2u, 255u, 65535u, 65536u, UINT32_MAX};
    const size_t offers[] = {0u, 1u, 2u, 255u, 65535u, 65536u, SIZE_MAX};
    for (size_t i = 0u; i < sizeof(lengths) / sizeof(lengths[0]); ++i) {
        for (size_t j = 0u; j < sizeof(offers) / sizeof(offers[0]); ++j) {
            for (unsigned discard = 0u; discard < 2u; ++discard) {
                esp8266_parser_context_t p = {
                    .state = ESP8266_PARSER_BINARY,
                    .frame_length = lengths[i], .frame_remaining = lengths[i],
                    .frame_deadline_valid = true, .frame_deadline_ms = UINT32_MAX,
                    .chunk_offset = 3u, .chunk_length = 7u
                };
                if (discard) {
                    assert(esp8266_parser_binary_discard(&p) == ESP8266_OK);
                    assert(esp8266_parser_binary_discard(&p) == ESP8266_OK);
                }
                const size_t expected = offers[j] > lengths[i] ? (size_t)lengths[i] : offers[j];
                const esp8266_binary_result_t r = esp8266_parser_binary_commit(&p, offers[j]);
                assert(r.consumed == expected);
                assert(p.frame_remaining == lengths[i] - (uint32_t)expected);
                assert(p.chunk_offset == 3u && p.chunk_length == 7u);
                if (p.frame_remaining) {
                    assert(r.kind == ESP8266_PARSE_MORE);
                    assert(p.frame_length == lengths[i] && p.frame_deadline_valid);
                    assert(p.frame_deadline_ms == UINT32_MAX);
                    assert(p.state == (discard ? ESP8266_PARSER_DISCARD_BINARY : ESP8266_PARSER_BINARY));
                } else {
                    assert(r.kind == ESP8266_PARSE_FRAME_END);
                    assert(p.state == ESP8266_PARSER_TEXT && !p.frame_length);
                    assert(!p.frame_deadline_valid && !p.frame_deadline_ms);
                }
            }
        }
    }
}

static void esp8266_test_reject(void)
{
    assert(esp8266_parser_binary_commit(NULL, 1u).kind == ESP8266_PARSE_INVALID_ARG);
    assert(esp8266_parser_binary_discard(NULL) == ESP8266_ERROR_INVALID_ARG);
    for (unsigned state = 0u; state <= 5u; ++state) {
        for (unsigned bad = 0u; bad < 5u; ++bad) {
            esp8266_parser_context_t p = {.state = (esp8266_parser_state_t)state,
                                          .frame_length = 2u, .frame_remaining = 1u};
            switch (bad) {
            case 0u: p.frame_remaining = 0u; break;
            case 1u: p.frame_remaining = 3u; break;
            case 2u: p.line_length = 1u; break;
            case 3u: p.cr_pending = true; break;
            default: p.header_quoted = true; break;
            }
            unsigned char before[sizeof(p)];
            memcpy(before, &p, sizeof(p));
            const esp8266_binary_result_t r = esp8266_parser_binary_commit(&p, 5u);
            assert(!r.consumed);
            assert(r.kind == ((state == ESP8266_PARSER_BINARY || state == ESP8266_PARSER_DISCARD_BINARY) ?
                              ESP8266_PARSE_INVALID_ARG : ESP8266_PARSE_BLOCKED));
            assert(esp8266_parser_binary_discard(&p) == ESP8266_ERROR_INVALID_STATE);
            assert(memcmp(before, &p, sizeof(p)) == 0);
        }
    }
}

static void esp8266_test_stream(size_t split, bool discard)
{
    uint8_t line_bytes[32];
    const esp8266_buffer_t line = {.data = line_bytes, .capacity = sizeof(line_bytes)};
    esp8266_parser_context_t p = {0};
    const esp8266_ipd_grammar_t grammar = {.max_frame_length = 256u};
    const char header[] = "+IPD,256:";
    for (size_t i = 0u; i < sizeof(header) - 1u; ++i) {
        if (p.state == ESP8266_PARSER_TEXT) {
            const esp8266_parse_result_t r = esp8266_parser_text_step(&p, &line, (uint8_t)header[i], false);
            assert(r.kind == ESP8266_PARSE_MORE || r.kind == ESP8266_PARSE_HEADER);
        } else {
            const esp8266_ipd_result_t r = esp8266_parser_ipd_step(&p, &line, &grammar, (uint8_t)header[i]);
            assert(r.kind == (i == sizeof(header) - 2u ? ESP8266_PARSE_FRAME_START : ESP8266_PARSE_MORE));
        }
    }
    uint8_t stream[260];
    for (size_t i = 0u; i < 256u; ++i) {
        stream[i] = (uint8_t)i;
    }
    memcpy(&stream[256], "OK\r\n", 4u);
    assert(p.frame_remaining == 256u);
    assert(esp8266_parser_text_step(&p, &line, '>', true).kind == ESP8266_PARSE_BLOCKED);
    const esp8266_binary_result_t first = esp8266_parser_binary_commit(&p, split);
    assert(first.consumed == split);
    if (split < 256u) {
        if (discard) {
            assert(esp8266_parser_binary_discard(&p) == ESP8266_OK);
        }
        const esp8266_binary_result_t rest = esp8266_parser_binary_commit(&p, sizeof(stream) - split);
        assert(rest.consumed == 256u - split && rest.kind == ESP8266_PARSE_FRAME_END);
    } else {
        assert(first.kind == ESP8266_PARSE_FRAME_END);
    }
    assert(p.state == ESP8266_PARSER_TEXT);
    for (size_t i = 256u; i < sizeof(stream); ++i) {
        const esp8266_parse_result_t r = esp8266_parser_text_step(&p, &line, stream[i], false);
        assert(r.kind == (i == 259u ? ESP8266_PARSE_LINE : ESP8266_PARSE_MORE));
        if (r.kind == ESP8266_PARSE_LINE) {
            assert(r.length == 2u && memcmp(line.data, "OK", 2u) == 0);
        }
    }
}

int main(void)
{
    esp8266_test_counts();
    esp8266_test_reject();
    for (size_t split = 0u; split <= 256u; ++split) {
        esp8266_test_stream(split, false);
        esp8266_test_stream(split, true);
    }
    puts("P05 PASS: 84 count cases, 30 rejection geometries, 514 stream splits");
    return 0;
}
