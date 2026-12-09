#ifndef ESP8266_TEST_PARTITION_H
#define ESP8266_TEST_PARTITION_H
#include "esp8266_parser.h"
#include <assert.h>
#include <string.h>

/* Canonical trace: each semantic event and payload octet, never chunk boundaries. */
typedef struct {
    uint8_t bytes[16384];
    size_t length;
    size_t consumed;
    esp8266_status_t status;
    esp8266_parser_state_t state;
    uint32_t remaining;
    size_t line_length;
    bool cr_pending;
    bool header_quoted;
    bool deadline_valid;
} esp8266_test_trace_t;

static void esp8266_test_byte(esp8266_test_trace_t *trace, uint8_t byte)
{
    assert(trace->length < sizeof(trace->bytes));
    trace->bytes[trace->length++] = byte;
}

static void esp8266_test_u32(esp8266_test_trace_t *trace, uint32_t value)
{
    for (unsigned int i = 0u; i < 4u; ++i) {
        esp8266_test_byte(trace, (uint8_t)(value & 255u));
        value >>= 8u;
    }
}

static void esp8266_test_token(esp8266_test_trace_t *trace,
                               const esp8266_dispatch_result_t *result)
{
    esp8266_test_byte(trace, (uint8_t)result->kind);
    if (result->kind == ESP8266_PARSE_LINE) {
        esp8266_test_u32(trace, (uint32_t)result->bytes.length);
        for (size_t i = 0u; i < result->bytes.length; ++i) {
            esp8266_test_byte(trace, result->bytes.data[i]);
        }
    } else if (result->kind == ESP8266_PARSE_FRAME_START ||
               result->kind == ESP8266_PARSE_PENDING_DATA) {
        esp8266_test_u32(trace, result->header.length);
        esp8266_test_u32(trace, result->header.link_id);
        esp8266_test_u32(trace, result->header.remote_port);
        esp8266_test_u32(trace, (uint32_t)result->header.remote_ip.length);
        for (size_t i = 0u; i < result->header.remote_ip.length; ++i) {
            esp8266_test_byte(trace, result->header.remote_ip.data[i]);
        }
    }
}

/* Fixed logical time isolates partition effects from timing effects. */
static void esp8266_test_partition(const uint8_t *wire, size_t length,
                                   size_t split, esp8266_test_trace_t *trace,
                                   unsigned int mode)
{
    uint8_t line[82], rx[66];
    assert(length <= 1024u && split && split <= 64u);
    memset(trace, 0, sizeof(*trace));
    memset(line, 0xa5, sizeof(line));
    memset(rx, 0x5a, sizeof(rx));
    const esp8266_workspace_t workspace = {
        .line = {line + 1, 80u}, .rx_chunk = {rx + 1, 64u}
    };
    esp8266_parser_context_t parser = {0};
    esp8266_dispatch_input_t input = {
        .active = {.max_frame_length = 1024u, .max_link_id = 4u,
                   .multiple = (mode & 2u) != 0u, .remote_info = (mode & 4u) != 0u},
#if ESP8266_ENABLE_PASSIVE_RX
        .passive = {.max_pending_length = 4096u, .max_link_id = 4u,
                    .multiple = (mode & 2u) != 0u},
        .recvdata = {.max_actual_length = 1024u, .response_expected = true,
                     .remote_info = (mode & 4u) != 0u},
#endif
        .ipd_mode = (mode & 1u) ? ESP8266_DISPATCH_IPD_PASSIVE : ESP8266_DISPATCH_IPD_ACTIVE,
        .frame_ms = 100u, .now = UINT32_MAX - 20u,
        .max_bytes = split, .prompt_expected = true
    };
    size_t base = 0u;
    while (base < length && trace->status == ESP8266_OK) {
        const size_t count = length - base < split ? length - base : split;
        memcpy(rx + 1, wire + base, count);
        parser.chunk_length = count;
        parser.chunk_offset = 0u;
        while (parser.chunk_offset < count) {
            const size_t before = parser.chunk_offset;
            const esp8266_dispatch_result_t result =
                esp8266_parser_dispatch(&parser, &workspace, &input);
            assert(result.consumed <= input.max_bytes);
            assert(parser.chunk_offset == before + result.consumed);
            trace->status = result.status;
            if (result.status != ESP8266_OK) {
                assert(parser.state == ESP8266_PARSER_LOST);
                assert(!parser.frame_deadline_valid);
                break;
            }
            if (result.kind == ESP8266_PARSE_PAYLOAD) {
                assert(result.consumed == 0u && result.bytes.length > 0u);
                assert(result.bytes.length <= count - before);
                assert(result.bytes.length <= parser.frame_remaining);
                assert(result.bytes.data == rx + 1 + before);
                const size_t accepted = result.bytes.length;
                for (size_t i = 0u; i < accepted; ++i) {
                    esp8266_test_byte(trace, (uint8_t)ESP8266_PARSE_PAYLOAD);
                    esp8266_test_byte(trace, result.bytes.data[i]);
                }
                assert(esp8266_parser_dispatch_commit(&parser, &result, 0u).consumed == 0u);
                const esp8266_binary_result_t commit =
                    esp8266_parser_dispatch_commit(&parser, &result, accepted);
                assert(commit.consumed == accepted);
                if (commit.kind == ESP8266_PARSE_FRAME_END) {
                    esp8266_test_byte(trace, (uint8_t)commit.kind);
                } else {
                    assert(commit.kind == ESP8266_PARSE_MORE);
                }
            } else if (result.kind != ESP8266_PARSE_MORE) {
                esp8266_test_token(trace, &result);
                if (result.kind == ESP8266_PARSE_PROMPT) { input.prompt_expected = false; }
#if ESP8266_ENABLE_PASSIVE_RX
                if (result.kind == ESP8266_PARSE_FRAME_START) {
                    input.recvdata.response_expected = false;
                }
#endif
            }
            assert(parser.chunk_offset > before && parser.chunk_offset <= count);
            assert(parser.line_length <= workspace.line.capacity);
            assert(parser.frame_remaining <= parser.frame_length);
        }
        base += parser.chunk_offset;
    }
    assert(line[0] == 0xa5 && line[81] == 0xa5);
    assert(rx[0] == 0x5a && rx[65] == 0x5a);
    trace->consumed = base;
    trace->state = parser.state;
    trace->remaining = parser.frame_remaining;
    trace->line_length = parser.line_length;
    trace->cr_pending = parser.cr_pending;
    trace->header_quoted = parser.header_quoted;
    trace->deadline_valid = parser.frame_deadline_valid;
    if (parser.state == ESP8266_PARSER_LOST) {
        assert(esp8266_parser_dispatch(&parser, &workspace, &input).status ==
               ESP8266_ERROR_SYNC_LOST);
    }
}

static void esp8266_test_compare(const uint8_t *wire, size_t length, size_t split,
                                 unsigned int mode)
{
    esp8266_test_trace_t reference, candidate;
    esp8266_test_partition(wire, length, 1u, &reference, mode);
    esp8266_test_partition(wire, length, split, &candidate, mode);
    assert(reference.length == candidate.length);
    assert(memcmp(reference.bytes, candidate.bytes, reference.length) == 0);
    assert(reference.consumed == candidate.consumed);
    assert(reference.status == candidate.status && reference.state == candidate.state);
    assert(reference.remaining == candidate.remaining);
    assert(reference.line_length == candidate.line_length);
    assert(reference.cr_pending == candidate.cr_pending);
    assert(reference.header_quoted == candidate.header_quoted);
    assert(reference.deadline_valid == candidate.deadline_valid);
}
#endif
