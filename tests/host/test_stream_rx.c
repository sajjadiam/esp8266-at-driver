/** @file test_stream_rx.c
 * @brief ESP-04A qualified stream RX routing and host storage.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && \
    (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_profile_t profile;
    esp8266_connection_t links[2];
    uint8_t line[80], chunk[32], storage[16], wire[128];
    size_t rd, end;
    uint32_t now;
    unsigned int reads, writes;
} fixture_t;

static uint32_t clock_now(void *context)
{
    return ((fixture_t *)context)->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *dest, size_t capacity)
{
    fixture_t *f = context;
    ++f->reads;
    const size_t available = f->end - f->rd;
    const size_t n = available < capacity ? available : capacity;
    if (n) {
        memcpy(dest, f->wire + f->rd, n);
        f->rd += n;
    }
    return (esp8266_rx_result_t){n, 0u, ESP8266_IO_OK};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t count)
{
    fixture_t *f = context;
    (void)data;
    (void)count;
    ++f->writes;
    return (esp8266_tx_result_t){0u, ESP8266_IO_ERROR};
}

static void setup(fixture_t *f, esp8266_rx_storage_mode_t mode, bool multiple, uint32_t now)
{
    *f = (fixture_t){0};
    f->now = now;
    f->port.context = f;
    f->port.required.now_ms = clock_now;
    f->port.required.read_rx = read_rx;
    f->port.required.write_tx = write_tx;
    f->profile.grammar = ESP8266_GRAMMAR_ESP_AT_2_3;
    f->profile.limits.max_connections = 2u;
    f->profile.limits.max_frame_length = 32u;
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &f->profile;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    const uint32_t caps = ESP8266_FW_ACTIVE_RX | ESP8266_FW_MULTI_CONNECTION |
        ESP8266_FW_PASSIVE_RX_TCP;
    h->firmware_caps = (esp8266_firmware_caps_t){caps, caps};
#if ESP8266_ENABLE_TCP
    h->config.features = ESP8266_FEATURE_TCP;
    f->links[0].transport = ESP8266_TRANSPORT_TCP;
#else
    h->config.features = ESP8266_FEATURE_TLS;
    f->links[0].transport = ESP8266_TRANSPORT_TLS;
#endif
    h->config.features |= mode == ESP8266_RX_STORAGE_LINEAR ?
        ESP8266_FEATURE_RX_LINEAR : ESP8266_FEATURE_RX_RING;
#if ESP8266_ENABLE_PASSIVE_RX
    h->config.features |= ESP8266_FEATURE_PASSIVE_RX;
#endif
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.network.connections = (esp8266_connection_storage_t){f->links, 2u};
    h->config.network.max_rx_chunk_size = 3u;
    h->config.timeouts.frame_ms = 100u;
    h->network.mode = multiple ? ESP8266_CONNECTION_MODE_MULTIPLE : ESP8266_CONNECTION_MODE_SINGLE;
    h->network.rx_mode = ESP8266_RX_MODE_ACTIVE;
    h->network.table_valid = true;
    h->network.remote_info_known = true;
    f->links[0].handle = (esp8266_connection_handle_t){7u, 3u, multiple ? 1u : 0u};
    f->links[0].state = ESP8266_CONNECTION_OPEN;
    f->links[0].rx.mode = mode;
    f->links[0].rx.buffer = (esp8266_buffer_t){f->storage, sizeof(f->storage)};
}

static void push(fixture_t *f, const void *bytes, size_t count)
{
    assert(count <= sizeof(f->wire) - f->end);
    memcpy(f->wire + f->end, bytes, count);
    f->end += count;
}

static void header(fixture_t *f, bool multiple, const char *length)
{
    const char *prefix = multiple ? "+IPD,1," : "+IPD,";
    push(f, prefix, strlen(prefix));
    push(f, length, strlen(length));
}

static esp8266_status_t step(fixture_t *f, size_t rx)
{
    const esp8266_budget_t budget = {rx, 8u, 1u, 0u};
    esp8266_work_t work = {0};
    const size_t rd = f->rd;
    const unsigned int reads = f->reads;
    const esp8266_status_t s = esp8266_process(&f->h, &budget, &work);
    assert(work.rx_bytes == f->rd - rd && work.rx_bytes <= rx);
    assert(!work.tx_bytes && !work.events && !f->writes && work.transitions == 1u);
    assert(f->reads - reads <= 1u);
    return s;
}

static void drain_wire(fixture_t *f, size_t rx)
{
    for (unsigned int i = 0u; i < 128u; ++i) {
        const esp8266_status_t s = step(f, rx);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
        if (f->rd == f->end && f->h.parser.chunk_offset == f->h.parser.chunk_length &&
            f->h.parser.state == ESP8266_PARSER_TEXT) {
            return;
        }
    }
    assert(false);
}

static const uint8_t payload[] = {0u, 'O', 'K', '\r', '\n', '>', '+', 255u, 'X'};

static void test_mode(esp8266_rx_storage_mode_t mode)
{
    for (size_t budget = 1u; budget <= 8u; ++budget) {
        for (unsigned int multi = 0u; multi < 2u; ++multi) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                fixture_t f;
                setup(&f, mode, multi != 0u, wrap ? UINT32_MAX - 2u : 7u);
                header(&f, multi != 0u, "9:");
                push(&f, payload, sizeof(payload));
                drain_wire(&f, budget);
                assert(f.h.state == ESP8266_STATE_READY && f.h.synchronized);
                assert(f.links[0].buffered_rx_bytes == sizeof(payload));
                assert(!f.h.network.rx_target.generation && !f.h.parser.frame_deadline_valid);
                uint8_t out[16] = {0};
                esp8266_buffer_t dest = {out, 4u};
                size_t received = 123u;
                esp8266_connection_handle_t stale = f.links[0].handle;
                ++stale.generation;
                assert(esp8266_read(&f.h, NULL, &received) == ESP8266_ERROR_INVALID_ARG);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &stale
                }, &received) == ESP8266_ERROR_INVALID_ARG);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &stale, .destination = &dest
                }, &received) == ESP8266_ERROR_CONNECTION_LOST);
                assert(received == 123u && out[0] == 0u);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &f.links[0].handle, .destination = &dest
                }, &received) == ESP8266_OK);
                assert(received == 4u && !memcmp(out, payload, received));
                if (mode == ESP8266_RX_STORAGE_RING) {
                    header(&f, multi != 0u, "9:");
                    push(&f, payload, sizeof(payload));
                    drain_wire(&f, budget);
                    assert(f.links[0].buffered_rx_bytes == 14u);
                    dest.capacity = sizeof(out);
                    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                        .connection = &f.links[0].handle, .destination = &dest
                    }, &received) == ESP8266_OK);
                    assert(received == 14u && !memcmp(out, payload + 4u, 5u) &&
                           !memcmp(out + 5u, payload, 9u));
                } else {
                    dest.capacity = sizeof(out);
                    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                        .connection = &f.links[0].handle, .destination = &dest
                    }, &received) == ESP8266_OK);
                    assert(received == 5u && !memcmp(out, payload + 4u, 5u));
                }
                assert(!f.links[0].rx_read_offset && !f.links[0].rx_write_offset);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &f.links[0].handle, .destination = &dest
                }, &received) == ESP8266_ERROR_NO_DATA);
                header(&f, multi != 0u, "0:");
                drain_wire(&f, budget);
                assert(!f.links[0].buffered_rx_bytes && f.h.state == ESP8266_STATE_READY);
            }
        }
    }
}

static void test_guards(esp8266_rx_storage_mode_t mode)
{
    fixture_t f;
    setup(&f, mode, false, 0u);
    f.h.network.remote_info_known = false;
    header(&f, false, "9:");
    push(&f, payload, sizeof(payload));
    assert(step(&f, 32u) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.links[0].buffered_rx_bytes);

    setup(&f, mode, false, 0u);
    f.links[0].rx.buffer.capacity = 4u;
    header(&f, false, "9:");
    push(&f, payload, sizeof(payload));
    esp8266_status_t s = ESP8266_PENDING;
    for (unsigned int i = 0u; i < 16u && s == ESP8266_PENDING; ++i) {
        s = step(&f, 32u);
    }
    assert(s == ESP8266_ERROR_DATA_LOSS && f.h.state == ESP8266_STATE_FAULT);
    assert(f.links[0].rx_data_lost && f.links[0].state == ESP8266_CONNECTION_FAULT);

    setup(&f, mode, false, UINT32_MAX - 4u);
    header(&f, false, "9:");
    assert(step(&f, 32u) == ESP8266_PENDING);
    assert(f.h.parser.state == ESP8266_PARSER_BINARY);
    assert(step(&f, 32u) == ESP8266_PENDING);
    f.now = f.h.parser.frame_deadline_ms;
    assert(step(&f, 0u) == ESP8266_ERROR_TIMEOUT && f.h.state == ESP8266_STATE_FAULT);

    setup(&f, mode, false, 0u);
    header(&f, false, "9:");
    push(&f, payload, sizeof(payload));
    assert(step(&f, 32u) == ESP8266_PENDING);
    ++f.links[0].handle.generation;
    assert(step(&f, 32u) == ESP8266_ERROR_CONNECTION_LOST);
    assert(!f.links[0].buffered_rx_bytes);

#if ESP8266_ENABLE_PASSIVE_RX
    setup(&f, mode, true, 0u);
    f.h.network.rx_mode = ESP8266_RX_MODE_PASSIVE;
    header(&f, true, "9\r\n");
    drain_wire(&f, 1u);
    assert(f.links[0].pending_rx_valid && f.links[0].firmware_pending_rx_bytes == 9u);
    header(&f, true, "2\r\n");
    drain_wire(&f, 2u);
    assert(f.links[0].firmware_pending_rx_bytes == 2u && !f.links[0].buffered_rx_bytes);
#endif
}
#endif


#if ESP8266_ENABLE_UDP
typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_profile_t profile;
    esp8266_connection_t link;
    esp8266_datagram_t descriptors[3];
    uint8_t line[80], chunk[32], arena[12], wire[128];
    size_t rd, end;
    uint32_t now;
} udp_fixture_t;

static uint32_t udp_now(void *context)
{
    return ((udp_fixture_t *)context)->now;
}

static esp8266_rx_result_t udp_read(void *context, uint8_t *data, size_t capacity)
{
    udp_fixture_t *f = context;
    const size_t available = f->end - f->rd;
    const size_t count = capacity < available ? capacity : available;
    if (count) {
        memcpy(data, f->wire + f->rd, count);
        f->rd += count;
    }
    return (esp8266_rx_result_t){count, 0u, ESP8266_IO_OK};
}

static esp8266_tx_result_t udp_write(void *context, const uint8_t *data, size_t count)
{
    (void)context;
    (void)data;
    (void)count;
    assert(false);
    return (esp8266_tx_result_t){0u, ESP8266_IO_ERROR};
}

static void udp_setup(udp_fixture_t *f, bool multi, bool remote, uint32_t now)
{
    *f = (udp_fixture_t){0};
    f->now = now;
    f->port.context = f;
    f->port.required.now_ms = udp_now;
    f->port.required.read_rx = udp_read;
    f->port.required.write_tx = udp_write;
    f->profile.grammar = ESP8266_GRAMMAR_ESP_AT_2_3;
    f->profile.limits.max_connections = 2u;
    f->profile.limits.max_frame_length = 32u;
    const uint32_t caps = ESP8266_FW_UDP | ESP8266_FW_UDP_DATAGRAM |
        ESP8266_FW_ACTIVE_RX | ESP8266_FW_MULTI_CONNECTION;
    f->profile.capabilities = (esp8266_firmware_caps_t){caps, caps};
    esp8266_handle_t *h = &f->h;
    h->port = &f->port;
    h->profile = &f->profile;
    h->firmware_caps = f->profile.capabilities;
    h->state = ESP8266_STATE_READY;
    h->synchronized = true;
    h->session_id = 7u;
    h->config.features = ESP8266_FEATURE_UDP;
    h->config.workspace.line = (esp8266_buffer_t){f->line, sizeof(f->line)};
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->chunk, sizeof(f->chunk)};
    h->config.network.connections = (esp8266_connection_storage_t){&f->link, 1u};
    h->config.network.max_rx_chunk_size = 3u;
    h->config.timeouts.frame_ms = 100u;
    h->network.table_valid = true;
    h->network.mode = multi ? ESP8266_CONNECTION_MODE_MULTIPLE : ESP8266_CONNECTION_MODE_SINGLE;
    h->network.rx_mode = ESP8266_RX_MODE_ACTIVE;
    h->network.remote_info_known = true;
    h->network.remote_info = remote;
    f->link.handle = (esp8266_connection_handle_t){7u, 3u, multi ? 1u : 0u};
    f->link.state = ESP8266_CONNECTION_OPEN;
    f->link.transport = ESP8266_TRANSPORT_UDP;
    f->link.role = ESP8266_ROLE_DATAGRAM;
    f->link.rx.mode = ESP8266_RX_STORAGE_DATAGRAM;
    f->link.rx.datagrams = (esp8266_datagram_storage_t){
        {f->arena, sizeof(f->arena)}, f->descriptors, 3u
    };
}

static void udp_feed(udp_fixture_t *f, const void *data, size_t count)
{
    if (f->rd == f->end) {
        f->rd = f->end = 0u;
    }
    assert(count <= sizeof(f->wire) - f->end);
    memcpy(f->wire + f->end, data, count);
    f->end += count;
}

static void udp_text(udp_fixture_t *f, const char *s)
{
    udp_feed(f, s, strlen(s));
}

static esp8266_status_t udp_step(udp_fixture_t *f, size_t budget)
{
    const esp8266_budget_t b = {budget, 8u, 1u, 0u};
    esp8266_work_t work = {0};
    const size_t prior = f->rd;
    const esp8266_status_t s = esp8266_process(&f->h, &b, &work);
    assert(work.rx_bytes == f->rd - prior && work.rx_bytes <= budget);
    assert(!work.tx_bytes && !work.events && work.transitions == 1u);
    return s;
}

static void udp_drain(udp_fixture_t *f, size_t budget)
{
    for (size_t i = 0u; i < 160u; ++i) {
        const esp8266_status_t s = udp_step(f, budget);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
        if (f->rd == f->end && f->h.parser.chunk_offset == f->h.parser.chunk_length &&
            f->h.parser.state == ESP8266_PARSER_TEXT) {
            return;
        }
    }
    assert(false);
}

static void udp_header(udp_fixture_t *f, bool multi, bool remote, const char *length)
{
    udp_text(f, multi ? "+IPD,1," : "+IPD,");
    udp_text(f, length);
    udp_text(f, remote ? ",\"192.0.2.9\",1234:" : ":");
}

static void udp_receive(udp_fixture_t *f, const uint8_t *expected, size_t count, bool remote)
{
    uint8_t bytes[12] = {0};
    esp8266_datagram_read_t out = {.buffer = {bytes, sizeof(bytes)}};
    assert(esp8266_receive_datagram(&f->h, &f->link.handle, &out) == ESP8266_OK);
    assert(out.info.length == count && !out.info.offset && out.info.remote_valid == remote);
    assert(!memcmp(bytes, expected, count));
    if (remote) {
        const uint8_t ip[] = {192u, 0u, 2u, 9u};
        assert(out.info.remote.address.family == ESP8266_IP_V4 && out.info.remote.port == 1234u);
        assert(!memcmp(out.info.remote.address.address.v4.bytes, ip, sizeof(ip)));
    }
}

static void test_udp(void)
{
    static const uint8_t data[] = {0u, 'O', 'K', '\r', '\n', '>', 255u};
    for (size_t budget = 1u; budget <= 8u; ++budget) {
        for (unsigned int multi = 0u; multi < 2u; ++multi) {
            for (unsigned int remote = 0u; remote < 2u; ++remote) {
                udp_fixture_t f;
                udp_setup(&f, multi != 0u, remote != 0u, multi ? UINT32_MAX - 2u : 7u);
                udp_header(&f, multi != 0u, remote != 0u, "7");
                /* Header alone must reserve, not publish a descriptor. */
                for (size_t i = 0u; i < 80u && f.h.parser.state != ESP8266_PARSER_BINARY; ++i) {
                    assert(udp_step(&f, budget) == ESP8266_PENDING);
                }
                assert(f.h.parser.state == ESP8266_PARSER_BINARY && !f.link.datagram_count);
                esp8266_datagram_read_t out = {0};
                assert(esp8266_receive_datagram(&f.h, &f.link.handle, &out) == ESP8266_ERROR_BUSY);
                udp_feed(&f, data, sizeof(data));
                udp_drain(&f, budget);
                assert(f.link.datagram_count == 1u && f.link.buffered_rx_bytes == 7u);
                assert(esp8266_receive_datagram(&f.h, &f.link.handle, &out) == ESP8266_ERROR_BUFFER_OVERFLOW);
                assert(out.info.length == 7u && f.link.datagram_count == 1u);
                udp_receive(&f, data, sizeof(data), remote != 0u);
                assert(f.link.rx_write_offset == 7u);
                /* Second datagram crosses the payload-ring boundary. */
                udp_header(&f, multi != 0u, remote != 0u, "7");
                udp_feed(&f, data, sizeof(data));
                udp_drain(&f, budget);
                udp_header(&f, multi != 0u, remote != 0u, "0");
                udp_drain(&f, budget);
                assert(f.link.datagram_count == 2u && f.link.buffered_rx_bytes == 7u);
                esp8266_connection_handle_t stale = f.link.handle;
                ++stale.generation;
                assert(esp8266_receive_datagram(&f.h, &stale, &out) == ESP8266_ERROR_CONNECTION_LOST);
                udp_receive(&f, data, sizeof(data), remote != 0u);
                assert(esp8266_receive_datagram(&f.h, &f.link.handle, &out) == ESP8266_OK);
                assert(!out.info.length && !f.link.datagram_count && !f.link.buffered_rx_bytes);
                assert(esp8266_receive_datagram(&f.h, &f.link.handle, &out) == ESP8266_ERROR_NO_DATA);
                udp_header(&f, multi != 0u, remote != 0u, "2");
                udp_feed(&f, data, 2u);
                udp_drain(&f, budget);
                udp_receive(&f, data, 2u, remote != 0u);
            }
        }
    }
    udp_fixture_t f;
    udp_setup(&f, false, false, 0u);
    udp_text(&f, "+IPD,13:");
    assert(udp_step(&f, 32u) == ESP8266_ERROR_DATA_LOSS && !f.link.datagram_count);
    udp_setup(&f, false, false, 0u);
    for (size_t i = 0u; i < 3u; ++i) {
        udp_text(&f, "+IPD,0:");
        udp_drain(&f, 32u);
    }
    udp_text(&f, "+IPD,0:");
    assert(udp_step(&f, 32u) == ESP8266_ERROR_DATA_LOSS && f.link.datagram_count == 3u);
    udp_setup(&f, false, false, 0u);
    f.h.firmware_caps.known &= ~ESP8266_FW_UDP_DATAGRAM;
    udp_text(&f, "+IPD,1:x");
    assert(udp_step(&f, 32u) == ESP8266_ERROR_PROTOCOL && !f.link.datagram_count);
    udp_setup(&f, false, true, 0u);
    udp_text(&f, "+IPD,1,\"256.0.2.9\",1234:x");
    assert(udp_step(&f, 32u) == ESP8266_ERROR_PROTOCOL && !f.link.datagram_count);
    udp_setup(&f, false, false, UINT32_MAX - 2u);
    udp_text(&f, "+IPD,7:");
    assert(udp_step(&f, 32u) == ESP8266_PENDING);
    udp_feed(&f, data, 2u);
    assert(udp_step(&f, 32u) == ESP8266_PENDING && !f.link.datagram_count);
    f.now = f.h.parser.frame_deadline_ms;
    assert(udp_step(&f, 0u) == ESP8266_ERROR_TIMEOUT && !f.link.datagram_count);
}
#endif

int main(void)
{
#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && ESP8266_ENABLE_RX_LINEAR_BUFFER
    test_mode(ESP8266_RX_STORAGE_LINEAR);
    test_guards(ESP8266_RX_STORAGE_LINEAR);
#endif
#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && ESP8266_ENABLE_RX_RING_BUFFER
    test_mode(ESP8266_RX_STORAGE_RING);
    test_guards(ESP8266_RX_STORAGE_RING);
#endif
#if ESP8266_ENABLE_UDP
    test_udp();
#endif
    puts("PASS ESP-04A/C2: qualified stream and UDP RX storage (when compiled)");
    return 0;
}
