/** @file test_server_executor.c
 * @brief Actual READY process, exclusive child admission and early binary RX.
 */
#include "esp8266_server_executor.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
#define CAPS (ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE | \
    ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX)
#define SET_RULE {.supported = true, .effects = ESP8266_AT_EFFECT_NETWORK}
static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_CIPSERVER] = "AT+CIPSERVER",
    [ESP8266_CMD_CIPSERVERMAXCONN] = "AT+CIPSERVERMAXCONN",
    [ESP8266_CMD_CIPSTO] = "AT+CIPSTO",
    [ESP8266_CMD_CIPSEND] = "AT+CIPSEND",
    [ESP8266_CMD_CIPCLOSE] = "AT+CIPCLOSE"
};
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
static const esp8266_compact_rule_t rules[] = {
    {ESP8266_CMD_CIPCLOSE, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSEND, ESP8266_AT_SET, {.supported = true,
        .effects = ESP8266_AT_EFFECT_NETWORK, .completion = ESP8266_COMPLETION_PROMPT_SEND}},
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_QUERY, {.supported = true}},
    {ESP8266_CMD_CIPSERVER, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSERVERMAXCONN, ESP8266_AT_SET, SET_RULE},
    {ESP8266_CMD_CIPSTO, ESP8266_AT_SET, SET_RULE}
};
#else
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_QUERY] = {.supported = true},
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSERVERMAXCONN][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSTO][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPCLOSE][ESP8266_AT_SET] = SET_RULE,
    [ESP8266_CMD_CIPSEND][ESP8266_AT_SET] = {.supported = true,
        .effects = ESP8266_AT_EFFECT_NETWORK, .completion = ESP8266_COMPLETION_PROMPT_SEND}
};
#endif
static const esp8266_profile_t profile = {
    .commands = {stems, ESP8266_CMD_COUNT},
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    .compact_rules = rules, .compact_rule_count = sizeof(rules) / sizeof(rules[0]),
#else
    .rules = rules, .rule_count = ESP8266_CMD_COUNT,
#endif
    .capabilities = {CAPS | ESP8266_FW_TCP_SERVER, CAPS | ESP8266_FW_TCP_SERVER},
    .limits = {.max_connections = 5u, .max_command_length = 64u, .max_frame_length = 16u, .max_send_length = 16u},
    .family = ESP8266_FIRMWARE_ESP_AT, .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
};
static const char *const commands[] = {
    "AT+CIPSERVER?\r\n", "AT+CIPSERVERMAXCONN=2\r\n",
    "AT+CIPSERVER=1,8080\r\n", "AT+CIPSTO=60\r\n",
    "AT+CIPSEND=4,3\r\n", "xyz", "AT+CIPCLOSE=4\r\n", "AT+CIPSERVER=0,0\r\n"
};
static const char *const responses[] = {
    "+CIPSERVER:0\r\nOK\r\n", "OK\r\n", "4,CONNECT\r\n+IPD,4,3:abc\r\nOK\r\n", "OK\r\n",
    "1,CONNECT\r\n+IPD,1,2:uv\r\nOK\r\n>", "\r\nRecv 3 bytes\r\nSEND OK\r\n",
    "1,CLOSED\r\n4,CLOSED\r\nOK\r\n", "OK\r\n"
};
typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_connection_t links[5];
    uint8_t rx[5][16], line[64], wire[64], chunk[64];
    const char *incoming;
    size_t read_offset, written, phase;
    esp8266_time_t now;
    bool silence, present, reuse_during_close, uart_fault, ten_byte_send;
    const char *send_reply;
#if ESP8266_ENABLE_WIFI_AP
    bool ap_notifications;
#endif
} fixture_t;

static uint32_t clock_now(void *context)
{
    return ((fixture_t *)context)->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    if (f->uart_fault) {
        return (esp8266_rx_result_t){0u, 0u, ESP8266_IO_ERROR};
    }
    /* A status-only probe can pass NULL with zero capacity while bytes remain. */
    if (!capacity || !f->incoming) {
        return (esp8266_rx_result_t){0u, 0u, ESP8266_IO_OK};
    }
    assert(data);
    const size_t left = strlen(f->incoming) - f->read_offset;
    const size_t n = left < capacity ? left : capacity;
    memcpy(data, f->incoming + f->read_offset, n);
    f->read_offset += n;
    if (n == left) {
        f->incoming = NULL;
        f->read_offset = 0u;
    }
    return (esp8266_rx_result_t){n, 0u, ESP8266_IO_OK};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    assert(f->phase < sizeof(commands) / sizeof(commands[0]));
    const char *expected = commands[f->phase];
    if (f->ten_byte_send && f->phase == 4u) {
        expected = "AT+CIPSEND=4,10\r\n";
    } else if (f->ten_byte_send && f->phase == 5u) {
        expected = "1234567890";
    }
    assert(length <= strlen(expected) - f->written);
    assert(!memcmp(expected + f->written, data, length));
    if (f->phase == 2u) {
        assert(f->h.network.server.inbound_owned);
    }
    f->written += length;
    if (f->written == strlen(expected)) {
        assert(!f->incoming);
        if (!f->silence) {
            f->incoming = f->present && !f->phase ? "+CIPSERVER:1,80\r\nOK\r\n" : responses[f->phase];
#if ESP8266_ENABLE_WIFI_AP
            if (f->ap_notifications && !f->phase) {
                f->incoming = "+STA_CONNECTED:\"02:12:34:56:78:9a\"\r\n+CIPSERVER:0\r\nOK\r\n";
            }
            if (f->ap_notifications && f->phase == 2u) {
                f->incoming = "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"192.168.4.2\"\r\nOK\r\n";
            }
#endif
            if (f->ten_byte_send && f->phase == 4u) {
                f->incoming = "AT+CIPSEND=4,10\r\n\r\nOK\r\n\r\n>";
            }
            if (f->ten_byte_send && f->phase == 5u) {
                f->incoming = f->send_reply;
            }
            if (f->reuse_during_close && f->phase == 6u) {
                f->incoming = "4,CLOSED\r\n4,CONNECT\r\nOK\r\n";
            }
        }
        f->written = 0u;
        ++f->phase;
    }
    return (esp8266_tx_result_t){length, ESP8266_IO_OK};
}

static esp8266_io_status_t idle(void *context)
{
    (void)context;
    return ESP8266_IO_OK;
}

static void setup(fixture_t *f)
{
    *f = (fixture_t){0};
    f->now = UINT32_MAX - 20u;
    f->port.context = f;
    f->port.required = (esp8266_required_ops_t){read_rx, write_tx, clock_now};
    f->port.capabilities = ESP8266_HW_TX_QUIESCENCE;
    f->port.optional.query_tx_idle = idle;
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->next_transaction_id = 1u;
    h->firmware_caps = (esp8266_firmware_caps_t){CAPS, CAPS};
    h->config.features = ESP8266_FEATURE_TCP | ESP8266_FEATURE_RX_LINEAR;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.command = (esp8266_buffer_t){f->wire, sizeof(f->wire)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.timeouts = (esp8266_timeout_config_t){
        .tx_ms = 100u, .command_ms = 100u, .overall_ms = 100u, .frame_ms = 50u,
        .prompt_ms = 100u, .send_result_ms = 100u
    };
    h->config.network.connections = (esp8266_connection_storage_t){f->links, 5u};
    h->config.network.max_rx_chunk_size = sizeof(f->chunk);
    h->config.network.max_tx_chunk_size = sizeof(f->wire);
    h->network = (esp8266_network_context_t){
        .mode = ESP8266_CONNECTION_MODE_MULTIPLE, .rx_mode = ESP8266_RX_MODE_ACTIVE,
        .table_valid = true, .remote_info_known = true
    };
    for (size_t i = 0u; i < 5u; ++i) {
        f->links[i].rx.mode = ESP8266_RX_STORAGE_LINEAR;
        f->links[i].rx.buffer = (esp8266_buffer_t){f->rx[i], sizeof(f->rx[i])};
    }
}

static const esp8266_server_start_request_t start_request = {
    .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
    .timeout_s = 60u, .overall_ms = 500u
};
static const esp8266_server_start_request_t short_start_request = {
    .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
    .timeout_s = 60u, .overall_ms = 10u
};

static void step(fixture_t *f, size_t rx, size_t tx)
{
    const esp8266_budget_t budget = {rx, tx, 1u, 0u};
    esp8266_work_t work;
    const esp8266_status_t status = esp8266_process(&f->h, &budget, &work);
    assert(status == ESP8266_OK || status == ESP8266_PENDING);
    assert(work.rx_bytes <= rx && work.tx_bytes <= tx && work.transitions == 1u);
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_ERROR_NO_DATA);
}

/* A status-only read must not consume bytes retained by the simulated port. */
static void test_rx_probe(void)
{
    fixture_t f;
    setup(&f);
    f.incoming = "abc";
    uint8_t bytes[3];
    assert(read_rx(&f, NULL, 0u).count == 0u);
    assert(f.read_offset == 0u && f.incoming);
    assert(read_rx(&f, bytes, 1u).count == 1u);
    assert(f.read_offset == 1u && bytes[0] == (uint8_t)'a');
    assert(read_rx(&f, NULL, 0u).count == 0u);
    assert(f.read_offset == 1u && f.incoming);
    assert(read_rx(&f, bytes + 1u, 2u).count == 2u);
    assert(!f.incoming && f.read_offset == 0u && !memcmp(bytes, "abc", 3u));
}

static void test_lifecycle(bool default_table)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 5u; ++tx) {
            fixture_t f;
            setup(&f);
            esp8266_profile_t selected = profile;
            if (default_table) {
                selected.commands = (esp8266_command_table_t){0};
                f.h.profile = &selected;
            }
            assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
            assert(esp8266_has_pending(&f.h));
            esp8266_time_t deadline;
            assert(esp8266_next_deadline(&f.h, &deadline) == ESP8266_OK);
            assert(deadline == f.now + 500u);
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
            const esp8266_connect_request_t request = {0};
            esp8266_transaction_id_t id = 0u;
            assert(esp8266_connect(&f.h, &request, &id) == ESP8266_ERROR_BUSY);
#endif
            for (unsigned int i = 0u; i < 400u && f.h.network.server.executor_active; ++i) {
                step(&f, rx, tx);
            }
            assert(f.phase == 4u && f.h.network.server.executor_status == ESP8266_OK);
            assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);
            assert(f.h.next_transaction_id == 6u && f.h.network.table_valid);
            assert(f.links[4].state == ESP8266_CONNECTION_OPEN);
            assert(f.links[4].buffered_rx_bytes == 3u && !memcmp(f.rx[4], "abc", 3u));
        }
    }
}

/* Run the real public socket operations after private setup completes. */
static void retire(fixture_t *f)
{
    for (unsigned int i = 0u; i < 100u && f->h.tx_quiescence_required; ++i) {
        step(f, 4u, 4u);
    }
    assert(!f->h.tx_quiescence_required);
}

static void setup_listener(fixture_t *f)
{
    setup(f);
    assert(esp8266_server_execute_start(&f->h, &start_request) == ESP8266_PENDING);
    for (unsigned int i = 0u; i < 400u && f->h.network.server.executor_active; ++i) {
        step(f, 4u, 4u);
    }
    assert(f->h.network.server.executor_status == ESP8266_OK);
    esp8266_server_result_t result;
    assert(esp8266_server_take_parent_result(&f->h, &result) == ESP8266_OK);
    assert(result.status == ESP8266_OK && result.outcome == ESP8266_OUTCOME_SUCCEEDED);
    assert(result.session_id == 7u && result.parent_id == 1u && result.first_child_id == 2u && !result.stopping);
    retire(f);
}

static esp8266_transaction_result_t socket_result(fixture_t *f, bool fault)
{
    const esp8266_budget_t budget = {3u, 2u, 1u, 0u};
    for (unsigned int i = 0u; i < 400u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        esp8266_work_t work;
        const esp8266_status_t status = esp8266_process(&f->h, &budget, &work);
        assert(work.rx_bytes <= budget.max_rx_bytes && work.tx_bytes <= budget.max_tx_bytes);
        assert(status == ESP8266_OK || status == ESP8266_PENDING ||
            (fault && status == ESP8266_ERROR_CONNECTION_LOST));
    }
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_OK);
    return result;
}

#if ESP8266_ENABLE_WIFI_AP
/* Hardware failure replay with a synthetic MAC (same 36-byte wire shape).
 * Exercise server children, idle listener and actual TCP link URCs separately. */
static void test_softap_notifications(void)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        fixture_t f;
        setup(&f);
        f.ap_notifications = true;
        f.h.config.features |= ESP8266_FEATURE_WIFI | ESP8266_FEATURE_WIFI_AP;
        f.h.wifi.mode = ESP8266_WIFI_MODE_SOFTAP;
        f.h.wifi.ap = ESP8266_AP_STATE_ACTIVE;
        assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
        for (unsigned int i = 0u; i < 400u && f.h.network.server.executor_active; ++i) {
            step(&f, rx, 4u);
        }
        assert(f.phase == 4u && f.h.network.server.executor_status == ESP8266_OK);
        assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);
        esp8266_server_result_t result;
        assert(esp8266_server_take_parent_result(&f.h, &result) == ESP8266_OK);
        assert(result.status == ESP8266_OK && result.outcome == ESP8266_OUTCOME_SUCCEEDED);
        retire(&f);
        const char association[] = "+STA_CONNECTED:\"02:12:34:56:78:9a\"\r\n";
        assert(sizeof(association) - 1u == 36u);
        f.incoming = association;
        for (unsigned int i = 0u; i < 64u; ++i) {
            step(&f, rx, 4u);
        }
        assert(!f.incoming && f.h.state == ESP8266_STATE_READY && f.h.synchronized);
        assert(f.h.network.table_valid && !f.h.fault.latched);
        for (size_t i = 0u; i < 5u; ++i) {
            assert(f.links[i].state != ESP8266_CONNECTION_OPEN);
        }
        f.incoming = "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"192.168.4.2\"\r\n4,CONNECT\r\n";
        for (unsigned int i = 0u; i < 80u; ++i) {
            step(&f, rx, 4u);
        }
        assert(!f.incoming && f.links[4].state == ESP8266_CONNECTION_OPEN);
        const esp8266_connection_handle_t peer = f.links[4].handle;
        f.incoming = "+STA_DISCONNECTED:\"02:12:34:56:78:9a\"\r\n";
        for (unsigned int i = 0u; i < 64u; ++i) {
            step(&f, rx, 4u);
        }
        assert(!f.incoming && f.links[4].state == ESP8266_CONNECTION_OPEN);
        assert(f.links[4].handle.generation == peer.generation);
        f.incoming = "4,CLOSED\r\n";
        for (unsigned int i = 0u; i < 16u; ++i) {
            step(&f, rx, 4u);
        }
        assert(!f.incoming && f.links[4].state == ESP8266_CONNECTION_CLOSED);
        assert(f.h.network.table_valid && f.h.network.server.phase == ESP8266_SERVER_LISTENING);
        assert(f.h.wifi.mode == ESP8266_WIFI_MODE_SOFTAP && f.h.wifi.ap == ESP8266_AP_STATE_ACTIVE);
        assert(f.h.state == ESP8266_STATE_READY && f.h.synchronized && !f.h.fault.latched);
        assert(f.phase == 4u); /* No additional command was sent. */
        f.incoming = "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"256.1.2.3\"\r\n";
        const esp8266_budget_t budget = {rx, 4u, 1u, 0u};
        esp8266_status_t status = ESP8266_PENDING;
        for (unsigned int i = 0u; i < 64u && f.h.state == ESP8266_STATE_READY; ++i) {
            esp8266_work_t work;
            status = esp8266_process(&f.h, &budget, &work);
        }
        assert(status == ESP8266_ERROR_PROTOCOL && f.h.state == ESP8266_STATE_FAULT);
        assert(f.h.fault.latched && !f.h.synchronized);
    }
}
#endif

/* Reproduce the observed ten-byte CIPSEND transcript (fixture link ID 4).
 * A second case interleaves active RX and SoftAP reports before SEND OK. */
static void test_hardware_echo_receipt(void)
{
    static const char *const replies[] = {
        "\r\nRecv 10 bytes\r\nSEND OK\r\n",
        "\r\nRecv 10 bytes\r\nSEND FAIL\r\n",
        "\r\nRecv 10 bytes\r\n+IPD,4,7:+IPD:>\r\r\nSEND OK\r\n",
#if ESP8266_ENABLE_WIFI_AP
        "\r\n+STA_CONNECTED:\"02:12:34:56:78:9a\"\r\nRecv 10 bytes\r\n"
        "+DIST_STA_IP:\"02:12:34:56:78:9a\",\"192.168.4.2\"\r\n"
        "+STA_DISCONNECTED:\"02:12:34:56:78:9a\"\r\nSEND OK\r\n",
#endif
    };
    for (size_t rx = 1u; rx <= 24u; ++rx) {
        for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
            fixture_t f;
            setup_listener(&f);
            f.ten_byte_send = true;
            f.send_reply = replies[i];
            const esp8266_connection_handle_t first = f.links[4].handle;
            uint8_t bytes[16];
            esp8266_buffer_t dest = {bytes, sizeof(bytes)};
            size_t count = 0u;
            assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                .connection = &first, .destination = &dest
            }, &count) == ESP8266_OK && count == 3u);
            const esp8266_send_request_t request = {
                .connection = &first,
                .payload = {(const uint8_t *)"1234567890", 10u}, .tx_mode = ESP8266_TX_BORROWED
            };
            esp8266_transaction_id_t id;
            assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING);
            const esp8266_budget_t budget = {rx, 4u, 1u, 0u};
            for (unsigned int n = 0u; n < 400u &&
                    f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++n) {
                esp8266_work_t work;
                const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
                assert(status == ESP8266_OK || status == ESP8266_PENDING);
            }
            esp8266_transaction_result_t result;
            assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
            const bool failed = i == 1u;
            assert(result.transaction_id == id && result.session_id == 7u);
            assert(result.status == (failed ? ESP8266_ERROR_SEND_FAILED : ESP8266_OK));
            assert(result.outcome == (failed ? ESP8266_OUTCOME_FAILED : ESP8266_OUTCOME_SUCCEEDED));
            assert(result.bytes_accepted == 10u && result.bytes_confirmed_valid == !failed);
            assert(result.bytes_confirmed == (failed ? 0u : 10u) && f.phase == 6u);
            if (!failed) {
                assert(f.h.synchronized && f.h.network.table_valid && !f.h.fault.latched);
                assert(f.links[4].handle.generation == first.generation);
            }
            if (i == 2u) {
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &first, .destination = &dest
                }, &count) == ESP8266_OK);
                assert(count == 7u && !memcmp(bytes, "+IPD:>\r", 7u));
            }
        }
    }
}

/* Reproduce a public read while the active IPD frame is still incomplete.
 * Admission may be retried after process drains the frame, never mid-frame. */
static void test_partial_rx_send_admission(void)
{
    fixture_t f;
    setup_listener(&f);
    const esp8266_connection_handle_t peer = f.links[4].handle;
    uint8_t bytes[16];
    esp8266_buffer_t dest = {bytes, sizeof(bytes)};
    size_t count = 0u;
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &peer, .destination = &dest
    }, &count) == ESP8266_OK && count == 3u);
    f.incoming = "+IPD,4,10:1234567890";
    for (unsigned int i = 0u; i < 32u && f.links[4].buffered_rx_bytes == 0u; ++i) {
        step(&f, 1u, 4u);
    }
    assert(f.h.parser.state == ESP8266_PARSER_BINARY && f.h.parser.frame_remaining == 9u);
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &peer, .destination = &dest
    }, &count) == ESP8266_OK);
    assert(count == 1u && bytes[0] == (uint8_t)'1');
    const esp8266_send_request_t request = {
        .connection = &peer,
        .payload = {(const uint8_t *)"xyz", 3u}, .tx_mode = ESP8266_TX_BORROWED
    };
    esp8266_transaction_id_t id = 99u;
    const esp8266_transaction_id_t next = f.h.next_transaction_id;
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_ERROR_BUSY);
    assert(id == 99u && f.h.next_transaction_id == next && f.phase == 4u);
    assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY && f.h.synchronized);
    for (unsigned int i = 0u; i < 32u && f.h.parser.state != ESP8266_PARSER_TEXT; ++i) {
        step(&f, 1u, 4u);
    }
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &peer, .destination = &dest
    }, &count) == ESP8266_OK);
    assert(count == 9u && !memcmp(bytes, "234567890", 9u));
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING && id == next);
    assert(socket_result(&f, false).status == ESP8266_OK);
}

/* A server capacity report is not a CONNECT or CLOSED notification.
 * Check idle, in-flight send and out-of-context rejection with real parsing. */
static void test_server_full_report(void)
{
    for (size_t rx = 1u; rx <= 20u; ++rx) {
        fixture_t f;
        setup_listener(&f);
        const esp8266_connection_handle_t peer = f.links[4].handle;
        f.incoming = "Have 2 Connections\r\n";
        for (unsigned int i = 0u; i < 32u; ++i) {
            step(&f, rx, 4u);
        }
        assert(!f.incoming && f.h.synchronized && f.h.network.table_valid && !f.h.fault.latched);
        assert(f.links[4].handle.generation == peer.generation && f.phase == 4u);
        assert(f.links[4].state == ESP8266_CONNECTION_OPEN);
        f.ten_byte_send = true;
        f.send_reply = "\r\nRecv 10 bytes\r\nHave 2 Connections\r\nSEND OK\r\n";
        const esp8266_send_request_t request = {
            .connection = &peer,
            .payload = {(const uint8_t *)"1234567890", 10u}, .tx_mode = ESP8266_TX_BORROWED
        };
        esp8266_transaction_id_t id;
        assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING);
        const esp8266_transaction_result_t result = socket_result(&f, false);
        assert(result.transaction_id == id && result.status == ESP8266_OK);
        assert(result.bytes_confirmed_valid && result.bytes_confirmed == 10u);
        assert(f.h.synchronized && f.h.network.table_valid && f.phase == 6u);
    }
    fixture_t f;
    setup(&f);
    f.incoming = "Have 2 Connections\r\n";
    const esp8266_budget_t budget = {64u, 4u, 1u, 0u};
    esp8266_work_t work;
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.fault.latched && !f.h.synchronized && !f.phase);
}

static void test_socket_operations(void)
{
    fixture_t f;
    setup_listener(&f);
    const esp8266_connection_handle_t first = f.links[4].handle;
    uint8_t bytes[4];
    esp8266_buffer_t dest = {bytes, sizeof(bytes)};
    size_t count = 0u;
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &first, .destination = &dest
    }, &count) == ESP8266_OK);
    assert(count == 3u && !memcmp(bytes, "abc", 3u));
    esp8266_send_request_t request = {
        .connection = &first,
        .payload = {(const uint8_t *)"xyz", 3u}, .tx_mode = ESP8266_TX_BORROWED
    };
    esp8266_transaction_id_t id = 99u;
    esp8266_connection_handle_t stale = first;
    ++stale.generation;
    request.connection = &stale;
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_ERROR_CONNECTION_LOST);
    request.connection = &first;
    assert(id == 99u);
    assert(esp8266_disconnect(&f.h, &stale, &id) == ESP8266_ERROR_CONNECTION_LOST);
    assert(id == 99u);
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    const esp8266_connect_request_t outgoing = {0};
    assert(esp8266_connect(&f.h, &outgoing, &id) == ESP8266_ERROR_BUSY);
#endif
    assert(esp8266_qualify_network(&f.h, ESP8266_NETWORK_PROBE_MUX, &id) == ESP8266_ERROR_BUSY);
    assert(id == 99u);
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING && id == 6u);
    esp8266_transaction_result_t result = socket_result(&f, false);
    assert(result.status == ESP8266_OK && result.transaction_id == id);
    assert(result.bytes_confirmed_valid && result.bytes_confirmed == 3u);
    assert(f.links[1].state == ESP8266_CONNECTION_OPEN);
    retire(&f);
    assert(esp8266_disconnect(&f.h, &first, &id) == ESP8266_PENDING && id == 7u);
    result = socket_result(&f, false);
    assert(result.status == ESP8266_OK && result.transaction_id == id);
    assert(f.links[4].state == ESP8266_CONNECTION_CLOSED);
    assert(f.links[1].state == ESP8266_CONNECTION_CLOSED && f.h.network.table_valid);
    const esp8266_connection_handle_t second = f.links[1].handle;
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &second, .destination = &dest
    }, &count) == ESP8266_OK);
    assert(count == 2u && !memcmp(bytes, "uv", 2u));
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_ERROR_CONNECTION_LOST);
}

static void test_close_reuse_conflict(void)
{
    fixture_t f;
    setup_listener(&f);
    const esp8266_connection_handle_t first = f.links[4].handle;
    const esp8266_send_request_t request = {
        .connection = &first,
        .payload = {(const uint8_t *)"xyz", 3u}, .tx_mode = ESP8266_TX_BORROWED
    };
    esp8266_transaction_id_t id;
    assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING);
    assert(socket_result(&f, false).status == ESP8266_OK);
    retire(&f);
    f.reuse_during_close = true;
    assert(esp8266_disconnect(&f.h, &first, &id) == ESP8266_PENDING);
    const esp8266_transaction_result_t result = socket_result(&f, true);
    assert(result.transaction_id == id && result.outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(!f.h.network.table_valid && f.links[4].handle.generation == first.generation);
    assert(f.links[4].buffered_rx_bytes == 3u && !memcmp(f.rx[4], "abc", 3u));
}

static void test_graceful_stop(void)
{
    fixture_t f;
    setup_listener(&f);
    const esp8266_connection_handle_t first = f.links[4].handle;
    /* Fixture command index is independent of the actual transaction ID. */
    f.phase = 7u;
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_PENDING);
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_BUSY);
    for (unsigned int i = 0u; i < 100u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    assert(f.phase == 8u);
    assert(f.h.network.server.phase == ESP8266_SERVER_STOPPED);
    assert(f.h.network.server.executor_status == ESP8266_OK);
    assert(f.h.network.server.inbound_owned && f.h.network.table_valid);
    assert(f.links[4].state == ESP8266_CONNECTION_OPEN);
    assert(f.links[4].handle.generation == first.generation);
    uint8_t bytes[3];
    esp8266_buffer_t dest = {bytes, sizeof(bytes)};
    size_t count = 0u;
    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
        .connection = &first, .destination = &dest
    }, &count) == ESP8266_OK);
    assert(count == 3u && !memcmp(bytes, "abc", 3u));
    retire(&f);
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_BUSY);
    esp8266_server_result_t result;
    assert(esp8266_server_take_parent_result(&f.h, &result) == ESP8266_OK);
    assert(result.stopping && result.status == ESP8266_OK &&
        result.outcome == ESP8266_OUTCOME_SUCCEEDED && result.parent_id == 6u && result.first_child_id == 7u);
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_INVALID_STATE);
}

static void test_stop_deadline(void)
{
    for (unsigned int admitted = 0u; admitted < 2u; ++admitted) {
        fixture_t f;
        setup_listener(&f);
        f.phase = 7u;
        assert(esp8266_server_execute_stop(&f.h, 10u) == ESP8266_PENDING);
        if (admitted) {
            step(&f, 64u, 64u);
            assert(f.h.transaction.server_child && !f.h.transaction.wire_exposed);
        }
        f.now += 10u;
        step(&f, 64u, 64u);
        assert(f.phase == 7u && f.h.network.table_valid);
        assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);
        assert(f.h.network.server.executor_status == ESP8266_ERROR_TIMEOUT);
        assert(!f.h.network.server.executor_active);
        assert(f.links[4].buffered_rx_bytes == 3u);
    }
}

static void test_parent_cancel(void)
{
    fixture_t f;
    setup(&f);
    assert(esp8266_server_execute_cancel(NULL, 1u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_server_execute_cancel(&f.h, 0u) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_server_execute_cancel(&f.h, 1u) == ESP8266_ERROR_NO_DATA);
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_OK);
    assert(f.h.network.server.executor_status == ESP8266_ERROR_CANCELED);
    assert(f.h.network.server.phase == ESP8266_SERVER_BLOCKED);
    assert(f.h.network.table_valid && !f.phase && f.h.next_transaction_id == 2u);
    assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_ERROR_NO_DATA);

    /* Admitted QUERY, no bytes sent versus partial command exposure. */
    for (unsigned int exposed = 0u; exposed < 2u; ++exposed) {
        setup(&f);
        assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
        step(&f, 64u, 64u);
        assert(f.h.transaction.server_child && !f.h.transaction.wire_exposed);
        if (exposed) {
            step(&f, 64u, 1u);
            assert(f.h.transaction.wire_exposed && f.written == 1u);
        }
        const esp8266_transaction_id_t child = f.h.transaction.id;
        assert(esp8266_cancel(&f.h, child) == ESP8266_ERROR_BUSY);
        assert(esp8266_server_execute_cancel(&f.h, child) == ESP8266_ERROR_NO_DATA);
        assert(!f.h.transaction.cancel_requested);
        assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_PENDING);
        assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_PENDING);
        step(&f, 64u, 64u);
        assert(!f.h.network.server.executor_active);
        assert(f.h.network.server.executor_status == ESP8266_ERROR_CANCELED);
        assert(f.h.synchronized == !exposed && f.h.network.table_valid == !exposed);
        assert(!f.phase && f.written == (size_t)exposed);
        assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
    }

    /* Cancel between successful children: do not run the next command. */
    setup(&f);
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    for (unsigned int i = 0u; i < 100u &&
         f.h.network.server.phase != ESP8266_SERVER_LIMIT; ++i) {
        step(&f, 4u, 4u);
    }
    assert(f.h.network.server.phase == ESP8266_SERVER_LIMIT && f.phase == 1u);
    assert(!f.h.network.server.active_id);
    assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_OK);
    assert(f.h.network.server.executor_status == ESP8266_ERROR_CANCELED);
    retire(&f);
    assert(f.phase == 1u && f.h.next_transaction_id == 3u);

    /* An already expired parent reports timeout, not cancellation. */
    setup(&f);
    assert(esp8266_server_execute_start(&f.h, &short_start_request) == ESP8266_PENDING);
    f.now += 10u;
    assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) == ESP8266_OK);
    assert(f.h.network.server.executor_status == ESP8266_ERROR_TIMEOUT);
}

static void test_cancel_stop(void)
{
    for (unsigned int stage = 0u; stage < 3u; ++stage) {
        fixture_t f;
        setup_listener(&f);
        f.phase = 7u;
        assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_PENDING);
        if (stage) {
            step(&f, 64u, 64u);
        }
        if (stage == 2u) {
            step(&f, 64u, 1u);
            assert(f.h.transaction.wire_exposed);
        }
        assert(esp8266_server_execute_cancel(&f.h, f.h.server_result.parent_id) ==
            (stage ? ESP8266_PENDING : ESP8266_OK));
        if (stage) {
            step(&f, 64u, 64u);
        }
        assert(!f.h.network.server.executor_active);
        assert(f.h.network.server.executor_status == ESP8266_ERROR_CANCELED);
        assert(f.h.network.server.inbound_owned);
        assert(f.h.network.server.phase ==
            (stage == 2u ? ESP8266_SERVER_UNKNOWN : ESP8266_SERVER_LISTENING));
        assert(f.h.network.table_valid == (stage != 2u));
        assert(f.links[4].state == ESP8266_CONNECTION_OPEN);
        assert(f.links[4].buffered_rx_bytes == 3u && !memcmp(f.rx[4], "abc", 3u));
        assert(f.phase == 7u && f.written == (stage == 2u ? 1u : 0u));
    }
}

static void test_parent_result_fault(void)
{
    for (unsigned int stage = 0u; stage < 3u; ++stage) {
        fixture_t f;
        setup(&f);
        assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
        esp8266_server_result_t r = {.session_id = 99u};
        assert(esp8266_server_take_parent_result(&f.h, &r) == ESP8266_ERROR_NO_DATA);
        assert(r.session_id == 99u);
        if (stage) {
            step(&f, 64u, 64u);
        }
        if (stage == 2u) {
            step(&f, 64u, 1u);
        }
        f.uart_fault = true;
        const esp8266_budget_t budget = {64u, 64u, 1u, 0u};
        esp8266_work_t work;
        assert(esp8266_process(&f.h, &budget, &work) == ESP8266_ERROR_UART);
        assert(f.h.state == ESP8266_STATE_FAULT && !f.h.network.server.session_id);
        assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
        assert(esp8266_deinit(&f.h) == ESP8266_ERROR_BUSY);
        assert(f.h.server_result.pending && f.h.state == ESP8266_STATE_FAULT);
        assert(esp8266_server_take_parent_result(&f.h, &r) == ESP8266_OK);
        assert(r.session_id == 7u && r.parent_id == 1u && r.first_child_id == 2u && !r.stopping);
        assert(r.status == ESP8266_ERROR_UART && r.outcome == ESP8266_OUTCOME_UNKNOWN);
        assert(esp8266_server_take_parent_result(&f.h, &r) == ESP8266_ERROR_NO_DATA);
        assert(r.status == ESP8266_ERROR_UART);
    }
}

static void test_parent_result_restart(void)
{
    fixture_t f;
    setup(&f);
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    for (unsigned int i = 0u; i < 400u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    retire(&f);
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_BUSY);
    /* A later reset cannot change a completed setup into failure or erase it. */
    f.incoming = "ready\r\n";
    const esp8266_budget_t budget = {64u, 64u, 1u, 0u};
    esp8266_work_t work;
    for (unsigned int i = 0u; i < 20u && f.h.state == ESP8266_STATE_READY; ++i) {
        const esp8266_status_t status = esp8266_process(&f.h, &budget, &work);
        assert(status == ESP8266_OK || status == ESP8266_PENDING || status == ESP8266_ERROR_SYNC_LOST);
    }
    assert(f.h.state != ESP8266_STATE_READY && !f.h.network.server.session_id);
    esp8266_server_result_t r;
    assert(esp8266_server_take_parent_result(&f.h, &r) == ESP8266_OK);
    assert(r.status == ESP8266_OK && r.outcome == ESP8266_OUTCOME_SUCCEEDED && r.session_id == 7u);
}

static void test_parent_id_limits(void)
{
    fixture_t f;
    setup(&f);
    f.h.next_transaction_id = UINT32_MAX - 4u;
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    assert(f.h.server_result.parent_id == UINT32_MAX - 4u);
    assert(f.h.next_transaction_id == UINT32_MAX - 3u);
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_ERROR_BUSY);
    for (unsigned int i = 0u; i < 400u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);
    assert(!f.h.next_transaction_id && f.h.server_result.pending);
    esp8266_server_result_t result;
    assert(esp8266_server_take_parent_result(&f.h, &result) == ESP8266_OK);
    retire(&f);
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_ID_EXHAUSTED);
    assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);

    setup_listener(&f);
    f.h.next_transaction_id = UINT32_MAX;
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_ERROR_ID_EXHAUSTED);
    assert(f.h.next_transaction_id == UINT32_MAX && !f.h.server_result.pending);
    f.h.next_transaction_id = UINT32_MAX - 1u;
    f.phase = 7u;
    assert(esp8266_server_execute_stop(&f.h, 500u) == ESP8266_PENDING);
    assert(f.h.server_result.parent_id == UINT32_MAX - 1u);
    assert(esp8266_server_execute_cancel(&f.h, 1u) == ESP8266_ERROR_NO_DATA);
    for (unsigned int i = 0u; i < 100u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    assert(!f.h.next_transaction_id && f.h.network.server.phase == ESP8266_SERVER_STOPPED);
    assert(esp8266_server_take_parent_result(&f.h, &result) == ESP8266_OK);
    assert(result.parent_id == UINT32_MAX - 1u && result.first_child_id == UINT32_MAX);
}

static void test_public_api(void)
{
    fixture_t f;
    setup(&f);
    esp8266_transaction_id_t id = 99u;
    esp8266_server_phase_t phase = ESP8266_SERVER_STOPPED;
    esp8266_server_result_t result = {.parent_id = 99u};
    assert(esp8266_server_start(&f.h, &start_request, &id) == ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_server_stop(&f.h, 500u, &id) == ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_server_cancel(&f.h, 1u) == ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_ERROR_UNSUPPORTED);
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_ERROR_UNSUPPORTED);
    assert(id == 99u && result.parent_id == 99u && phase == ESP8266_SERVER_STOPPED);
    assert(f.h.next_transaction_id == 1u && !f.phase);

    /* Synthetic READY fixture; public-init coverage is in bootstrap_process. */
    f.h.config.features |= ESP8266_FEATURE_TCP_SERVER;
    assert(esp8266_server_start(NULL, &start_request, &id) == ESP8266_ERROR_INVALID_ARG);
    esp8266_server_start_request_t invalid = start_request;
    invalid.overall_ms = 0u;
    assert(esp8266_server_start(&f.h, &invalid, &id) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_server_start(&f.h, NULL, &id) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_server_start(&f.h, &start_request, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == ESP8266_SERVER_IDLE);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_ERROR_NO_DATA);
    assert(id == 99u && result.parent_id == 99u);
    assert(esp8266_server_start(&f.h, &start_request, &id) == ESP8266_PENDING && id == 1u);
    assert(!f.phase && f.h.next_transaction_id == 2u);
    esp8266_transaction_id_t rejected = 99u;
    assert(esp8266_server_start(&f.h, &start_request, &rejected) == ESP8266_ERROR_BUSY);
    assert(rejected == 99u);
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == ESP8266_SERVER_QUERY);
    assert(esp8266_server_cancel(&f.h, id + 1u) == ESP8266_ERROR_NO_DATA);
    assert(esp8266_deinit(&f.h) == ESP8266_ERROR_BUSY);
    assert(esp8266_server_cancel(&f.h, id) == ESP8266_PENDING);
    assert(esp8266_deinit(&f.h) == ESP8266_ERROR_BUSY);
    assert(f.h.server_result.pending && f.h.server_result.parent_id == id);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK);
    assert(result.parent_id == id && result.status == ESP8266_ERROR_CANCELED &&
        result.outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_ERROR_NO_DATA);
    assert(result.parent_id == id && !f.phase);
    assert(esp8266_deinit(&f.h) == ESP8266_OK);

    setup(&f);
    f.h.config.features |= ESP8266_FEATURE_TCP_SERVER;
    esp8266_server_start_request_t request = start_request;
    assert(esp8266_server_start(&f.h, &request, &id) == ESP8266_PENDING);
    request = (esp8266_server_start_request_t){0};
    for (unsigned int i = 0u; i < 400u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == ESP8266_SERVER_LISTENING);
    retire(&f);
    assert(esp8266_server_stop(&f.h, 500u, &rejected) == ESP8266_ERROR_BUSY);
    assert(esp8266_deinit(&f.h) == ESP8266_ERROR_BUSY);
    assert(rejected == 99u);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK && result.parent_id == id);
    assert(result.status == ESP8266_OK && result.outcome == ESP8266_OUTCOME_SUCCEEDED);
    f.phase = 7u;
    assert(esp8266_server_stop(&f.h, 500u, &id) == ESP8266_PENDING && id == 6u);
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == ESP8266_SERVER_STOP);
    for (unsigned int i = 0u; i < 100u && f.h.network.server.executor_active; ++i) {
        step(&f, 4u, 4u);
    }
    assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == ESP8266_SERVER_STOPPED);
    assert(esp8266_deinit(&f.h) == ESP8266_ERROR_BUSY);
    assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK);
    assert(result.parent_id == id && result.stopping && result.status == ESP8266_OK);
    assert(f.links[4].state == ESP8266_CONNECTION_OPEN && f.links[4].buffered_rx_bytes == 3u);
}

/* Every late preflight rejection must leave caller-owned storage unchanged. */
static uint32_t rejected_clock(void *context)
{
    (void)context;
    assert(false);
    return 0u;
}

/* The clock callback must observe the old state and untouched wire storage.
 * This is a read-only observation, not reentrant driver execution. */
static uint32_t clock_before_server_commit(void *context)
{
    const fixture_t *f = context;
    const esp8266_server_state_t *s = &f->h.network.server;
    assert(!s->session_id && !s->executor_active && !s->inbound_owned);
    assert(s->last_id == 17u && s->active_id == 18u);
    assert(s->phase == ESP8266_SERVER_BLOCKED && s->limit_confirmed);
    assert(s->plan.query.length == 1u && s->plan.query.data[0] == 0xA5u);
    assert(f->h.next_transaction_id == 1u && !f->h.server_result.parent_id);
    assert(f->wire[0] == 0xA5u && !f->written && !f->phase);
    return f->now;
}

static void test_server_commit(void)
{
    fixture_t f;
    setup(&f);
    f.now = UINT32_MAX - 2u;
    memset(f.wire, 0xA5, sizeof(f.wire));
    esp8266_server_state_t *s = &f.h.network.server;
    /* Inactive, unowned metadata was also cleared by the old whole-state
     * assignment; preserve that behavior rather than tightening admission. */
    s->last_id = 17u;
    s->active_id = 18u;
    s->phase = ESP8266_SERVER_BLOCKED;
    s->listener = ESP8266_LISTENER_ACTIVE;
    s->evidence = ESP8266_SERVER_EVIDENCE_INVALID;
    s->limit_confirmed = true;
    s->timeout_confirmed = true;
    s->plan.query.length = 1u;
    s->plan.query.data[0] = 0xA5u;
    s->executor_status = ESP8266_ERROR_PROTOCOL;
    f.port.required.now_ms = clock_before_server_commit;

    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    assert(s->session_id == f.h.session_id && !s->last_id && !s->active_id);
    assert(s->phase == ESP8266_SERVER_QUERY && s->listener == ESP8266_LISTENER_UNKNOWN);
    assert(s->evidence == ESP8266_SERVER_EVIDENCE_NONE);
    assert(s->executor_active && !s->inbound_owned &&
           !s->limit_confirmed && !s->timeout_confirmed);
    assert(s->executor_status == ESP8266_PENDING && s->started_ms == f.now &&
           s->interval_ms == start_request.overall_ms);
    assert(s->port == start_request.config.port &&
           s->max_connections == start_request.config.max_connections);
    const esp8266_server_text_t *const texts[] = {
        &s->plan.query, &s->plan.limit, &s->plan.start, &s->plan.timeout, &s->plan.stop
    };
    const char *const expected[] = {
        commands[0], commands[1], commands[2], commands[3], commands[7]
    };
    for (size_t i = 0u; i < sizeof(texts) / sizeof(texts[0]); ++i) {
        assert(texts[i]->length == strlen(expected[i]) - 2u);
        assert(!memcmp(texts[i]->data, expected[i], texts[i]->length));
        for (size_t j = texts[i]->length; j < sizeof(texts[i]->data); ++j) {
            assert(!texts[i]->data[j]);
        }
    }
    assert(f.h.server_result.parent_id == 1u &&
           f.h.server_result.first_child_id == 2u &&
           f.h.next_transaction_id == 2u && !f.h.server_result.pending);
    assert(f.wire[0] == 0xA5u && !f.written && !f.phase);
}

static void test_admission_atomic(void)
{
    static const esp8266_status_t expected[] = {
        ESP8266_ERROR_BUFFER_OVERFLOW, ESP8266_ERROR_UNSUPPORTED,
        ESP8266_ERROR_INVALID_STATE, ESP8266_ERROR_ID_EXHAUSTED,
        ESP8266_ERROR_INVALID_CONFIG, ESP8266_ERROR_INVALID_CONFIG,
        ESP8266_ERROR_INVALID_STATE, ESP8266_ERROR_INVALID_STATE
    };
    fixture_t f;
    for (size_t i = 0u; i < sizeof(expected) / sizeof(expected[0]); ++i) {
        setup(&f);
        esp8266_profile_t selected = profile;
        f.h.profile = &selected;
        f.port.required.now_ms = rejected_clock;
        memset(f.wire, 0xA5, sizeof(f.wire));
        memset(f.line, 0x5A, sizeof(f.line));
        memset(f.chunk, 0x3C, sizeof(f.chunk));
        switch (i) {
        case 0u: f.h.config.workspace.command.capacity = 16u; break;
        case 1u:
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
            --selected.compact_rule_count;
#else
            selected.rule_count = (size_t)ESP8266_CMD_CIPSTO;
#endif
            break;
        case 2u: selected.limits.max_frame_length = 0u; break;
        case 3u: f.h.next_transaction_id = UINT32_MAX - 3u; break;
        case 4u: f.h.config.timeouts.command_ms = 0u; break;
        case 5u: f.h.config.timeouts.prompt_ms = UINT32_MAX; break;
        case 6u: f.h.network.server.session_id = f.h.session_id; break;
        default: f.h.config.network.max_rx_chunk_size = 0u; break;
        }
        uint8_t before[sizeof(f)];
        memcpy(before, &f, sizeof(f));
        assert(esp8266_server_execute_start(&f.h, &start_request) == expected[i]);
        assert(!memcmp(before, &f, sizeof(f)));
    }
    /* Non-SEND commands do not require nonzero prompt/send intervals. */
    setup(&f);
    f.h.config.timeouts.prompt_ms = 0u;
    f.h.config.timeouts.send_result_ms = 0u;
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    assert(f.h.network.server.executor_active && f.h.network.server.plan.stop.length);
}

static void test_rejections(void)
{
    fixture_t f;
    setup(&f);
    f.h.next_transaction_id = UINT32_MAX - 3u;
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_ERROR_ID_EXHAUSTED);
    assert(!f.h.network.server.executor_active && !f.phase);
    setup(&f);
    f.present = true;
    assert(esp8266_server_execute_start(&f.h, &start_request) == ESP8266_PENDING);
    for (unsigned int i = 0u; i < 30u && f.h.network.server.executor_active; ++i) {
        step(&f, 64u, 64u);
    }
    assert(f.phase == 1u && f.h.network.server.phase == ESP8266_SERVER_BLOCKED);
    setup(&f);
    assert(esp8266_server_execute_start(&f.h, &short_start_request) == ESP8266_PENDING);
    f.now += 10u;
    step(&f, 64u, 64u);
    assert(!f.phase && f.h.network.server.executor_status == ESP8266_ERROR_TIMEOUT);
    setup(&f);
    f.silence = true;
    assert(esp8266_server_execute_start(&f.h, &short_start_request) == ESP8266_PENDING);
    step(&f, 64u, 64u);
    assert(f.h.transaction.overall_deadline_ms == f.now + 10u);
    f.now += 10u;
    step(&f, 64u, 64u);
    assert(!f.phase && f.h.network.server.executor_status == ESP8266_ERROR_TIMEOUT);
    assert(!f.h.network.server.executor_active);
}
#endif

int main(void)
{
#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
    test_rx_probe();
    test_lifecycle(false);
#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
    test_lifecycle(true);
#endif
    test_admission_atomic();
    test_server_commit();
    test_rejections();
    test_socket_operations();
    test_server_full_report();
    test_partial_rx_send_admission();
    test_hardware_echo_receipt();
#if ESP8266_ENABLE_WIFI_AP
    test_softap_notifications();
#endif
    test_close_reuse_conflict();
    test_graceful_stop();
    test_stop_deadline();
    test_parent_cancel();
    test_cancel_stop();
    test_parent_result_fault();
    test_parent_result_restart();
    test_parent_id_limits();
    test_public_api();
    puts("PASS (server READY executor)");
#else
    puts("PASS (server READY executor excluded)");
#endif
    return 0;
}
