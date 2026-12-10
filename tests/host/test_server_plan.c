/** @file test_server_plan.c
 * @brief Pure server admission planning with a synthetic qualified profile.
 */
#include "esp8266_server.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
#define CAPS (ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE | \
    ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX)
#define SET_RULE {.supported = true, .effects = ESP8266_AT_EFFECT_NETWORK}
static const esp8266_port_t port = {0};
static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_CIPSERVER] = "AT+CIPSERVER",
    [ESP8266_CMD_CIPSERVERMAXCONN] = "AT+CIPSERVERMAXCONN",
    [ESP8266_CMD_CIPSTO] = "AT+CIPSTO"
};
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_QUERY] = {.supported = true},
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSERVERMAXCONN][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSTO][ESP8266_AT_SET] = SET_RULE
};
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT}, .rules = rules, .rule_count = ESP8266_CMD_COUNT,
    .capabilities = {CAPS | ESP8266_FW_TCP_SERVER, CAPS | ESP8266_FW_TCP_SERVER},
    .limits = {.max_connections = 5u, .max_command_length = 64u},
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};
static esp8266_connection_t slots[5];
static uint8_t rx[5][16];
static uint8_t work[64];

static esp8266_handle_t fixture(void)
{
    memset(slots, 0, sizeof(slots));
    for (size_t i = 0u; i < 5u; ++i) {
        slots[i].rx.mode = ESP8266_RX_STORAGE_LINEAR;
        slots[i].rx.buffer = (esp8266_buffer_t){rx[i], sizeof(rx[i])};
    }
    return (esp8266_handle_t){
        .port = &port, .profile = &profile, .state = ESP8266_STATE_READY,
        .synchronized = true, .session_id = 1u, .next_transaction_id = 1u,
        .firmware_caps = {CAPS, CAPS},
        .config = {.features = ESP8266_FEATURE_TCP | ESP8266_FEATURE_RX_LINEAR,
            .workspace.command = {work, sizeof(work)}, .network.connections = {slots, 5u}},
        .network = {.table_valid = true, .mode = ESP8266_CONNECTION_MODE_MULTIPLE,
            .rx_mode = ESP8266_RX_MODE_ACTIVE, .remote_info_known = true}
    };
}

static void check(const esp8266_server_text_t *text, const char *expected)
{
    assert(text->length == strlen(expected));
    assert(memcmp(text->data, expected, text->length) == 0);
}

static void reject(const esp8266_handle_t *h, const esp8266_server_config_t *config,
                   uint16_t timeout, esp8266_status_t expected)
{
    esp8266_server_plan_t plan;
    uint8_t before[sizeof(plan)];
    memset(&plan, 0xA5, sizeof(plan));
    memcpy(before, &plan, sizeof(plan));
    const esp8266_server_start_request_t request = {
        .config = *config, .timeout_s = timeout, .overall_ms = 500u
    };
    assert(esp8266_server_plan(h, &request, &plan) == expected);
    assert(memcmp(before, &plan, sizeof(plan)) == 0);
}

static void test_plan(void)
{
    esp8266_handle_t h = fixture();
    const esp8266_server_config_t config = {65535u, 2u, ESP8266_TRANSPORT_TCP};
    esp8266_server_plan_t plan;
    uint8_t before[sizeof(h)];
    uint8_t records[sizeof(slots)];
    memcpy(before, &h, sizeof(h));
    memcpy(records, slots, sizeof(slots));
    memset(work, 0xA5, sizeof(work));
    esp8266_server_start_request_t request = {
        .config = config, .timeout_s = 7200u, .overall_ms = 500u
    };
    assert(esp8266_server_plan(&h, &request, &plan) == ESP8266_OK);
    check(&plan.query, "AT+CIPSERVER?");
    check(&plan.limit, "AT+CIPSERVERMAXCONN=2");
    check(&plan.start, "AT+CIPSERVER=1,65535");
    check(&plan.timeout, "AT+CIPSTO=7200");
    check(&plan.stop, "AT+CIPSERVER=0,0");
    assert(memcmp(before, &h, sizeof(h)) == 0);
    assert(memcmp(records, slots, sizeof(slots)) == 0);
    for (size_t i = 0u; i < sizeof(work); ++i) {
        assert(work[i] == UINT8_C(0xA5));
    }
    request.timeout_s = 0u;
    assert(esp8266_server_plan(&h, &request, &plan) == ESP8266_OK);
    check(&plan.timeout, "AT+CIPSTO=0");
    reject(&h, &config, 7201u, ESP8266_ERROR_INVALID_ARG);
    const esp8266_server_config_t bad = {0u, 1u, ESP8266_TRANSPORT_TCP};
    reject(&h, &bad, 1u, ESP8266_ERROR_INVALID_ARG);
    const esp8266_server_config_t too_many = {80u, 6u, ESP8266_TRANSPORT_TCP};
    reject(&h, &too_many, 1u, ESP8266_ERROR_INVALID_CONFIG);
    const esp8266_server_config_t tls = {80u, 1u, ESP8266_TRANSPORT_TLS};
    reject(&h, &tls, 1u, ESP8266_ERROR_UNSUPPORTED);

    h.config.network.connections.capacity = 2u;
    reject(&h, &config, 1u, ESP8266_ERROR_INVALID_CONFIG);
    h = fixture();
    slots[4].rx.buffer.capacity = 0u;
    reject(&h, &config, 1u, ESP8266_ERROR_INVALID_STATE);
    h = fixture();
    slots[4].state = ESP8266_CONNECTION_OPEN;
    reject(&h, &config, 1u, ESP8266_ERROR_INVALID_STATE);
    h = fixture();
    slots[4].handle.generation = UINT32_MAX;
    reject(&h, &config, 1u, ESP8266_ERROR_INVALID_STATE);
    h = fixture();
    h.network.mode = ESP8266_CONNECTION_MODE_SINGLE;
    reject(&h, &config, 1u, ESP8266_ERROR_UNSUPPORTED);
    h = fixture();
    h.firmware_caps.known &= ~ESP8266_FW_MULTI_CONNECTION;
    reject(&h, &config, 1u, ESP8266_ERROR_UNSUPPORTED);
    h = fixture();
    h.parser.line_length = 1u;
    reject(&h, &config, 1u, ESP8266_ERROR_INVALID_STATE);
    h = fixture();
    h.terminal.state = ESP8266_MAILBOX_PENDING;
    reject(&h, &config, 1u, ESP8266_ERROR_BUSY);
    h = fixture();
    h.config.workspace.command.capacity = 10u;
    reject(&h, &config, 1u, ESP8266_ERROR_BUFFER_OVERFLOW);
    h = fixture();
    esp8266_profile_t alternate = profile;
    alternate.rule_count = (size_t)ESP8266_CMD_CIPSERVERMAXCONN;
    h.profile = &alternate;
    reject(&h, &config, 1u, ESP8266_ERROR_UNSUPPORTED);
    h = fixture();
    const char *const wrong[ESP8266_CMD_COUNT] = {
        [ESP8266_CMD_CIPSERVER] = "AT+OTHER"
    };
    h.config.command_table = (esp8266_command_table_t){wrong, ESP8266_CMD_COUNT};
    reject(&h, &config, 1u, ESP8266_ERROR_UNSUPPORTED);
}
#endif

int main(void)
{
#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
    test_plan();
    puts("PASS (server planning)");
#else
    puts("PASS (server planning excluded)");
#endif
    return 0;
}
