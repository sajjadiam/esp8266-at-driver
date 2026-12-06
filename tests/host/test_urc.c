/** @file test_urc.c
 * @brief T06 qualified observations, identity preservation and terminal ownership.
 */
#include "esp8266_urc.h"
#include "esp8266_transaction.h"
#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#define NOW UINT32_C(19)
static const esp8266_profile_t profile = {
    .grammar = ESP8266_GRAMMAR_ESP_AT_2_3,
    .limits.max_connections = 5u
};

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t line[32], chunk[32];
#if ESP8266_ENABLE_NETWORK
    esp8266_connection_t links[3];
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[2];
#endif
} fixture_t;

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->session_id = 7u;
    h->synchronized = true;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->fault.valid = true;
    h->fault.status = ESP8266_ERROR_UART;
    h->last_error = ESP8266_ERROR_UART;
#if ESP8266_ENABLE_WIFI_STA
    h->config.features |= ESP8266_FEATURE_WIFI | ESP8266_FEATURE_WIFI_STA;
    h->wifi.mode = ESP8266_WIFI_MODE_STATION;
    h->wifi.station = ESP8266_WIFI_STATE_DISCONNECTED;
#endif
#if ESP8266_ENABLE_NETWORK
    h->config.features |= ESP8266_ENABLE_TCP ? ESP8266_FEATURE_TCP :
        ESP8266_ENABLE_UDP ? ESP8266_FEATURE_UDP : ESP8266_FEATURE_TLS;
    h->config.network.connections = (esp8266_connection_storage_t){f->links, 3u};
    h->network.mode = ESP8266_CONNECTION_MODE_MULTIPLE;
    h->network.rx_mode = ESP8266_RX_MODE_ACTIVE;
    h->network.table_valid = true;
    for (size_t i = 0u; i < 2u; ++i) {
        f->links[i] = (esp8266_connection_t){
            .handle = { .session_id = 7u, .generation = 9u + (uint32_t)i,
                .link_id = (esp8266_link_id_t)i },
            .state = ESP8266_CONNECTION_OPEN, .buffered_rx_bytes = 12u,
            .firmware_pending_rx_bytes = 17u, .pending_rx_valid = true,
            .remote_valid = true
        };
    }
    f->links[2] = f->links[0];
    f->links[2].handle.session_id = 6u; /* Historical identity must not match. */
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    h->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    h->config.event_storage = (esp8266_event_storage_t){f->events, 2u};
#endif
}

static esp8266_status_t dispatch(fixture_t *f, esp8266_response_kind_t kind, unsigned int id)
{
    const esp8266_response_result_t r = {
        .kind = kind, .link_id = (esp8266_link_id_t)id, .link_id_valid = true
    };
    return esp8266_urc_dispatch(&f->h, &r, NOW);
}

static void test_rejections(void)
{
    fixture_t f;
    const esp8266_response_result_t r = {.kind = ESP8266_RESPONSE_READY};
    for (unsigned int i = 0u; i < 9u; ++i) {
        setup(&f);
        switch (i) {
        case 0u: f.h.state = ESP8266_STATE_UNINITIALIZED; break;
        case 1u: f.h.port = NULL; break;
        case 2u: f.h.state = ESP8266_STATE_PROBING; break;
        case 3u: f.h.synchronized = false; break;
        case 4u: f.h.session_id = 0u; break;
        case 5u: f.h.fault.latched = true; break;
        case 6u: f.h.profile = NULL; break;
        case 7u: f.h.parser.cr_pending = true; break;
        default: f.h.parser.state = ESP8266_PARSER_LOST; break;
        }
        unsigned char before[sizeof(f)];
        memcpy(before, &f, sizeof(f));
        assert(esp8266_urc_dispatch(&f.h, &r, NOW) != ESP8266_OK);
        assert(!memcmp(before, &f, sizeof(f)));
    }
    setup(&f);
    assert(esp8266_urc_dispatch(NULL, &r, NOW) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_urc_dispatch(&f.h, NULL, NOW) == ESP8266_ERROR_INVALID_ARG);
    assert(dispatch(&f, ESP8266_RESPONSE_OK, 0u) == ESP8266_ERROR_NO_DATA);
    assert(dispatch(&f, ESP8266_RESPONSE_SEND_FAIL, 0u) == ESP8266_ERROR_NO_DATA);
    assert(dispatch(&f, ESP8266_RESPONSE_MALFORMED, 0u) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.synchronized); /* Executor owns protocol error escalation. */
}

static void test_wifi(void)
{
    fixture_t f;
    setup(&f);
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_CONNECTED, 0u) == ESP8266_OK);
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_GOT_IPV6_LL, 0u) == ESP8266_OK);
#if ESP8266_ENABLE_WIFI_STA
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_CONNECTED);
#endif
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_GOT_IP, 0u) == ESP8266_OK);
#if ESP8266_ENABLE_WIFI_STA
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_GOT_IP);
#endif
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_GOT_IP, 0u) == ESP8266_OK);
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_DISCONNECT, 0u) == ESP8266_OK);
#if ESP8266_ENABLE_WIFI_STA
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_DISCONNECTED);
#endif
#if ESP8266_ENABLE_NETWORK
    assert(!f.h.network.table_valid);
    assert(f.links[0].state == ESP8266_CONNECTION_OPEN && f.links[0].buffered_rx_bytes == 12u);
#endif
#if ESP8266_ENABLE_EVENT_QUEUE && ESP8266_ENABLE_WIFI_STA
    assert(f.h.event_loss && f.h.dropped_events == 1u);
    esp8266_event_t e;
    assert(esp8266_take_event(&f.h, &e) == ESP8266_OK);
    assert(e.type == ESP8266_EVENT_WIFI_CONNECTED && e.data.wifi.state == ESP8266_WIFI_STATE_CONNECTED);
    assert(esp8266_take_event(&f.h, &e) == ESP8266_OK);
    assert(e.type == ESP8266_EVENT_WIFI_GOT_IP && e.timestamp_ms == NOW);
#endif
    assert(f.h.synchronized && f.h.state == ESP8266_STATE_READY);
}

static void test_optional_wifi(void)
{
    fixture_t f;
    setup(&f);
#if ESP8266_ENABLE_WIFI_STA
    f.h.config.features &= ~(ESP8266_FEATURE_WIFI | ESP8266_FEATURE_WIFI_STA);
    f.h.wifi.station = ESP8266_WIFI_STATE_GOT_IP;
#endif
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_DISCONNECT, 0u) == ESP8266_OK);
#if ESP8266_ENABLE_WIFI_STA
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_GOT_IP);
#endif
#if ESP8266_ENABLE_NETWORK
    assert(!f.h.network.table_valid);
#endif
#if ESP8266_ENABLE_WIFI_STA
    setup(&f);
    f.h.wifi.mode = ESP8266_WIFI_MODE_STA_AP;
    f.h.wifi.ap = ESP8266_AP_STATE_ACTIVE;
    f.h.wifi.station = ESP8266_WIFI_STATE_GOT_IP;
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_DISCONNECT, 0u) == ESP8266_OK);
    assert(f.h.wifi.mode == ESP8266_WIFI_MODE_STA_AP);
    assert(f.h.wifi.ap == ESP8266_AP_STATE_ACTIVE);
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_DISCONNECTED);
#if ESP8266_ENABLE_NETWORK
    assert(!f.h.network.table_valid && f.links[0].state == ESP8266_CONNECTION_OPEN);
#endif
    setup(&f);
    f.h.wifi.mode = ESP8266_WIFI_MODE_SOFTAP;
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_CONNECTED, 0u) == ESP8266_OK);
    assert(f.h.wifi.mode == ESP8266_WIFI_MODE_UNKNOWN);
#if ESP8266_ENABLE_NETWORK
    assert(!f.h.network.table_valid);
#endif
    setup(&f);
    f.h.wifi.station = ESP8266_WIFI_STATE_GOT_IP;
    assert(dispatch(&f, ESP8266_RESPONSE_WIFI_CONNECTED, 0u) == ESP8266_OK);
    assert(f.h.wifi.station == ESP8266_WIFI_STATE_CONNECTED);
#if ESP8266_ENABLE_NETWORK
    assert(!f.h.network.table_valid);
#endif
#endif
}

#if ESP8266_ENABLE_NETWORK
static void test_links(void)
{
    fixture_t f;
    setup(&f);
    assert(dispatch(&f, ESP8266_RESPONSE_CLOSED, 0u) == ESP8266_OK);
    assert(f.links[0].state == ESP8266_CONNECTION_CLOSED && !f.links[0].pending_rx_valid);
    assert(f.links[0].handle.generation == 9u && f.links[0].buffered_rx_bytes == 12u);
    assert(f.links[0].firmware_pending_rx_bytes == 17u && f.links[0].remote_valid);
    assert(f.links[1].state == ESP8266_CONNECTION_OPEN && f.links[2].state == ESP8266_CONNECTION_OPEN);
    assert(f.h.network.table_valid);
    esp8266_snapshot_t snapshot;
    assert(esp8266_get_snapshot(&f.h, &snapshot) == ESP8266_OK);
    assert(snapshot.network.connection_table_valid && snapshot.network.open_connections == 1u);
    assert(dispatch(&f, ESP8266_RESPONSE_CLOSED, 0u) == ESP8266_OK);
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t e;
    assert(esp8266_take_event(&f.h, &e) == ESP8266_OK);
    assert(e.type == ESP8266_EVENT_CONNECTION_CLOSED && e.data.connection.connection.generation == 9u);
    assert(esp8266_take_event(&f.h, &e) == ESP8266_ERROR_NO_DATA);
#endif
    assert(dispatch(&f, ESP8266_RESPONSE_CONNECT, 0u) == ESP8266_OK);
    assert(!f.h.network.table_valid && f.links[0].state == ESP8266_CONNECTION_CLOSED);
    assert(esp8266_get_snapshot(&f.h, &snapshot) == ESP8266_OK);
    assert(!snapshot.network.connection_table_valid);
    for (unsigned int i = 0u; i < 5u; ++i) {
        setup(&f);
        unsigned int id = 0u;
        switch (i) {
        case 0u: id = 4u; break; /* Untracked. */
        case 1u: id = 5u; break; /* Out of profile limit. */
        case 2u: f.links[2] = f.links[0]; break; /* Duplicate current identity. */
        case 3u: f.h.network.mode = ESP8266_CONNECTION_MODE_UNKNOWN; break;
        default: f.links[0].state = ESP8266_CONNECTION_UNKNOWN; break;
        }
        assert(dispatch(&f, ESP8266_RESPONSE_CLOSED, id) == ESP8266_OK);
        assert(!f.h.network.table_valid);
        assert(f.links[0].state != ESP8266_CONNECTION_CLOSED);
    }
#if ESP8266_ENABLE_EVENT_QUEUE
    setup(&f);
    f.h.event_queue.count = 2u;
    f.h.dropped_events = UINT32_MAX;
    f.events[0].type = ESP8266_EVENT_ERROR;
    assert(dispatch(&f, ESP8266_RESPONSE_CLOSED, 0u) == ESP8266_OK);
    assert(f.h.event_loss && f.h.dropped_events == UINT32_MAX);
    assert(f.events[0].type == ESP8266_EVENT_ERROR);
    assert(f.links[0].state == ESP8266_CONNECTION_CLOSED);
#endif
    setup(&f);
    f.h.config.features = 0u;
    assert(dispatch(&f, ESP8266_RESPONSE_CLOSED, 0u) == ESP8266_OK);
    assert(f.h.network.table_valid && f.links[0].state == ESP8266_CONNECTION_OPEN);
}
#endif

static void test_restart(void)
{
    fixture_t f;
    for (unsigned int i = 0u; i < 2u; ++i) {
        setup(&f);
        f.h.tx_quiescence_required = true;
        f.h.terminal.state = ESP8266_MAILBOX_RESERVED;
        f.h.transaction.id = 42u;
        f.h.transaction.session_id = 7u;
        f.h.transaction.state = ESP8266_TRANSACTION_WAIT_RESPONSE;
        f.h.transaction.wire_exposed = true;
        assert(dispatch(&f, i ? ESP8266_RESPONSE_RESTART : ESP8266_RESPONSE_READY, 0u) ==
            ESP8266_ERROR_SYNC_LOST);
        assert(f.h.state == ESP8266_STATE_UNSYNCHRONIZED && !f.h.synchronized);
        assert(f.h.parser.state == ESP8266_PARSER_LOST && f.h.tx_quiescence_required);
        assert(f.h.session_id == 7u && f.h.fault.status == ESP8266_ERROR_UART);
        assert(f.h.last_error == ESP8266_ERROR_UART && f.h.terminal.state == ESP8266_MAILBOX_RESERVED);
#if ESP8266_ENABLE_NETWORK
        assert(!f.h.network.table_valid && f.h.network.mode == ESP8266_CONNECTION_MODE_UNKNOWN);
        assert(f.links[0].buffered_rx_bytes == 12u);
#endif
#if ESP8266_ENABLE_WIFI
        assert(f.h.wifi.mode == ESP8266_WIFI_MODE_UNKNOWN && f.h.wifi.station == ESP8266_WIFI_STATE_UNKNOWN);
#endif
        const esp8266_transaction_decision_t d = {ESP8266_ERROR_SYNC_LOST, ESP8266_OUTCOME_UNKNOWN};
        assert(esp8266_transaction_publish(&f.h, &d, NOW) == ESP8266_OK);
        esp8266_transaction_result_t result;
        assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
        assert(result.session_id == 7u && result.transaction_id == 42u);
        assert(result.outcome == ESP8266_OUTCOME_UNKNOWN);
#if ESP8266_ENABLE_EVENT_QUEUE
        esp8266_event_t e;
        assert(esp8266_take_event(&f.h, &e) == ESP8266_OK);
        assert(e.type == (i ? ESP8266_EVENT_STATE_CHANGED : ESP8266_EVENT_MODULE_READY));
#endif
    }
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
static void test_active_send(void)
{
    fixture_t f;
    for (unsigned int i = 0u; i < 5u; ++i) {
        setup(&f);
        f.h.terminal.state = ESP8266_MAILBOX_RESERVED;
        f.h.transaction = (esp8266_transaction_context_t){
            .id = 41u, .session_id = 7u, .state = ESP8266_TRANSACTION_PAYLOAD_TX,
            .command.completion = ESP8266_COMPLETION_PROMPT_SEND,
            .target = f.links[0].handle, .wire_exposed = true, .payload_offset = 3u
        };
        const esp8266_response_kind_t kind = i == 2u ? ESP8266_RESPONSE_CONNECT :
            i == 3u ? ESP8266_RESPONSE_WIFI_DISCONNECT : ESP8266_RESPONSE_CLOSED;
        const esp8266_status_t status = dispatch(&f, kind, i == 1u ? 1u : i == 4u ? 4u : 0u);
        assert(status == (i == 1u ? ESP8266_OK : ESP8266_ERROR_CONNECTION_LOST));
        assert(f.h.terminal.state == ESP8266_MAILBOX_RESERVED);
        if (status != ESP8266_OK) {
            const esp8266_transaction_decision_t d = {status, ESP8266_OUTCOME_UNKNOWN};
            assert(esp8266_transaction_publish(&f.h, &d, NOW) == ESP8266_OK);
            assert(f.h.terminal.result.bytes_accepted == 3u && !f.h.synchronized);
        }
    }
}
#endif

/* One real parser/classifier chain: URC before a trailing command response. */
static void test_line_chain(void)
{
    fixture_t f;
    setup(&f);
    const char wire[] = "WIFI DISCONNECT\r\nOK\r\n";
    memcpy(f.chunk, wire, sizeof(wire) - 1u);
    f.h.parser.chunk_length = sizeof(wire) - 1u;
    const esp8266_dispatch_input_t input = {.now = NOW, .frame_ms = 100u, .max_bytes = 32u};
    const esp8266_response_policy_t policy = {.grammar = ESP8266_GRAMMAR_ESP_AT_2_3};
    unsigned int lines = 0u;
    while (f.h.parser.chunk_offset < f.h.parser.chunk_length) {
        const esp8266_dispatch_result_t token = esp8266_parser_dispatch(
            &f.h.parser, &f.h.config.workspace, &input);
        assert(token.status == ESP8266_OK && token.consumed == 1u);
        if (token.kind != ESP8266_PARSE_LINE) {
            continue;
        }
        const esp8266_response_result_t r = esp8266_response_classify(&token.bytes, &policy);
        const esp8266_status_t status = esp8266_urc_dispatch(&f.h, &r, NOW);
        assert(status == (lines ? ESP8266_ERROR_NO_DATA : ESP8266_OK));
        ++lines;
    }
    assert(lines == 2u && f.h.synchronized);
}

int main(void)
{
    test_rejections();
    test_wifi();
    test_optional_wifi();
#if ESP8266_ENABLE_NETWORK
    test_links();
#endif
    test_restart();
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
    test_active_send();
#endif
    test_line_chain();
    puts("T06 URC dispatch PASS");
    return 0;
}
