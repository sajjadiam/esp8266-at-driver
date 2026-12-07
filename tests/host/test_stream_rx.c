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
                assert(esp8266_read(&f.h, &stale, &dest, &received) == ESP8266_ERROR_CONNECTION_LOST);
                assert(received == 123u && out[0] == 0u);
                assert(esp8266_read(&f.h, &f.links[0].handle, &dest, &received) == ESP8266_OK);
                assert(received == 4u && !memcmp(out, payload, received));
                if (mode == ESP8266_RX_STORAGE_RING) {
                    header(&f, multi != 0u, "9:");
                    push(&f, payload, sizeof(payload));
                    drain_wire(&f, budget);
                    assert(f.links[0].buffered_rx_bytes == 14u);
                    dest.capacity = sizeof(out);
                    assert(esp8266_read(&f.h, &f.links[0].handle, &dest, &received) == ESP8266_OK);
                    assert(received == 14u && !memcmp(out, payload + 4u, 5u) &&
                           !memcmp(out + 5u, payload, 9u));
                } else {
                    dest.capacity = sizeof(out);
                    assert(esp8266_read(&f.h, &f.links[0].handle, &dest, &received) == ESP8266_OK);
                    assert(received == 5u && !memcmp(out, payload + 4u, 5u));
                }
                assert(!f.links[0].rx_read_offset && !f.links[0].rx_write_offset);
                assert(esp8266_read(&f.h, &f.links[0].handle, &dest, &received) == ESP8266_ERROR_NO_DATA);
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
    puts("PASS ESP-04A: qualified stream RX and storage (when compiled)");
    return 0;
}
