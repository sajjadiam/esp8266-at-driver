/** @file test_server_links.c
 * @brief Actual URC dispatch, inbound identity and record preservation.
 */
#include "esp8266_server_links.h"
#include "esp8266_urc.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
#define CAPS (ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX)
static const esp8266_port_t port = {0};
static const esp8266_profile_t profile = {
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3,
    .capabilities = {CAPS | ESP8266_FW_TCP_SERVER, CAPS | ESP8266_FW_TCP_SERVER},
    .limits.max_connections = 5u
};
typedef struct {
    esp8266_handle_t h;
    esp8266_connection_t slots[5];
    uint8_t rx[5][16];
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[1];
#endif
} fixture_t;

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    esp8266_handle_t *h = &f->h;
    h->port = &port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->firmware_caps = (esp8266_firmware_caps_t){CAPS, CAPS};
    h->config.features = ESP8266_FEATURE_TCP | ESP8266_FEATURE_RX_LINEAR;
    h->config.network.connections = (esp8266_connection_storage_t){f->slots, 5u};
    h->network = (esp8266_network_context_t){
        .mode = ESP8266_CONNECTION_MODE_MULTIPLE, .rx_mode = ESP8266_RX_MODE_ACTIVE,
        .table_valid = true, .remote_info_known = true,
        .server = {.session_id = 7u, .phase = ESP8266_SERVER_LISTENING,
            .listener = ESP8266_LISTENER_ACTIVE, .inbound_owned = true,
            .limit_confirmed = true, .timeout_confirmed = true,
            .port = 8080u, .max_connections = 2u}
    };
    for (size_t i = 0u; i < 5u; ++i) {
        f->slots[i].rx.mode = ESP8266_RX_STORAGE_LINEAR;
        f->slots[i].rx.buffer = (esp8266_buffer_t){f->rx[i], sizeof(f->rx[i])};
    }
#if ESP8266_ENABLE_EVENT_QUEUE
    h->config.features |= ESP8266_FEATURE_EVENT_QUEUE;
    h->config.event_storage = (esp8266_event_storage_t){f->events, 1u};
#endif
}

static void dispatch(fixture_t *f, esp8266_response_kind_t kind, esp8266_link_id_t id)
{
    const esp8266_response_result_t r = {.kind = kind, .link_id = id, .link_id_valid = true};
    assert(esp8266_urc_dispatch(&f->h, &r, 19u) == ESP8266_OK);
}

static void connect(fixture_t *f, esp8266_link_id_t id)
{
    dispatch(f, ESP8266_RESPONSE_CONNECT, id);
}

static void test_identity(void)
{
    fixture_t f;
    setup(&f);
    connect(&f, 4u);
    assert(f.h.network.table_valid && f.slots[4].state == ESP8266_CONNECTION_OPEN);
    assert(f.slots[4].handle.generation == 1u && f.slots[4].handle.link_id == 4u);
    assert(f.slots[4].role == ESP8266_ROLE_SERVER_ACCEPTED && f.slots[4].local_port == 8080u);
    assert(!f.slots[4].remote_valid && f.slots[4].rx.buffer.data == f.rx[4]);
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t e;
    assert(esp8266_take_event(&f.h, &e) == ESP8266_OK);
    assert(e.type == ESP8266_EVENT_CONNECTION_OPENED && e.data.connection.connection.link_id == 4u);
#endif
    const esp8266_connection_handle_t old = f.slots[4].handle;
    dispatch(&f, ESP8266_RESPONSE_CLOSED, 4u);
    connect(&f, 4u);
    assert(f.h.network.table_valid && f.slots[4].handle.generation == 2u);
    esp8266_connection_t record;
    assert(esp8266_get_connection(&f.h, &old, &record) == ESP8266_ERROR_CONNECTION_LOST);
#if ESP8266_ENABLE_EVENT_QUEUE
    assert(f.h.event_loss); /* Full queue is not an excuse to drop ownership. */
#endif
    connect(&f, 1u);
    assert(f.h.network.table_valid && f.slots[1].state == ESP8266_CONNECTION_OPEN);
    connect(&f, 0u);
    assert(!f.h.network.table_valid && f.slots[0].state == ESP8266_CONNECTION_UNKNOWN);
}

static void test_window(void)
{
    fixture_t f;
    setup(&f);
    esp8266_server_state_t *s = &f.h.network.server;
    s->phase = ESP8266_SERVER_START;
    s->listener = ESP8266_LISTENER_POSSIBLE;
    s->active_id = 3u;
    f.h.terminal.state = ESP8266_MAILBOX_RESERVED;
    f.h.transaction.id = 3u;
    f.h.transaction.session_id = 7u;
    f.h.transaction.wire_exposed = true;
    connect(&f, 0u);
    assert(f.h.network.table_valid && f.slots[0].state == ESP8266_CONNECTION_OPEN);
    setup(&f);
    s->phase = ESP8266_SERVER_START;
    s->listener = ESP8266_LISTENER_POSSIBLE;
    s->active_id = 3u;
    f.h.terminal.state = ESP8266_MAILBOX_RESERVED;
    f.h.transaction.id = 3u;
    f.h.transaction.session_id = 7u;
    connect(&f, 0u);
    assert(!f.h.network.table_valid && f.slots[0].state == ESP8266_CONNECTION_UNKNOWN);
    setup(&f);
    connect(&f, 1u);
    s->phase = ESP8266_SERVER_STOPPED;
    s->listener = ESP8266_LISTENER_ABSENT;
    dispatch(&f, ESP8266_RESPONSE_CLOSED, 1u);
    assert(f.h.network.table_valid && f.slots[1].state == ESP8266_CONNECTION_CLOSED);
    connect(&f, 0u);
    assert(!f.h.network.table_valid);
}

static void test_conflicts(void)
{
    fixture_t f;
    for (unsigned int i = 0u; i < 10u; ++i) {
        setup(&f);
        connect(&f, 2u);
        if (i != 0u) {
            dispatch(&f, ESP8266_RESPONSE_CLOSED, 2u);
        }
        switch (i) {
        case 0u: break; /* Duplicate OPEN. */
        case 1u: f.slots[2].buffered_rx_bytes = 1u; break;
        case 2u: f.slots[2].handle.generation = UINT32_MAX; break;
        case 3u: f.slots[2].rx_data_lost = true; break;
        case 4u: f.slots[2].firmware_pending_rx_bytes = 1u; break;
        case 5u: f.slots[2].rx.buffer.capacity = 0u; break;
        case 6u: f.h.network.rx_target = f.slots[2].handle; break;
        case 7u: f.slots[3] = f.slots[2]; break;
        case 8u: f.h.network.server.session_id = 6u; break;
        default: f.slots[2].role = ESP8266_ROLE_CLIENT; break;
        }
        unsigned char before[sizeof(f.slots)];
        memcpy(before, f.slots, sizeof(f.slots));
        connect(&f, 2u);
        assert(!f.h.network.table_valid);
        assert(f.h.network.server.phase == ESP8266_SERVER_UNKNOWN);
        assert(!memcmp(before, f.slots, sizeof(f.slots)));
    }
}
#endif

int main(void)
{
#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
    test_identity();
    test_window();
    test_conflicts();
    puts("PASS (server inbound ownership)");
#else
    puts("PASS (server inbound ownership excluded)");
#endif
    return 0;
}
