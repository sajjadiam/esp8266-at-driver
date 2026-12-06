#include "esp8266_parser.h"

#include <assert.h>
#include <stdio.h>

/* Exercise absolute deadlines with independent elapsed-time expectations. */
static void esp8266_test_deadlines(void)
{
    const uint32_t origins[] = {0u, 1u, UINT32_MAX - 2u, UINT32_MAX};
    const uint32_t intervals[] = {1u, 2u, 100u, ESP8266_INTERVAL_MAX};
    for (size_t i = 0u; i < sizeof(origins) / sizeof(origins[0]); ++i) {
        for (size_t j = 0u; j < sizeof(intervals) / sizeof(intervals[0]); ++j) {
            const uint32_t elapsed[] = {0u, intervals[j] - 1u, intervals[j], intervals[j] + 1u};
            for (size_t k = 0u; k < sizeof(elapsed) / sizeof(elapsed[0]); ++k) {
                for (unsigned int state = ESP8266_PARSER_HEADER;
                     state <= ESP8266_PARSER_DISCARD_BINARY; ++state) {
                    esp8266_parser_context_t p = {.state = ESP8266_PARSER_HEADER};
                    assert(esp8266_parser_frame_arm(&p, origins[i], intervals[j]) == ESP8266_OK);
                    const uint32_t deadline = p.frame_deadline_ms;
                    assert(esp8266_parser_frame_arm(&p, origins[i] + 1u, 1u) ==
                           ESP8266_ERROR_INVALID_STATE);
                    assert(p.frame_deadline_ms == deadline);
                    p.state = (esp8266_parser_state_t)state;
                    const bool due = elapsed[k] >= intervals[j];
                    assert(esp8266_parser_guard(&p, origins[i] + elapsed[k], false) ==
                           (due ? ESP8266_ERROR_TIMEOUT : ESP8266_OK));
                    assert(p.frame_deadline_valid == !due);
                    assert(p.frame_deadline_ms == (due ? 0u : deadline));
                    assert(p.state == (due ? ESP8266_PARSER_LOST : (esp8266_parser_state_t)state));
                    if (due) {
                        assert(esp8266_parser_guard(&p, origins[i], false) ==
                               ESP8266_ERROR_SYNC_LOST);
                    }
                }
            }
        }
    }
}

/* A gap is fatal in every parser phase, regardless of an armed deadline. */
static void esp8266_test_loss(void)
{
    for (unsigned int state = ESP8266_PARSER_TEXT; state <= ESP8266_PARSER_LOST; ++state) {
        for (unsigned int armed = 0u; armed < 2u; ++armed) {
            esp8266_parser_context_t p = {
                .state = (esp8266_parser_state_t)state,
                .frame_deadline_valid = armed != 0u && state != ESP8266_PARSER_LOST,
                .line_length = 4u, .chunk_offset = 2u, .chunk_length = 9u,
                .frame_length = 32u, .frame_remaining = 12u
            };
            assert(esp8266_parser_guard(&p, 0u, true) ==
                   (state == ESP8266_PARSER_LOST ? ESP8266_ERROR_SYNC_LOST : ESP8266_ERROR_DATA_LOSS));
            assert(p.state == ESP8266_PARSER_LOST && !p.frame_deadline_valid);
            assert(p.line_length == 4u && p.chunk_offset == 2u && p.chunk_length == 9u);
            assert(p.frame_length == 32u && p.frame_remaining == 12u);
        }
    }
}

/* Start a real active IPD frame, with an absolute deadline spanning its header. */
static void esp8266_test_frame(bool empty)
{
    uint8_t bytes[32];
    const esp8266_buffer_t line = {.data = bytes, .capacity = sizeof(bytes)};
    esp8266_parser_context_t p = {0};
    const char prefix[] = "+IPD";
    for (size_t i = 0u; i < sizeof(prefix) - 1u; ++i) {
        const esp8266_parse_result_t r = esp8266_parser_text_step(&p, &line, (uint8_t)prefix[i], false);
        assert(r.kind == (i == sizeof(prefix) - 2u ? ESP8266_PARSE_HEADER : ESP8266_PARSE_MORE));
    }
    assert(esp8266_parser_frame_arm(&p, UINT32_MAX, 5u) == ESP8266_OK);
    const esp8266_ipd_grammar_t grammar = {.max_frame_length = 8u};
    const char suffix[] = {',', empty ? '0' : '2', ':'};
    for (size_t i = 0u; i < sizeof(suffix); ++i) {
        assert(esp8266_parser_guard(&p, 0u, false) == ESP8266_OK);
        const esp8266_ipd_result_t r = esp8266_parser_ipd_step(&p, &line, &grammar, (uint8_t)suffix[i]);
        assert(r.kind == (i == 2u ? ESP8266_PARSE_FRAME_START : ESP8266_PARSE_MORE));
    }
    if (!empty) {
        assert(p.frame_deadline_valid && p.frame_deadline_ms == 4u);
        assert(esp8266_parser_binary_discard(&p) == ESP8266_OK);
        assert(esp8266_parser_binary_commit(&p, 1u).kind == ESP8266_PARSE_MORE);
        assert(esp8266_parser_guard(&p, 4u, false) == ESP8266_ERROR_TIMEOUT);
        assert(esp8266_parser_binary_commit(&p, 1u).kind == ESP8266_PARSE_BLOCKED);
    } else {
        assert(p.state == ESP8266_PARSER_TEXT && !p.frame_deadline_valid && !p.frame_deadline_ms);
        assert(esp8266_parser_guard(&p, 4u, false) == ESP8266_OK);
    }
}

/* A malformed or overflowing header must retire the armed timer. */
static void esp8266_test_header_faults(void)
{
    const esp8266_ipd_grammar_t grammar = {.max_frame_length = 8u};
    const uint8_t input[] = {(uint8_t)',', (uint8_t)'\n'};
    for (size_t i = 0u; i < sizeof(input); ++i) {
        uint8_t bytes[] = {'+', 'I', 'P', 'D'};
        const esp8266_buffer_t line = {.data = bytes, .capacity = sizeof(bytes)};
        esp8266_parser_context_t p = {
            .state = ESP8266_PARSER_HEADER, .line_length = sizeof(bytes)
        };
        assert(esp8266_parser_frame_arm(&p, 0u, 5u) == ESP8266_OK);
        const esp8266_ipd_result_t r = esp8266_parser_ipd_step(&p, &line, &grammar, input[i]);
        assert(r.kind == (i == 0u ? ESP8266_PARSE_LINE_OVERFLOW : ESP8266_PARSE_FRAMING_ERROR));
        assert(p.state == ESP8266_PARSER_LOST && !p.frame_deadline_valid);
        assert(!p.frame_deadline_ms && p.line_length == sizeof(bytes));
        assert(esp8266_parser_guard(&p, 5u, false) == ESP8266_ERROR_SYNC_LOST);
        assert(esp8266_parser_text_step(&p, &line, (uint8_t)'O', false).kind ==
               ESP8266_PARSE_BLOCKED);
    }
}

int main(void)
{
    esp8266_parser_context_t p = {0};
    assert(esp8266_parser_guard(NULL, 0u, false) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_parser_frame_arm(NULL, 0u, 1u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_parser_frame_arm(&p, 0u, 1u) == ESP8266_ERROR_INVALID_STATE);
    assert(esp8266_parser_guard(&p, UINT32_MAX, false) == ESP8266_OK);
    p.state = ESP8266_PARSER_HEADER;
    assert(esp8266_parser_frame_arm(&p, 0u, 0u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_parser_frame_arm(&p, 0u, UINT32_C(0x80000000)) == ESP8266_ERROR_INVALID_ARG);
    esp8266_test_deadlines();
    esp8266_test_loss();
    esp8266_test_frame(true);
    esp8266_test_frame(false);
    esp8266_test_header_faults();
    puts("P07 guard PASS: 192 deadline combinations, 10 loss geometries, active frame and header fault paths");
    return 0;
}
