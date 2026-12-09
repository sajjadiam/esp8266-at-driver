/**
 * @file test_parser_passive.c
 * @brief Passive notification and receive-data framing tests.
 */
#include "esp8266_parser.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_PASSIVE_RX
#define TEST_CAPACITY 80u

typedef struct {
    esp8266_parser_context_t parser;
    uint8_t bytes[TEST_CAPACITY + 2u];
    esp8266_buffer_t line;
} fixture_t;

static void esp8266_test_init(fixture_t *f, size_t capacity)
{
    *f = (fixture_t){0};
    memset(f->bytes, 0xa5, sizeof(f->bytes));
    f->line = (esp8266_buffer_t){.data = &f->bytes[1], .capacity = capacity};
    f->parser.frame_deadline_valid = true;
    f->parser.frame_deadline_ms = 42u;
}

static void esp8266_test_guard(const fixture_t *f)
{
    assert(f->bytes[0] == 0xa5u);
    for (size_t i = f->line.capacity + 1u; i < sizeof(f->bytes); ++i) {
        assert(f->bytes[i] == 0xa5u);
    }
}

static esp8266_ipd_result_t esp8266_test_feed(
    fixture_t *f,
    const char *input,
    size_t length,
    const esp8266_pending_grammar_t *grammar
)
{
    esp8266_ipd_result_t result = {0};
    for (size_t i = 0u; i < length; ++i) {
        if (f->parser.state == ESP8266_PARSER_TEXT) {
            result.kind = esp8266_parser_text_step(
                &f->parser, &f->line, (uint8_t)input[i], false).kind;
        } else {
            result = esp8266_parser_pending_step(
                &f->parser, &f->line, grammar, (uint8_t)input[i]);
        }
        esp8266_test_guard(f);
        if (result.kind != ESP8266_PARSE_MORE && result.kind != ESP8266_PARSE_HEADER) {
            break;
        }
    }
    return result;
}

static esp8266_ipd_result_t esp8266_test_pull(
    fixture_t *f,
    const char *input,
    size_t length,
    const esp8266_recvdata_grammar_t *grammar
)
{
    esp8266_ipd_result_t result = {0};
    for (size_t i = 0u; i < length; ++i) {
        if (f->parser.state == ESP8266_PARSER_TEXT) {
            result.kind = esp8266_parser_text_step(
                &f->parser, &f->line, (uint8_t)input[i], false).kind;
        } else {
            result = esp8266_parser_recvdata_step(
                &f->parser, &f->line, grammar, (uint8_t)input[i]);
        }
        esp8266_test_guard(f);
        if (result.kind != ESP8266_PARSE_MORE && result.kind != ESP8266_PARSE_HEADER) {
            break;
        }
    }
    return result;
}

static void esp8266_test_pending(void)
{
    const char *headers[] = {"+IPD,0\r\n", "+IPD,4294967295\r\n", "+IPD,65535,4294967295\r\n"};
    for (size_t i = 0u; i < 3u; ++i) {
        const esp8266_pending_grammar_t g = {
            .max_pending_length = UINT32_MAX, .max_link_id = UINT16_MAX, .multiple = i == 2u
        };
        const size_t n = strlen(headers[i]);
        for (size_t split = 0u; split < n; ++split) {
            fixture_t f;
            esp8266_test_init(&f, n - 2u);
            (void)esp8266_test_feed(&f, headers[i], split, &g);
            const esp8266_ipd_result_t r = esp8266_test_feed(&f, headers[i] + split, n - split, &g);
            assert(r.kind == ESP8266_PARSE_PENDING_DATA);
            assert(r.length == (i ? UINT32_MAX : 0u));
            assert(r.link_id == (i == 2u ? UINT16_MAX : 0u));
            assert(!r.remote_ip.length && !r.remote_ip.data);
            assert(f.parser.state == ESP8266_PARSER_TEXT && !f.parser.frame_remaining);
            assert(!f.parser.line_length && !f.parser.cr_pending && !f.parser.frame_deadline_valid);
        }
    }
}

static void esp8266_test_recvdata(void)
{
    const char *headers[] = {
        "+CIPRECVDATA:0,", "+CIPRECVDATA:256,",
        "+CIPRECVDATA:2147483647,\"ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255\",65535,",
        "+CIPRECVDATA:256,\"2001:db8::1\",443,",
        "+CIPRECVDATA:0,\"1.2.3.4\",0,"
    };
    const uint32_t lengths[] = {0u, 256u, INT32_MAX, 256u, 0u};
    for (size_t i = 0u; i < 5u; ++i) {
        const esp8266_recvdata_grammar_t g = {
            .max_actual_length = INT32_MAX, .link_id = 4u,
            .remote_info = i >= 2u, .response_expected = true
        };
        const size_t n = strlen(headers[i]);
        for (size_t split = 0u; split < n; ++split) {
            fixture_t f;
            esp8266_test_init(&f, n - 1u);
            (void)esp8266_test_pull(&f, headers[i], split, &g);
            const esp8266_ipd_result_t r = esp8266_test_pull(&f, headers[i] + split, n - split, &g);
            assert(r.kind == ESP8266_PARSE_FRAME_START && r.length == lengths[i]);
            assert(r.link_id == 4u && (r.remote_ip.length != 0u) == g.remote_info);
            assert(f.parser.state == (r.length ? ESP8266_PARSER_BINARY : ESP8266_PARSER_TEXT));
            assert(f.parser.frame_remaining == r.length && f.parser.frame_length == r.length);
            assert(f.parser.frame_deadline_valid == (r.length != 0u));
            assert(!f.parser.line_length && !f.parser.header_quoted);
            if (i == 2u) {
                assert(r.remote_ip.length == 45u && r.remote_port == UINT16_MAX);
            }
            if (i == 3u) {
                assert(r.remote_ip.length == 11u && r.remote_port == 443u);
                assert(memcmp(r.remote_ip.data, "2001:db8::1", 11u) == 0);
            }
        }
    }
}

static void esp8266_test_bad_pending(void)
{
    const char *bad[] = {
        "+IPD,1:", "+IPD,1\n", "+IPD,1\rX", "+IPD,\r\n", "+IPD,-1\r\n",
        "+IPD,00000000000\r\n", "+IPD,4294967296\r\n", "+IPD,1,2\r\n",
        "+IPD,1,\"1.2.3.4\",0\r\n"
    };
    const esp8266_pending_grammar_t g = {.max_pending_length = UINT32_MAX};
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        fixture_t f;
        esp8266_test_init(&f, TEST_CAPACITY);
        const esp8266_ipd_result_t r = esp8266_test_feed(&f, bad[i], strlen(bad[i]), &g);
        assert(r.kind == ESP8266_PARSE_FRAMING_ERROR || r.kind == ESP8266_PARSE_LINE_OVERFLOW);
        assert(f.parser.state == ESP8266_PARSER_LOST && !f.parser.frame_remaining);
        assert(!r.length && !r.remote_ip.data);
    }
}

static void esp8266_test_bad_recvdata(void)
{
    const char *bad[] = {
        "+CIPRECVDATA,1,", "+CIPRECVDATA:,", "+CIPRECVDATA:-1,", "+CIPRECVDATA:11,",
        "+CIPRECVDATA:00000000000,", "+CIPRECVDATA:4294967296,", "+CIPRECVDATA:1:",
        "+CIPRECVDATA:1\r", "+CIPRECVDATA:1,\"a,b\",1,", "+CIPRECVDATA:1,\"\",1,",
        "+CIPRECVDATA:1,\"::1\",65536,", "+CIPRECVDATA:1,::1,1,",
        "+CIPRECVDATA:1,\"::1\",,", "+CIPRECVDATA:1,\"::1\",000000,"
    };
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        fixture_t f;
        esp8266_test_init(&f, TEST_CAPACITY);
        const esp8266_recvdata_grammar_t g = {
            .max_actual_length = 10u, .remote_info = i >= 8u, .response_expected = true
        };
        const esp8266_ipd_result_t r = esp8266_test_pull(&f, bad[i], strlen(bad[i]), &g);
        assert(r.kind == ESP8266_PARSE_FRAMING_ERROR || r.kind == ESP8266_PARSE_LINE_OVERFLOW);
        assert(f.parser.state == ESP8266_PARSER_LOST && !f.parser.frame_remaining);
        assert(!r.length && !r.remote_ip.data);
    }
}

static void esp8266_test_authorization(void)
{
    fixture_t f;
    esp8266_test_init(&f, TEST_CAPACITY);
    const esp8266_recvdata_grammar_t g = {.max_actual_length = 10u};
    const char *h = "+CIPRECVDATA:1,";
    assert(esp8266_test_pull(&f, h, strlen(h), &g).kind == ESP8266_PARSE_FRAMING_ERROR);
    assert(f.parser.state == ESP8266_PARSER_LOST);
    esp8266_test_init(&f, TEST_CAPACITY);
    assert(esp8266_test_pull(&f, h, 12u, &g).kind == ESP8266_PARSE_HEADER);
    const esp8266_parser_context_t before = f.parser;
    esp8266_recvdata_grammar_t invalid = {.response_expected = true};
    assert(esp8266_parser_recvdata_step(&f.parser, &f.line, &invalid, ':').kind ==
           ESP8266_PARSE_INVALID_ARG);
    invalid.max_actual_length = UINT32_MAX;
    assert(esp8266_parser_recvdata_step(&f.parser, &f.line, &invalid, ':').kind ==
           ESP8266_PARSE_INVALID_ARG);
    assert(memcmp(&before, &f.parser, sizeof(before)) == 0);
    const esp8266_pending_grammar_t p = {.max_pending_length = UINT32_MAX};
    assert(esp8266_parser_pending_step(&f.parser, &f.line, &p, ':').kind == ESP8266_PARSE_BLOCKED);
}

static void esp8266_test_stream(void)
{
    const char *h = "+CIPRECVDATA:256,";
    const esp8266_recvdata_grammar_t g = {.max_actual_length = 256u, .response_expected = true};
    uint8_t stream[260];
    for (size_t i = 0u; i < 256u; ++i) {
        stream[i] = (uint8_t)i;
    }
    memcpy(stream + 256u, "OK\r\n", 4u);
    for (size_t split = 0u; split <= sizeof(stream); ++split) {
        fixture_t f;
        esp8266_test_init(&f, TEST_CAPACITY);
        assert(esp8266_test_pull(&f, h, strlen(h), &g).kind == ESP8266_PARSE_FRAME_START);
        size_t offset = 0u;
        const size_t ends[] = {split, sizeof(stream)};
        unsigned int lines = 0u;
        for (size_t part = 0u; part < 2u; ++part) {
            while (offset < ends[part]) {
                if (f.parser.state == ESP8266_PARSER_BINARY) {
                    const esp8266_binary_result_t r = esp8266_parser_binary_commit(
                        &f.parser, ends[part] - offset);
                    assert(r.consumed && offset + r.consumed <= 256u);
                    offset += r.consumed;
                } else {
                    const esp8266_parse_result_t r = esp8266_parser_text_step(
                        &f.parser, &f.line, stream[offset++], false);
                    if (r.kind == ESP8266_PARSE_LINE) {
                        assert(r.length == 2u && memcmp(f.line.data, "OK", 2u) == 0);
                        ++lines;
                    } else {
                        assert(r.kind == ESP8266_PARSE_MORE);
                    }
                }
            }
        }
        assert(lines == 1u && f.parser.state == ESP8266_PARSER_TEXT);
    }
}

/* Exact capacity must include retained header, not its final delimiter. */
static void esp8266_test_capacity(void)
{
    const char *notification = "+IPD,65535,4294967295\r\n";
    const char *response = "+CIPRECVDATA:2147483647,\"ffff:ffff:ffff:ffff:ffff:ffff:255.255.255.255\",65535,";
    const esp8266_pending_grammar_t p = {
        .max_pending_length = UINT32_MAX, .max_link_id = UINT16_MAX, .multiple = true
    };
    const esp8266_recvdata_grammar_t g = {
        .max_actual_length = INT32_MAX, .remote_info = true, .response_expected = true
    };
    for (size_t cap = 1u; cap <= TEST_CAPACITY; ++cap) {
        fixture_t f;
        esp8266_test_init(&f, cap);
        assert(esp8266_test_feed(&f, notification, strlen(notification), &p).kind ==
               (cap >= 21u ? ESP8266_PARSE_PENDING_DATA : ESP8266_PARSE_LINE_OVERFLOW));
        esp8266_test_init(&f, cap);
        assert(esp8266_test_pull(&f, response, strlen(response), &g).kind ==
               (cap >= 77u ? ESP8266_PARSE_FRAME_START : ESP8266_PARSE_LINE_OVERFLOW));
    }
}

static void esp8266_test_mode_mismatch(void)
{
    fixture_t f;
    const char *h = "+IPD,5,10\r\n";
    const esp8266_pending_grammar_t p = {.max_pending_length = 9u, .max_link_id = 4u,
                                          .multiple = true};
    esp8266_test_init(&f, TEST_CAPACITY);
    assert(esp8266_test_feed(&f, h, strlen(h), &p).kind == ESP8266_PARSE_FRAMING_ERROR);
    const esp8266_pending_grammar_t p2 = {.max_pending_length = 9u, .max_link_id = 5u,
                                           .multiple = true};
    esp8266_test_init(&f, TEST_CAPACITY);
    assert(esp8266_test_feed(&f, h, strlen(h), &p2).kind == ESP8266_PARSE_FRAMING_ERROR);
    esp8266_test_init(&f, TEST_CAPACITY);
    assert(esp8266_test_feed(&f, h, 4u, &p).kind == ESP8266_PARSE_HEADER);
    const esp8266_ipd_grammar_t active = {.max_frame_length = UINT32_MAX, .multiple = true,
                                            .max_link_id = UINT16_MAX};
    esp8266_ipd_result_t r = {0};
    for (size_t i = 4u; i < strlen(h); ++i) {
        r = esp8266_parser_ipd_step(&f.parser, &f.line, &active, (uint8_t)h[i]);
        if (r.kind != ESP8266_PARSE_MORE) {
            break;
        }
    }
    assert(r.kind == ESP8266_PARSE_FRAMING_ERROR && f.parser.state == ESP8266_PARSER_LOST);
}

#endif

int main(void)
{
#if ESP8266_ENABLE_PASSIVE_RX
    esp8266_test_pending();
    esp8266_test_recvdata();
    esp8266_test_bad_pending();
    esp8266_test_bad_recvdata();
    esp8266_test_authorization();
    esp8266_test_stream();
    esp8266_test_capacity();
    esp8266_test_mode_mismatch();
    puts("PASS passive grammar, authorization, 160 capacity cases and 261 payload splits");
#else
    puts("SKIP passive primitives (disabled); rejection tested in parser_dispatch");
#endif
    return 0;
}
