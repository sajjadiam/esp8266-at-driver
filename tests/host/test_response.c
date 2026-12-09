/** @file test_response.c
 * @brief Exact-token and malformed-ID regression tests for T02.
 */
#include "esp8266_response.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define CASE(text_, kind_) {text_, ESP8266_RESPONSE_##kind_}

static esp8266_response_result_t classify(
    const char *text, const esp8266_response_policy_t *policy
)
{
    const esp8266_const_buffer_t line = {(const uint8_t *)text, strlen(text)};
    return esp8266_response_classify(&line, policy);
}

static void fixed_tokens(esp8266_response_policy_t policy)
{
    static const struct {
        const char *text;
        esp8266_response_kind_t kind;
    } cases[] = {
        CASE("OK", OK), CASE("ERROR", ERROR), CASE("FAIL", FAIL),
        CASE("SEND OK", SEND_OK), CASE("SEND FAIL", SEND_FAIL), CASE("ready", READY),
        CASE("busy p...", BUSY_PROCESSING), CASE("busy s...", BUSY_SENDING),
        CASE("WIFI CONNECTED", WIFI_CONNECTED), CASE("WIFI DISCONNECT", WIFI_DISCONNECT),
        CASE("WIFI GOT IP", WIFI_GOT_IP), CASE("WIFI GOT IPv6 LL", WIFI_GOT_IPV6_LL),
        CASE("WIFI GOT IPv6 GL", WIFI_GOT_IPV6_GL), CASE("Will force to restart!!!", RESTART),
        CASE("SEND Canceled", SEND_CANCELED)
    };
    policy.allow_fail = true;
    policy.allow_busy_sending = true;
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const size_t n = strlen(cases[i].text);
        uint8_t buffer[32];
        memcpy(buffer, cases[i].text, n);
        esp8266_const_buffer_t line = {buffer, n};
        esp8266_response_result_t r = esp8266_response_classify(&line, &policy);
        assert(r.status == ESP8266_OK && r.kind == cases[i].kind && !r.link_id_valid);
        for (size_t j = 0u; j < n; ++j) {
            for (unsigned int b = 0u; b < 256u; ++b) {
                buffer[j] = (uint8_t)b;
                r = esp8266_response_classify(&line, &policy);
                assert(r.status == ESP8266_OK);
                assert((r.kind == cases[i].kind) == (buffer[j] == (uint8_t)cases[i].text[j]));
                assert(!r.link_id_valid);
            }
            buffer[j] = (uint8_t)cases[i].text[j];
        }
        buffer[n] = (uint8_t)'X';
        line.length = n + 1u;
        assert(esp8266_response_classify(&line, &policy).kind != cases[i].kind);
    }
    policy.allow_fail = false;
    policy.allow_busy_sending = false;
    assert(classify("FAIL", &policy).kind == ESP8266_RESPONSE_INFORMATION);
    assert(classify("busy s...", &policy).kind == ESP8266_RESPONSE_INFORMATION);
    assert(classify("+DETAIL:0,CONNECT", &policy).kind == ESP8266_RESPONSE_INFORMATION);
    assert(classify("OKAY", &policy).kind == ESP8266_RESPONSE_INFORMATION);
}

static void connection_tokens(esp8266_response_policy_t policy)
{
    policy.connection_mode_known = true;
    policy.multiple = true;
    policy.max_link_id = 4u;
    char text[32];
    for (unsigned int id = 0u; id <= 65536u; ++id) {
        (void)snprintf(text, sizeof(text), "%u,CONNECT", id);
        const esp8266_response_result_t r = classify(text, &policy);
        assert(r.status == ESP8266_OK);
        assert(r.kind == (id <= 4u ? ESP8266_RESPONSE_CONNECT : ESP8266_RESPONSE_MALFORMED));
        assert(r.link_id_valid == (id <= 4u));
        if (r.link_id_valid) {
            assert(r.link_id == id);
        }
    }
    assert(classify("4,CLOSED", &policy).kind == ESP8266_RESPONSE_CLOSED);
    assert(classify("000004,CLOSED", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    assert(classify(",CLOSED", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    assert(classify("0x,CLOSED", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    assert(classify("CONNECT", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    policy.max_link_id = UINT16_MAX;
    assert(classify("65535,CLOSED", &policy).link_id == UINT16_MAX);
    assert(classify("65536,CLOSED", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    policy.multiple = false;
    const esp8266_response_result_t r = classify("CLOSED", &policy);
    assert(r.kind == ESP8266_RESPONSE_CLOSED && r.link_id_valid && r.link_id == 0u);
    assert(classify("0,CLOSED", &policy).kind == ESP8266_RESPONSE_MALFORMED);
    policy.connection_mode_known = false;
    assert(classify("0,CLOSED", &policy).kind == ESP8266_RESPONSE_INFORMATION);
}

static void ap_tokens(esp8266_response_policy_t policy)
{
    static const char *const valid[] = {
        "+STA_CONNECTED:\"02:12:34:56:78:9a\"",
        "+STA_DISCONNECTED:\"FF:EE:DD:CC:BB:AA\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"192.168.4.2\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"0.0.0.0\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"255.255.255.255\""
    };
    static const char *const invalid[] = {
        "+STA_CONNECTED:",
        "+STA_CONNECTED:\"02:12:34:56:78:9g\"",
        "+STA_CONNECTED:\"02-12:34:56:78:9a\"",
        "+STA_CONNECTED:\"02:12:34:56:78:9a",
        "+STA_CONNECTED:\"02:12:34:56:78:9a\"X",
        "+STA_DISCONNECTED:02:12:34:56:78:9a",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"256.1.2.3\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"1.2.3\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"1..2.3\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"1.2.3.4.5\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"0000.2.3.4\"",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"1.2.3.4\"X",
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",1.2.3.4"
    };
    for (size_t i = 0u; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        const esp8266_response_result_t result = classify(valid[i], &policy);
        assert(result.status == ESP8266_OK && !result.link_id_valid);
        assert(result.kind == (ESP8266_ENABLE_WIFI_AP ?
            ESP8266_RESPONSE_AP_STATION : ESP8266_RESPONSE_INFORMATION));
    }
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const esp8266_response_result_t result = classify(invalid[i], &policy);
        assert(result.status == ESP8266_OK && !result.link_id_valid);
        assert(result.kind == (ESP8266_ENABLE_WIFI_AP ?
            ESP8266_RESPONSE_MALFORMED : ESP8266_RESPONSE_INFORMATION));
    }
    assert(classify("+STA_CONNECTED_EXTRA:0", &policy).kind == ESP8266_RESPONSE_INFORMATION);
}

static void recv_tokens(esp8266_response_policy_t policy)
{
    const esp8266_response_result_t r = classify("Recv 10 bytes", &policy);
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    assert(r.kind == ESP8266_RESPONSE_RECV_BYTES && r.recv_bytes == 10u && !r.link_id_valid);
    assert(classify("Recv 4294967295 bytes", &policy).recv_bytes == UINT32_MAX);
    static const char *const invalid[] = {
        "Recv  bytes", "Recv -1 bytes", "Recv 4294967296 bytes",
        "Recv 00000000000 bytes", "Recv 10 byte", "Recv 10 bytesX",
        "Recv 1 0 bytes", "Recv +10 bytes", "Recv 10 bytes "
    };
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(classify(invalid[i], &policy).kind == ESP8266_RESPONSE_MALFORMED);
    }
#else
    assert(r.kind == ESP8266_RESPONSE_INFORMATION);
#endif
}

static void server_full_tokens(esp8266_response_policy_t policy)
{
    policy.connection_mode_known = true;
    policy.multiple = true;
    policy.max_link_id = 4u;
    const bool enabled = ESP8266_ENABLE_TCP_SERVER &&
        policy.grammar == ESP8266_GRAMMAR_ESP_AT_2_3;
    const esp8266_response_result_t r = classify("Have 2 Connections", &policy);
    assert(r.kind == (enabled ? ESP8266_RESPONSE_SERVER_FULL : ESP8266_RESPONSE_INFORMATION));
    assert(!r.link_id_valid);
    static const char *const invalid[] = {
        "Have 0 Connections", "Have 6 Connections", "Have -1 Connections",
        "Have 4294967296 Connections", "Have  Connections", "Have 2 Connection",
        "Have 2 ConnectionsX", "Have +2 Connections"
    };
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(classify(invalid[i], &policy).kind ==
            (enabled ? ESP8266_RESPONSE_MALFORMED : ESP8266_RESPONSE_INFORMATION));
    }
    policy.multiple = false;
    assert(classify("Have 2 Connections", &policy).kind ==
        (enabled ? ESP8266_RESPONSE_MALFORMED : ESP8266_RESPONSE_INFORMATION));
    assert(classify("HaveX 2 Connections", &policy).kind == ESP8266_RESPONSE_INFORMATION);
}

static void diagnostic_tokens(esp8266_response_policy_t policy)
{
    const bool qualified = policy.grammar == ESP8266_GRAMMAR_ESP_AT_2_3;
    const esp8266_response_result_t r = classify("ERR CODE:0x0109aBcD", &policy);
    assert(r.kind == (qualified ? ESP8266_RESPONSE_ERROR_CODE : ESP8266_RESPONSE_INFORMATION));
    assert(!r.link_id_valid && r.error_code == (qualified ? UINT32_C(0x0109abcd) : 0u));
    static const char *const invalid[] = {
        "ERR CODE:0x0109000", "ERR CODE:0x010900000",
        "ERR CODE:0x0109000g", "ERR CODE:0x02090000",
        "ERR CODE:0X01090000", "ERR CODE:0x01090000 ",
        "ERR CODE: 0x01090000", "ERR CODE:"
    };
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        assert(classify(invalid[i], &policy).kind ==
            (qualified ? ESP8266_RESPONSE_MALFORMED : ESP8266_RESPONSE_INFORMATION));
    }
    assert(classify("+LINK_CONN:0,1", &policy).kind ==
        (qualified && ESP8266_ENABLE_NETWORK ?
            ESP8266_RESPONSE_LINK_DETAIL : ESP8266_RESPONSE_INFORMATION));
}

int main(void)
{
    esp8266_response_policy_t policy = {.grammar = ESP8266_GRAMMAR_ESP_AT_2_3};
    fixed_tokens(policy);
    connection_tokens(policy);
    ap_tokens(policy);
    recv_tokens(policy);
    server_full_tokens(policy);
    diagnostic_tokens(policy);
    policy.grammar = ESP8266_GRAMMAR_ESP_AT_2_2;
    fixed_tokens(policy);
    connection_tokens(policy);
    ap_tokens(policy);
    recv_tokens(policy);
    server_full_tokens(policy);
    diagnostic_tokens(policy);
    policy.grammar = ESP8266_GRAMMAR_UNKNOWN;
    assert(classify("OK", &policy).status == ESP8266_ERROR_UNSUPPORTED);
    const esp8266_const_buffer_t bad = {NULL, 1u};
    assert(esp8266_response_classify(&bad, &policy).status == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_response_classify(NULL, &policy).status == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_response_classify(&bad, NULL).status == ESP8266_ERROR_INVALID_ARG);
    puts("T02 exact response classification PASS");
    return 0;
}
