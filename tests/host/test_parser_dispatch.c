#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_NETWORK
/* Exercise retained chunks and a synchronous, partially accepting sink. */
static void esp8266_test_stream(size_t split, bool discard)
{
    static const uint8_t wire[] = "+IPD,8:OK\r\n\0>\xff" "A\r\nOK\r\n";
    static const uint8_t expected[] = {'O','K','\r','\n',0,'>',255,'A'};
    uint8_t line[80], rx[sizeof(wire)], delivered[8];
    esp8266_workspace_t workspace = {
        .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
    };
    esp8266_parser_context_t parser = {0};
    const esp8266_dispatch_input_t input = {
        .active = {.max_frame_length = 100u}, .frame_ms = 100u,
        .max_bytes = 3u, .ipd_mode = ESP8266_DISPATCH_IPD_ACTIVE
    };
    size_t starts = 0u, ends = 0u, lines = 0u, copied = 0u;
    const size_t total = sizeof(wire) - 1u;
    for (size_t base = 0u; base < total;) {
        size_t count = total - base;
        if (count > split) { count = split; }
        memcpy(rx, wire + base, count);
        parser.chunk_offset = 0u;
        parser.chunk_length = count;
        while (parser.chunk_offset < count) {
            size_t before = parser.chunk_offset;
            esp8266_dispatch_result_t result =
                esp8266_parser_dispatch(&parser, &workspace, &input);
            assert(result.status == ESP8266_OK);
            assert(result.consumed <= input.max_bytes);
            assert(parser.chunk_offset == before + result.consumed);
            if (result.kind == ESP8266_PARSE_FRAME_START) {
                ++starts;
                assert(result.header.length == 8u);
                assert(parser.frame_deadline_valid);
                if (discard) {
                    assert(esp8266_parser_binary_discard(&parser) == ESP8266_OK);
                }
            } else if (result.kind == ESP8266_PARSE_PAYLOAD) {
                assert(!discard && result.consumed == 0u);
                assert(result.bytes.length <= 3u && result.bytes.length > 0u);
                assert(esp8266_parser_dispatch_commit(&parser, &result,
                    result.bytes.length + 1u).kind == ESP8266_PARSE_INVALID_ARG);
                assert(esp8266_parser_dispatch_commit(&parser, &result, 0u).consumed == 0u);
                assert(parser.chunk_offset == before);
                assert(copied < sizeof(delivered));
                delivered[copied++] = result.bytes.data[0];
                esp8266_binary_result_t commit =
                    esp8266_parser_dispatch_commit(&parser, &result, 1u);
                assert(commit.consumed == 1u);
                if (commit.kind == ESP8266_PARSE_FRAME_END) { ++ends; }
            } else if (result.kind == ESP8266_PARSE_FRAME_END) {
                assert(discard);
                ++ends;
            } else if (result.kind == ESP8266_PARSE_LINE) {
                ++lines;
                assert(result.bytes.length == 2u);
                assert(memcmp(result.bytes.data, "OK", 2u) == 0);
            }
            assert(parser.chunk_offset > before);
        }
        base += count;
    }
    assert(starts == 1u && ends == 1u && lines == 1u);
    assert(parser.state == ESP8266_PARSER_TEXT && !parser.frame_deadline_valid);
    assert(copied == (discard ? 0u : sizeof(expected)));
    if (!discard) { assert(memcmp(delivered, expected, sizeof(expected)) == 0); }
}

#if ESP8266_ENABLE_PASSIVE_RX
static void esp8266_test_passive(void)
{
    uint8_t rx[] = "+IPD,1,7\r\n+CIPRECVDATA:2,AB\r\nOK\r\n>";
    uint8_t line[80];
    esp8266_workspace_t workspace = {
        .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
    };
    esp8266_parser_context_t parser = {.chunk_length = sizeof(rx) - 1u};
    esp8266_dispatch_input_t input = {
        .passive = {.max_pending_length = 100u, .max_link_id = 4u, .multiple = true},
        .recvdata = {.max_actual_length = 7u, .link_id = 1u, .response_expected = true},
        .frame_ms = 100u, .max_bytes = 8u, .ipd_mode = ESP8266_DISPATCH_IPD_PASSIVE,
        .prompt_expected = true
    };
    size_t pending = 0u, frames = 0u, prompts = 0u, lines = 0u;
    while (parser.chunk_offset < parser.chunk_length) {
        esp8266_dispatch_result_t result = esp8266_parser_dispatch(&parser, &workspace, &input);
        assert(result.status == ESP8266_OK);
        if (result.kind == ESP8266_PARSE_PENDING_DATA) {
            ++pending;
            assert(result.header.length == 7u && result.header.link_id == 1u);
            assert(parser.state == ESP8266_PARSER_TEXT && !parser.frame_deadline_valid);
        } else if (result.kind == ESP8266_PARSE_FRAME_START) {
            ++frames;
            assert(result.header.length == 2u && result.header.link_id == 1u);
            input.recvdata.response_expected = false;
        } else if (result.kind == ESP8266_PARSE_PAYLOAD) {
            assert(result.bytes.length == 2u && memcmp(result.bytes.data, "AB", 2u) == 0);
            assert(esp8266_parser_dispatch_commit(&parser, &result, 2u).kind ==
                ESP8266_PARSE_FRAME_END);
        } else if (result.kind == ESP8266_PARSE_LINE) {
            ++lines;
            assert(result.bytes.length == 2u && memcmp(result.bytes.data, "OK", 2u) == 0);
        } else if (result.kind == ESP8266_PARSE_PROMPT) {
            ++prompts;
            input.prompt_expected = false;
        }
    }
    assert(pending == 1u && frames == 1u && prompts == 1u && lines == 1u);
}

#else
/* Disabled grammar must not consume a payload or resynchronize on embedded OK. */
static void esp8266_test_passive_disabled(void)
{
    static const char *const wires[] = {
        "+CIPRECVDATA:4,OK\r\nOK\r\n", "+IPD,1,7\r\nOK\r\n",
        "+IPD,1,4:OK\r\nOK\r\n"
    };
    for (size_t i = 0u; i < sizeof(wires) / sizeof(wires[0]); ++i) {
        for (size_t split = 1u; split <= 24u; ++split) {
            uint8_t line[80], rx[24];
            const esp8266_workspace_t workspace = {
                .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
            };
            const esp8266_dispatch_input_t input = {
                .active = {.max_frame_length = 100u, .max_link_id = 4u, .multiple = true},
                .frame_ms = 100u, .max_bytes = split,
                .ipd_mode = i == 2u ? ESP8266_DISPATCH_IPD_PASSIVE : ESP8266_DISPATCH_IPD_ACTIVE
            };
            esp8266_parser_context_t parser = {0};
            esp8266_status_t status = ESP8266_OK;
            const size_t total = strlen(wires[i]);
            for (size_t base = 0u; base < total && status == ESP8266_OK;) {
                const size_t count = total - base < split ? total - base : split;
                memcpy(rx, wires[i] + base, count);
                parser.chunk_length = count;
                parser.chunk_offset = 0u;
                while (parser.chunk_offset < count && status == ESP8266_OK) {
                    const esp8266_dispatch_result_t result =
                        esp8266_parser_dispatch(&parser, &workspace, &input);
                    status = result.status;
                    assert(result.kind != ESP8266_PARSE_PAYLOAD &&
                           result.kind != ESP8266_PARSE_FRAME_START &&
                           result.kind != ESP8266_PARSE_PENDING_DATA &&
                           result.kind != ESP8266_PARSE_LINE);
                }
                base += parser.chunk_offset;
                if (status != ESP8266_OK) {
                    assert(base == (i == 0u ? 13u : i == 1u ? 9u : 5u));
                }
            }
            assert(status == ESP8266_ERROR_PARSER && parser.state == ESP8266_PARSER_LOST);
            assert(!parser.frame_deadline_valid && !parser.frame_remaining);
            assert(esp8266_parser_dispatch(&parser, &workspace, &input).status ==
                   ESP8266_ERROR_SYNC_LOST);
        }
    }
}
#endif

#else
/* Text-only dispatch rejects data despite explicitly permissive grammar. */
static void esp8266_test_network_disabled(void)
{
    static const char *const wires[] = {
        "+IPD,4:OK\r\nOK\r\n", "+CIPRECVDATA:4,OK\r\nOK\r\n"
    };
    for (size_t i = 0u; i < sizeof(wires) / sizeof(wires[0]); ++i) {
        for (size_t split = 1u; split <= 24u; ++split) {
            uint8_t line[80], rx[24];
            const esp8266_workspace_t workspace = {
                .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
            };
            const esp8266_dispatch_input_t input = {
                .active = {.max_frame_length = 100u}, .frame_ms = 100u,
                .max_bytes = split, .ipd_mode = ESP8266_DISPATCH_IPD_ACTIVE
            };
            esp8266_parser_context_t parser = {0};
            esp8266_status_t status = ESP8266_OK;
            const size_t total = strlen(wires[i]);
            size_t base = 0u;
            while (base < total && status == ESP8266_OK) {
                const size_t count = total - base < split ? total - base : split;
                memcpy(rx, wires[i] + base, count);
                parser.chunk_length = count;
                parser.chunk_offset = 0u;
                while (parser.chunk_offset < count && status == ESP8266_OK) {
                    const esp8266_dispatch_result_t result =
                        esp8266_parser_dispatch(&parser, &workspace, &input);
                    status = result.status;
                    assert(result.kind == ESP8266_PARSE_MORE ||
                           result.kind == ESP8266_PARSE_FRAMING_ERROR);
                }
                base += parser.chunk_offset;
            }
            assert(base == (i == 0u ? 5u : 13u));
            assert(status == ESP8266_ERROR_PARSER && parser.state == ESP8266_PARSER_LOST);
            assert(!parser.frame_deadline_valid && !parser.frame_remaining);
            assert(esp8266_parser_dispatch(&parser, &workspace, &input).status ==
                   ESP8266_ERROR_SYNC_LOST);
        }
    }
    /* Even an injected binary state cannot offer or discard an octet. */
    uint8_t line[16], rx[1] = {'A'};
    const esp8266_workspace_t workspace = {
        .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
    };
    const esp8266_dispatch_input_t input = {.frame_ms = 100u, .max_bytes = 1u};
    for (unsigned int discard = 0u; discard < 2u; ++discard) {
        esp8266_parser_context_t parser = {
            .state = discard ? ESP8266_PARSER_DISCARD_BINARY : ESP8266_PARSER_BINARY,
            .frame_length = 1u, .frame_remaining = 1u, .chunk_length = 1u,
            .frame_deadline_valid = true, .frame_deadline_ms = 100u
        };
        const esp8266_dispatch_result_t fake = {
            .bytes = {rx, sizeof(rx)}, .kind = ESP8266_PARSE_PAYLOAD
        };
        assert(esp8266_parser_dispatch_commit(&parser, &fake, 1u).kind ==
               ESP8266_PARSE_INVALID_ARG);
        assert(!parser.chunk_offset && parser.frame_remaining == 1u);
        const esp8266_dispatch_result_t result =
            esp8266_parser_dispatch(&parser, &workspace, &input);
        assert(result.status == ESP8266_ERROR_PARSER && !result.consumed);
        assert(!parser.chunk_offset && parser.frame_remaining == 1u);
        assert(parser.state == ESP8266_PARSER_LOST);
    }
}
#endif

static void esp8266_test_guard(void)
{
    uint8_t rx[] = "+IPD,8:";
    uint8_t line[80];
    esp8266_workspace_t workspace = {
        .line = {line, sizeof(line)}, .rx_chunk = {rx, sizeof(rx)}
    };
    esp8266_dispatch_input_t input = {.frame_ms = 10u, .max_bytes = 1u, .now = UINT32_MAX-4u};
    esp8266_parser_context_t parser = {.chunk_length = sizeof(rx)-1u};
    for (size_t i = 0u; i < 4u; ++i) {
        assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_OK);
    }
    assert(parser.state == ESP8266_PARSER_HEADER && parser.frame_deadline_ms == 5u);
    esp8266_parser_context_t saved = parser;
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_PARSER);
    assert(parser.state == ESP8266_PARSER_LOST);
    parser = saved;
    input.max_bytes = 0u;
    input.now = 4u;
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_NO_DATA);
    input.now = 5u;
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_TIMEOUT);
    assert(parser.chunk_offset == saved.chunk_offset && parser.state == ESP8266_PARSER_LOST);
    parser = saved;
    input.stream_lost = true;
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_DATA_LOSS);
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_SYNC_LOST);
    parser = saved;
    input.stream_lost = false;
    input.now = 4u;
    parser.chunk_length = sizeof(rx) + 1u;
    assert(esp8266_parser_dispatch(&parser, &workspace, &input).status == ESP8266_ERROR_INVALID_STATE);
    assert(parser.state == ESP8266_PARSER_LOST);
}

int main(void)
{
#if ESP8266_ENABLE_NETWORK
    for (size_t split = 1u; split <= 24u; ++split) {
        esp8266_test_stream(split, false);
        esp8266_test_stream(split, true);
    }
#if ESP8266_ENABLE_PASSIVE_RX
    esp8266_test_passive();
#else
    esp8266_test_passive_disabled();
#endif
#else
    esp8266_test_network_disabled();
#endif
    esp8266_test_guard();
    puts("P08 dispatcher PASS (configured grammar, chunk boundaries, guard)");
    return 0;
}
