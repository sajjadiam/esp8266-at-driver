/** @file test_build_command.c
 * @brief Host verification of the pure AT text builder (synthetic qualified profiles).
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define SPAN(text) {(const uint8_t *)(text), sizeof(text) - 1u}
#define RULE {.required_capabilities = ESP8266_FW_BASE_AT, .supported = true}

static const esp8266_port_t port = {0};
static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT] = "AT",
    [ESP8266_CMD_GMR] = "AT+GMR",
    [ESP8266_CMD_ATE] = "ATE",
    [ESP8266_CMD_CWMODE] = "AT+CWMODE",
    [ESP8266_CMD_CWJAP] = "AT+CWJAP"
};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = RULE,
    [ESP8266_CMD_GMR][ESP8266_AT_EXECUTE] = RULE,
    [ESP8266_CMD_CWMODE] = {RULE, RULE, RULE, RULE},
    [ESP8266_CMD_CWJAP][ESP8266_AT_SET] = {
        .required_capabilities = ESP8266_FW_WIFI_STA, .supported = true
    },
    [ESP8266_CMD_ATE][ESP8266_AT_EXECUTE] = {
        .syntax = ESP8266_AT_SYNTAX_SUFFIX, .supported = true
    },
    [ESP8266_CMD_CIPSTART][ESP8266_AT_SET] = {
        .syntax = ESP8266_AT_SYNTAX_CUSTOM, .supported = true
    }
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .limits.max_command_length = 256u,
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};

/* Deliberately inject qualified state; probe is not implemented. Null port callbacks catch I/O. */
static esp8266_handle_t fixture(const esp8266_profile_t *selected)
{
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_WIFI_STA;
    return (esp8266_handle_t){
        .port = &port, .profile = selected, .state = ESP8266_STATE_READY,
        .synchronized = true, .session_id = 1u, .firmware_caps = {caps, caps}
    };
}

/* Check exact text, unchanged guard bytes, unchanged handle and input descriptor. */
static void check(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    size_t capacity,
    const char *expected
)
{
    uint8_t data[300];
    memset(data, 0xA5, sizeof(data));
    unsigned char before[sizeof(*handle)];
    memcpy(before, handle, sizeof(*handle));
    esp8266_buffer_t dest = {data, capacity};
    size_t written = SIZE_MAX;
    assert(esp8266_build_command(handle, request,
        &(const esp8266_command_output_t){.destination = &dest, .written = &written}) == ESP8266_OK);
    assert(written == strlen(expected));
    assert(memcmp(data, expected, written) == 0);
    for (size_t i = written; i < sizeof(data); ++i) {
        assert(data[i] == UINT8_C(0xA5));
    }
    assert(memcmp(before, handle, sizeof(*handle)) == 0);
    assert(dest.data == data && dest.capacity == capacity);
}

/* Failure must preserve every byte of output, written, and handle. */
static void reject(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    size_t capacity,
    esp8266_status_t expected
)
{
    uint8_t data[300];
    memset(data, 0xA5, sizeof(data));
    unsigned char before[sizeof(*handle)];
    memcpy(before, handle, sizeof(*handle));
    esp8266_buffer_t dest = {data, capacity};
    size_t written = SIZE_MAX;
    assert(esp8266_build_command(handle, request,
        &(const esp8266_command_output_t){.destination = &dest, .written = &written}) == expected);
    assert(written == SIZE_MAX);
    for (size_t i = 0u; i < sizeof(data); ++i) {
        assert(data[i] == UINT8_C(0xA5));
    }
    assert(memcmp(before, handle, sizeof(*handle)) == 0);
    assert(dest.data == data && dest.capacity == capacity);
}

static void test_forms(void)
{
    const esp8266_handle_t handle = fixture(&profile);
    const esp8266_command_request_t cases[] = {
        {.id = ESP8266_CMD_AT, .type = ESP8266_AT_EXECUTE},
        {.id = ESP8266_CMD_CWMODE, .type = ESP8266_AT_QUERY},
        {.id = ESP8266_CMD_CWMODE, .type = ESP8266_AT_SET, .parameters = SPAN("1")},
        {.id = ESP8266_CMD_CWMODE, .type = ESP8266_AT_TEST},
        {.id = ESP8266_CMD_ATE, .type = ESP8266_AT_EXECUTE, .parameters = SPAN("0")},
        {.id = ESP8266_CMD_ATE, .type = ESP8266_AT_EXECUTE, .parameters = SPAN("1")},
        {.id = ESP8266_CMD_CWJAP, .type = ESP8266_AT_SET,
         .parameters = SPAN("\"comma\\,backslash\\\\ssid\",\"password\"")}
    };
    const char *const expected[] = {
        "AT", "AT+CWMODE?", "AT+CWMODE=1", "AT+CWMODE=?", "ATE0", "ATE1",
        "AT+CWJAP=\"comma\\,backslash\\\\ssid\",\"password\""
    };
    for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
        const size_t n = strlen(expected[i]);
        for (size_t cap = 0u; cap < n; ++cap) {
            reject(&handle, &cases[i], cap, ESP8266_ERROR_BUFFER_OVERFLOW);
        }
        check(&handle, &cases[i], n, expected[i]);
        check(&handle, &cases[i], n + 1u, expected[i]);
    }
}

static void test_inputs(void)
{
    esp8266_handle_t handle = fixture(&profile);
    esp8266_command_request_t req = {.id = ESP8266_CMD_AT};
    uint8_t byte = 0u;
    esp8266_buffer_t dest = {&byte, 1u};
    size_t written = 0u;
    assert(esp8266_build_command(NULL, &req,
        &(const esp8266_command_output_t){.destination = &dest, .written = &written}) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_build_command(&handle, NULL,
        &(const esp8266_command_output_t){.destination = &dest, .written = &written}) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_build_command(&handle, &req,
        &(const esp8266_command_output_t){.destination = NULL, .written = &written}) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_build_command(&handle, &req,
        &(const esp8266_command_output_t){.destination = &dest, .written = NULL}) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_build_command(&handle, &req, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(written == 0u);
    handle.state = ESP8266_STATE_UNINITIALIZED;
    reject(&handle, &req, 32u, ESP8266_ERROR_NOT_INITIALIZED);
    handle.state = ESP8266_STATE_PROBING;
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_STATE);
    handle = fixture(&profile);
    handle.synchronized = false;
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_STATE);
    handle = fixture(&profile);
    handle.profile = NULL;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    handle = fixture(&profile);
    req.id = ESP8266_CMD_COUNT;
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
    req.id = ESP8266_CMD_AT;
    req.type = ESP8266_AT_TYPE_COUNT;
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
    req.type = ESP8266_AT_QUERY;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    req.type = ESP8266_AT_EXECUTE;
    req.parameters = (esp8266_const_buffer_t)SPAN("1");
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
    req.id = ESP8266_CMD_ATE;
    req.parameters = (esp8266_const_buffer_t)SPAN("2");
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
    req.parameters = (esp8266_const_buffer_t){NULL, 1u};
    reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
}

static void test_caps_and_table(void)
{
    esp8266_profile_t selected = profile;
    esp8266_handle_t handle = fixture(&selected);
    const esp8266_command_request_t req = {.id = ESP8266_CMD_GMR};
    static const char *const override[] = {[ESP8266_CMD_GMR] = "AT+VERSION"};
    handle.config.command_table = (esp8266_command_table_t){override, 3u};
    check(&handle, &req, 32u, "AT+VERSION");
    const esp8266_command_request_t at = {.id = ESP8266_CMD_AT};
    reject(&handle, &at, 32u, ESP8266_ERROR_UNSUPPORTED);
    handle.config.command_table = (esp8266_command_table_t){0};
    check(&handle, &req, 32u, "AT+GMR");
    handle.firmware_caps.known = 0u;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    handle = fixture(&selected);
    handle.firmware_caps.supported = 0u;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    handle = fixture(&selected);
    selected.commands = (esp8266_command_table_t){0};
#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
    check(&handle, &req, 32u, "AT+GMR");
#else
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
#endif
    selected.grammar = ESP8266_GRAMMAR_NONOS_AT;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    selected = profile;
    static const char *const short_table[] = {"AT"};
    selected.commands = (esp8266_command_table_t){short_table, 1u};
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    selected = profile;
    selected.rule_count = 1u;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
}

static void test_limits(void)
{
    esp8266_profile_t selected = profile;
    esp8266_handle_t handle = fixture(&selected);
    uint8_t parameters[255];
    memset(parameters, 'x', sizeof(parameters));
    esp8266_command_request_t req = {
        .id = ESP8266_CMD_CWJAP, .type = ESP8266_AT_SET,
        .parameters = {parameters, 245u}
    };
    char expected[255];
    memcpy(expected, "AT+CWJAP=", 9u);
    memset(expected + 9u, 'x', 245u);
    expected[254] = '\0';
    check(&handle, &req, 254u, expected);
    req.parameters.length = 246u;
    reject(&handle, &req, 300u, ESP8266_ERROR_BUFFER_OVERFLOW);
    req.parameters.length = SIZE_MAX;
    reject(&handle, &req, 300u, ESP8266_ERROR_BUFFER_OVERFLOW);
    req.parameters.length = 1u;
    for (unsigned int value = 0u; value <= 0x7Fu; ++value) {
        if (value >= 0x20u && value != 0x7Fu) {
            continue;
        }
        parameters[0] = (uint8_t)value;
        reject(&handle, &req, 32u, ESP8266_ERROR_INVALID_ARG);
    }
    parameters[0] = 'x';
    selected.limits.max_command_length = 0u;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
    selected.limits.max_command_length = 1u;
    reject(&handle, &req, 32u, ESP8266_ERROR_BUFFER_OVERFLOW);
    selected = profile;
    const esp8266_command_request_t gmr = {.id = ESP8266_CMD_GMR};
    static const char *const bad[] = {"AT\r", "AT+GMR?", "AT+GMR=1", "XYZ", "AT+", ""};
    for (size_t i = 0u; i < sizeof(bad) / sizeof(bad[0]); ++i) {
        const char *const table[] = {"AT", NULL, bad[i]};
        selected.commands = (esp8266_command_table_t){table, 3u};
        reject(&handle, &gmr, 32u, ESP8266_ERROR_INVALID_CONFIG);
    }
    selected = profile;
    static const char *const custom[] = {[ESP8266_CMD_CIPSTART] = "AT+CIPSTART"};
    selected.commands = (esp8266_command_table_t){custom, ESP8266_CMD_CIPSTART + 1u};
    req.id = ESP8266_CMD_CIPSTART;
    reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
}

#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
static bool default_stem_enabled(esp8266_command_id_t id)
{
    if (ESP8266_ENABLE_CUSTOM_AT) {
        return true;
    }
    switch (id) {
    case ESP8266_CMD_UART_CUR:
    case ESP8266_CMD_UART_DEF:
        return ESP8266_ENABLE_UART_RECONFIGURATION;
    case ESP8266_CMD_SYSSTORE:
        return ESP8266_ENABLE_WIFI || ESP8266_ENABLE_PERSISTENT_CONFIG;
    case ESP8266_CMD_SLEEP:
    case ESP8266_CMD_GSLP:
        return ESP8266_ENABLE_SLEEP;
    case ESP8266_CMD_CWMODE:
    case ESP8266_CMD_CWSTATE:
    case ESP8266_CMD_CWDHCP:
        return ESP8266_ENABLE_WIFI;
    case ESP8266_CMD_CWJAP:
    case ESP8266_CMD_CWQAP:
    case ESP8266_CMD_CWAUTOCONN:
    case ESP8266_CMD_CWRECONNCFG:
    case ESP8266_CMD_CWHOSTNAME:
    case ESP8266_CMD_CIPSTA:
    case ESP8266_CMD_CIPSTAMAC:
        return ESP8266_ENABLE_WIFI_STA;
    case ESP8266_CMD_CWLAP:
    case ESP8266_CMD_CWLAPOPT:
        return ESP8266_ENABLE_WIFI_SCAN;
    case ESP8266_CMD_CWSAP:
    case ESP8266_CMD_CWLIF:
    case ESP8266_CMD_CWQIF:
    case ESP8266_CMD_CWDHCPS:
    case ESP8266_CMD_CIPAP:
    case ESP8266_CMD_CIPAPMAC:
        return ESP8266_ENABLE_WIFI_AP;
    case ESP8266_CMD_CIPV6:
        return ESP8266_ENABLE_IPV6;
    case ESP8266_CMD_CIPSTATE:
    case ESP8266_CMD_CIPSTATUS:
    case ESP8266_CMD_CIPCLOSE:
    case ESP8266_CMD_CIPSEND:
    case ESP8266_CMD_CIPSENDEX:
    case ESP8266_CMD_CIPMUX:
    case ESP8266_CMD_CIPMODE:
    case ESP8266_CMD_CIPDINFO:
    case ESP8266_CMD_CIPRECVMODE:
        return ESP8266_ENABLE_NETWORK;
    case ESP8266_CMD_CIPSTART:
    case ESP8266_CMD_CIPSTARTEX:
        return ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS;
    case ESP8266_CMD_CIPSERVER:
    case ESP8266_CMD_CIPSERVERMAXCONN:
    case ESP8266_CMD_CIPSTO:
        return ESP8266_ENABLE_TCP_SERVER;
    case ESP8266_CMD_CIFSR:
        return ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK;
    case ESP8266_CMD_CIPRECVDATA:
    case ESP8266_CMD_CIPRECVLEN:
        return ESP8266_ENABLE_PASSIVE_RX;
    case ESP8266_CMD_CIPDOMAIN:
    case ESP8266_CMD_CIPDNS:
        return ESP8266_ENABLE_DNS;
    case ESP8266_CMD_PING:
        return ESP8266_ENABLE_PING;
    case ESP8266_CMD_CIPSSLCCONF:
    case ESP8266_CMD_CIPSSLCCN:
    case ESP8266_CMD_CIPSSLCSNI:
    case ESP8266_CMD_CIPSSLCALPN:
    case ESP8266_CMD_CIPSSLCPSK:
        return ESP8266_ENABLE_TLS;
    case ESP8266_CMD_CIPSNTPCFG:
    case ESP8266_CMD_CIPSNTPTIME:
        return ESP8266_ENABLE_SNTP;
    default:
        return true;
    }
}
#endif

/* Check ID-to-stem mapping only; synthetic rules do not claim firmware support. */
static void test_default_mapping(void)
{
#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
    static const char *const expected[ESP8266_CMD_COUNT] = {
        [ESP8266_CMD_AT] = "AT",
        [ESP8266_CMD_RST] = "AT+RST",
        [ESP8266_CMD_GMR] = "AT+GMR",
        [ESP8266_CMD_CMD] = "AT+CMD",
        [ESP8266_CMD_ATE] = "ATE",
        [ESP8266_CMD_RESTORE] = "AT+RESTORE",
        [ESP8266_CMD_UART_CUR] = "AT+UART_CUR",
        [ESP8266_CMD_UART_DEF] = "AT+UART_DEF",
        [ESP8266_CMD_SYSRAM] = "AT+SYSRAM",
        [ESP8266_CMD_SYSSTORE] = "AT+SYSSTORE",
        [ESP8266_CMD_SLEEP] = "AT+SLEEP",
        [ESP8266_CMD_GSLP] = "AT+GSLP",
        [ESP8266_CMD_CWMODE] = "AT+CWMODE",
        [ESP8266_CMD_CWSTATE] = "AT+CWSTATE",
        [ESP8266_CMD_CWJAP] = "AT+CWJAP",
        [ESP8266_CMD_CWQAP] = "AT+CWQAP",
        [ESP8266_CMD_CWLAP] = "AT+CWLAP",
        [ESP8266_CMD_CWLAPOPT] = "AT+CWLAPOPT",
        [ESP8266_CMD_CWSAP] = "AT+CWSAP",
        [ESP8266_CMD_CWLIF] = "AT+CWLIF",
        [ESP8266_CMD_CWQIF] = "AT+CWQIF",
        [ESP8266_CMD_CWDHCP] = "AT+CWDHCP",
        [ESP8266_CMD_CWDHCPS] = "AT+CWDHCPS",
        [ESP8266_CMD_CWAUTOCONN] = "AT+CWAUTOCONN",
        [ESP8266_CMD_CWRECONNCFG] = "AT+CWRECONNCFG",
        [ESP8266_CMD_CWHOSTNAME] = "AT+CWHOSTNAME",
        [ESP8266_CMD_CIPSTA] = "AT+CIPSTA",
        [ESP8266_CMD_CIPAP] = "AT+CIPAP",
        [ESP8266_CMD_CIPSTAMAC] = "AT+CIPSTAMAC",
        [ESP8266_CMD_CIPAPMAC] = "AT+CIPAPMAC",
        [ESP8266_CMD_CIPV6] = "AT+CIPV6",
        [ESP8266_CMD_CIPSTATE] = "AT+CIPSTATE",
        [ESP8266_CMD_CIPSTATUS] = "AT+CIPSTATUS",
        [ESP8266_CMD_CIPSTART] = "AT+CIPSTART",
        [ESP8266_CMD_CIPSTARTEX] = "AT+CIPSTARTEX",
        [ESP8266_CMD_CIPCLOSE] = "AT+CIPCLOSE",
        [ESP8266_CMD_CIPSEND] = "AT+CIPSEND",
        [ESP8266_CMD_CIPSENDEX] = "AT+CIPSENDEX",
        [ESP8266_CMD_CIPMUX] = "AT+CIPMUX",
        [ESP8266_CMD_CIPMODE] = "AT+CIPMODE",
        [ESP8266_CMD_CIPSERVER] = "AT+CIPSERVER",
        [ESP8266_CMD_CIPSERVERMAXCONN] = "AT+CIPSERVERMAXCONN",
        [ESP8266_CMD_CIPSTO] = "AT+CIPSTO",
        [ESP8266_CMD_CIFSR] = "AT+CIFSR",
        [ESP8266_CMD_CIPDINFO] = "AT+CIPDINFO",
        [ESP8266_CMD_CIPRECVMODE] = "AT+CIPRECVMODE",
        [ESP8266_CMD_CIPRECVDATA] = "AT+CIPRECVDATA",
        [ESP8266_CMD_CIPRECVLEN] = "AT+CIPRECVLEN",
        [ESP8266_CMD_CIPDOMAIN] = "AT+CIPDOMAIN",
        [ESP8266_CMD_CIPDNS] = "AT+CIPDNS",
        [ESP8266_CMD_PING] = "AT+PING",
        [ESP8266_CMD_CIPSSLCCONF] = "AT+CIPSSLCCONF",
        [ESP8266_CMD_CIPSSLCCN] = "AT+CIPSSLCCN",
        [ESP8266_CMD_CIPSSLCSNI] = "AT+CIPSSLCSNI",
        [ESP8266_CMD_CIPSSLCALPN] = "AT+CIPSSLCALPN",
        [ESP8266_CMD_CIPSSLCPSK] = "AT+CIPSSLCPSK",
        [ESP8266_CMD_CIPSNTPCFG] = "AT+CIPSNTPCFG",
        [ESP8266_CMD_CIPSNTPTIME] = "AT+CIPSNTPTIME",
    };
    esp8266_command_rule_t mapping_rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {0};
    for (size_t i = 0u; i < (size_t)ESP8266_CMD_COUNT; ++i) {
        mapping_rules[i][ESP8266_AT_EXECUTE].supported = true;
    }
    mapping_rules[ESP8266_CMD_ATE][ESP8266_AT_EXECUTE].syntax = ESP8266_AT_SYNTAX_SUFFIX;
    esp8266_profile_t selected = profile;
    selected.commands = (esp8266_command_table_t){0};
    selected.rules = (const esp8266_command_rule_t (*)[ESP8266_AT_TYPE_COUNT])mapping_rules;
    const esp8266_handle_t handle = fixture(&selected);
    for (size_t i = 0u; i < (size_t)ESP8266_CMD_COUNT; ++i) {
        esp8266_command_request_t req = {.id = (esp8266_command_id_t)i};
        if (i == (size_t)ESP8266_CMD_ATE) {
            req.parameters = (esp8266_const_buffer_t)SPAN("0");
            check(&handle, &req, 4u, "ATE0");
        } else if (default_stem_enabled(req.id)) {
            check(&handle, &req, strlen(expected[i]), expected[i]);
        } else {
            reject(&handle, &req, 32u, ESP8266_ERROR_UNSUPPORTED);
        }
    }
#endif
}

#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
/* Compare the complete command/form domain, including absent entries. */
static void test_compact_equivalence(void)
{
    esp8266_compact_rule_t entries[(size_t)ESP8266_CMD_COUNT * ESP8266_AT_TYPE_COUNT];
    size_t count = 0u;
    for (size_t i = 0u; i < (size_t)ESP8266_CMD_COUNT; ++i) {
        for (size_t j = 0u; j < (size_t)ESP8266_AT_TYPE_COUNT; ++j) {
            if (rules[i][j].supported) {
                entries[count++] = (esp8266_compact_rule_t){(uint16_t)i, (uint8_t)j, rules[i][j]};
            }
        }
    }
    esp8266_profile_t selected = profile;
    selected.rules = NULL;
    selected.rule_count = 0u;
    selected.compact_rules = entries;
    selected.compact_rule_count = count;
    const esp8266_handle_t dense = fixture(&profile), compact = fixture(&selected);
    for (size_t i = 0u; i < (size_t)ESP8266_CMD_COUNT; ++i) {
        for (size_t j = 0u; j < (size_t)ESP8266_AT_TYPE_COUNT; ++j) {
            for (size_t k = 0u; k < 2u; ++k) {
                const esp8266_command_request_t req = {
                    .id = (esp8266_command_id_t)i, .type = (esp8266_at_command_type_t)j,
                    .parameters = {(const uint8_t *)"1", k}
                };
                uint8_t a[64], b[64];
                memset(a, 0xA5, sizeof(a));
                memset(b, 0xA5, sizeof(b));
                esp8266_buffer_t da = {a, sizeof(a)}, db = {b, sizeof(b)};
                size_t na = SIZE_MAX, nb = SIZE_MAX;
                assert(esp8266_build_command(&dense, &req,
                    &(const esp8266_command_output_t){.destination = &da, .written = &na}) ==
                       esp8266_build_command(&compact, &req,
                           &(const esp8266_command_output_t){.destination = &db, .written = &nb}));
                assert(na == nb && !memcmp(a, b, sizeof(a)));
            }
        }
    }
    puts("PASS compact/dense builder equivalence (all IDs/forms)");
}
#endif

int main(void)
{
    test_forms();
    test_inputs();
    test_caps_and_table();
    test_limits();
    test_default_mapping();
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    test_compact_equivalence();
#endif
    puts("PASS API 05: forms, capacity sweep, table priority, caps, controls, wire limit");
    return 0;
}
