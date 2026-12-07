/** @file test_session_commit.c
 * @brief T08C5 final session publication gate.
 */
#include "esp8266_recovery.h"
#include "esp8266_gmr.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char identity[] =
    "AT version:1.7.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.3.0.0(ESP8266_1MB)\r\n";
static const uint32_t base = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY |
    ESP8266_FW_NORMAL_MODE;

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_time_t now;
    uint32_t clock_step;
    uint32_t faults;
    unsigned int reads;
    unsigned int clocks;
    esp8266_io_status_t rx_status;
    bool extra;
    uint8_t rx[16];
    uint8_t bytes[256];
    esp8266_profile_t p[2];
    const esp8266_profile_t *registry[2];
} fixture_t;

static uint32_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clocks;
    const uint32_t now = f->now;
    f->now += f->clock_step;
    return now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    ++f->reads;
    assert(capacity <= 1u);
    if (f->rx_status == ESP8266_IO_BUSY) {
        return (esp8266_rx_result_t){.status = ESP8266_IO_BUSY};
    }
    const size_t count = f->extra && capacity ? 1u : 0u;
    if (count) {
        data[0] = (uint8_t)'X';
    }
    return (esp8266_rx_result_t){count, f->faults, f->rx_status};
}

static void setup(fixture_t *f, unsigned int owner, esp8266_time_t now)
{
    *f = (fixture_t){0};
    esp8266_handle_t *h = &f->h;
    f->now = now;
    f->port.context = f;
    f->port.required.now_ms = clock_now;
    f->port.required.read_rx = read_rx;
    h->port = &f->port;
    h->config.workspace.rx_chunk = (esp8266_buffer_t){f->rx, sizeof(f->rx)};
    h->next_transaction_id = 23u;
    h->tx_quiescence_required = true;
    h->state = owner == 0u ? ESP8266_STATE_PROBING : ESP8266_STATE_RECOVERING;
    h->start_phase = owner == 2u ? ESP8266_START_FINISHED : ESP8266_START_ACTIVE;
    h->start_deadline_ms = now + 20u;
    h->recovery.deadline_ms = now + 20u;
    h->recovery.deadline_valid = owner == 2u;
    h->config.attach_mode = owner == 0u ? ESP8266_ATTACH_CLEAN_SESSION :
        ESP8266_ATTACH_CONTROLLED_RESET;
    if (owner != 0u) {
        h->recovery.physical_phase = ESP8266_PHYSICAL_DONE;
        h->recovery.boot_phase = ESP8266_BOOT_QUALIFIED;
    }
    if (owner == 2u) {
        h->session_id = 9u;
        h->fault = (esp8266_fault_info_t){.latched = true, .valid = true,
            .status = ESP8266_ERROR_DATA_LOSS, .session_id = 9u};
    }
    h->recovery.at_probe_phase = ESP8266_AT_PROBE_DONE;
    h->recovery.at_probe_offset = 4u;
    h->recovery.gmr_probe_phase = ESP8266_AT_PROBE_DONE;
    h->recovery.gmr_probe_offset = 8u;
    h->config.workspace.command = (esp8266_buffer_t){f->bytes, sizeof(f->bytes)};
    assert(esp8266_gmr_begin(&h->recovery.gmr, &h->config.workspace.command) == ESP8266_OK);
    const char *p = identity;
    while (*p) {
        const char *e = strstr(p, "\r\n");
        assert(e != NULL);
        const esp8266_const_buffer_t line = {(const uint8_t *)p, (size_t)(e - p)};
        assert(esp8266_gmr_line(&h->recovery.gmr, &line) == ESP8266_PENDING);
        p = e + 2;
    }
    const esp8266_const_buffer_t ok = {(const uint8_t *)"OK", 2u};
    assert(esp8266_gmr_line(&h->recovery.gmr, &ok) == ESP8266_OK);
    f->p[0] = (esp8266_profile_t){
        .limits = {.max_command_length = 256u},
        .version = {2u, 3u, 0u, 0u},
        .identity = {(const uint8_t *)identity, sizeof(identity) - 1u},
        .capabilities = {.known = base | ESP8266_FW_TCP_CLIENT | ESP8266_FW_TLS_SERVER,
                         .supported = base | ESP8266_FW_TCP_CLIENT},
        .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    f->p[1] = f->p[0];
    f->registry[0] = &f->p[0];
    f->registry[1] = &f->p[1];
    h->config.profile_registry = (esp8266_profile_registry_t){f->registry, 1u};
}


static void rejected(fixture_t *f, size_t budget, esp8266_status_t expected)
{
    const esp8266_session_id_t session = f->h.session_id;
    const esp8266_fault_info_t fault = f->h.fault;
    const esp8266_profile_t *profile = f->h.profile;
    const esp8266_firmware_info_t firmware = f->h.firmware;
    const esp8266_firmware_caps_t caps = f->h.firmware_caps;
    const esp8266_at_probe_result_t r = esp8266_bootstrap_commit_step(&f->h, budget);
    assert(r.status == expected && r.rx_copied <= budget && !r.tx_accepted);
    assert(f->h.session_id == session && !f->h.synchronized);
    assert(f->h.state != ESP8266_STATE_READY && f->h.profile == profile);
    assert(f->h.fault.latched == fault.latched && f->h.fault.valid == fault.valid &&
           f->h.fault.session_id == fault.session_id && f->h.fault.status == fault.status);
    assert(f->h.firmware.family == firmware.family && f->h.firmware_caps.known == caps.known &&
           f->h.firmware_caps.supported == caps.supported);
    assert(f->h.recovery.gmr.phase == ESP8266_GMR_DONE);
    assert(f->h.next_transaction_id == 23u && f->h.tx_quiescence_required);
}

static void test_success(void)
{
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
            for (unsigned int last = 0u; last < 2u; ++last) {
                fixture_t f;
                const uint32_t now = wrap ? UINT32_MAX - 4u : 9u;
                setup(&f, owner, now);
                if (owner == 2u && last) {
                    f.h.session_id = UINT32_MAX - 1u;
                }
                const esp8266_session_id_t old = f.h.session_id;
                f.now = now + 19u;
                if (!ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
                    rejected(&f, 1u, ESP8266_ERROR_INVALID_CONFIG);
                    continue;
                }
                rejected(&f, 0u, ESP8266_PENDING);
                f.rx_status = ESP8266_IO_BUSY;
                rejected(&f, 1u, ESP8266_ERROR_BUSY);
                f.rx_status = ESP8266_IO_OK;
                assert(esp8266_bootstrap_commit_step(&f.h, 1u).status == ESP8266_OK);
                assert(f.h.state == ESP8266_STATE_READY && f.h.synchronized);
                assert(f.h.session_id == old + 1u && f.h.profile == &f.p[0]);
                assert(f.h.firmware.binary_version_valid && f.h.firmware.binary_version.major == 2u);
                assert(f.h.firmware_caps.known == base && f.h.firmware_caps.supported == base);
                assert(f.h.fault.valid == (owner == 2u) && !f.h.fault.latched);
                if (owner == 2u) {
                    assert(f.h.fault.session_id == 9u && f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
                }
                assert(f.h.last_error == ESP8266_OK && f.h.last_process_ms == f.now);
                assert(f.h.start_phase == ESP8266_START_FINISHED && !f.h.recovery.deadline_valid);
                assert(f.h.recovery.gmr.phase == ESP8266_GMR_IDLE && !f.h.recovery.gmr.identity.data);
                assert(f.h.next_transaction_id == 23u && f.h.tx_quiescence_required);
                assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
                assert(memcmp(f.bytes, identity, sizeof(identity) - 1u) == 0);
                esp8266_time_t deadline = 0u;
                assert(esp8266_next_deadline(&f.h, &deadline) == ESP8266_ERROR_NO_DATA);
                const unsigned int reads = f.reads;
                assert(esp8266_bootstrap_commit_step(&f.h, 1u).status == ESP8266_ERROR_INVALID_STATE);
                assert(f.reads == reads && f.h.session_id == old + 1u);
            }
        }
    }
}

static void test_failures(void)
{
    fixture_t f;
    assert(esp8266_bootstrap_commit_step(NULL, 1u).status == ESP8266_ERROR_INVALID_ARG);
    setup(&f, 2u, 0u);
    f.h.session_id = UINT32_MAX;
    rejected(&f, 1u, ESP8266_ERROR_ID_EXHAUSTED);
    assert(f.reads == 0u && f.clocks == 0u);
    setup(&f, 0u, 0u);
    f.now = 20u;
    rejected(&f, 1u, ESP8266_ERROR_TIMEOUT);
    assert(f.reads == 0u);
    setup(&f, 0u, 0u);
    f.bytes[0] ^= 1u;
    rejected(&f, 1u, ESP8266_ERROR_UNSUPPORTED);
    assert(f.reads == 0u);
    if (!ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
        return;
    }
    setup(&f, 2u, 0u);
    f.now = 19u;
    f.clock_step = 1u;
    rejected(&f, 1u, ESP8266_ERROR_TIMEOUT);
    assert(f.reads == 0u);
    setup(&f, 2u, 0u);
    f.now = 18u;
    f.clock_step = 1u;
    rejected(&f, 1u, ESP8266_ERROR_TIMEOUT);
    assert(f.reads == 1u);
    setup(&f, 0u, 0u);
    f.extra = true;
    rejected(&f, 1u, ESP8266_ERROR_PROTOCOL);
    assert(f.h.parser.chunk_length == 1u && f.rx[0] == (uint8_t)'X');
    setup(&f, 0u, 0u);
    f.h.parser.chunk_length = 1u;
    f.rx[0] = (uint8_t)'Z';
    rejected(&f, 1u, ESP8266_ERROR_PROTOCOL);
    assert(f.h.parser.chunk_length == 1u && f.rx[0] == (uint8_t)'Z');
    setup(&f, 2u, 0u);
    f.faults = ESP8266_RX_OVERRUN;
    const esp8266_at_probe_result_t fault = esp8266_bootstrap_commit_step(&f.h, 0u);
    assert(fault.status == ESP8266_ERROR_DATA_LOSS && fault.uart_faults == ESP8266_RX_OVERRUN);
    assert(f.h.parser.state == ESP8266_PARSER_LOST && f.h.session_id == 9u);
    assert(f.h.fault.latched && f.h.state == ESP8266_STATE_RECOVERING);
    setup(&f, 0u, 0u);
    f.rx_status = ESP8266_IO_ERROR;
    rejected(&f, 1u, ESP8266_ERROR_UART);
}

#if ESP8266_ENABLE_NETWORK && ESP8266_ENABLE_TCP
static void test_network_retirement(void)
{
    if (!ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
        return;
    }
    fixture_t f;
    setup(&f, 2u, 0u);
    esp8266_connection_t records[2] = {0};
    const esp8266_rx_config_t initial[2] = {
        {.mode = ESP8266_RX_STORAGE_NONE, .overflow = ESP8266_RX_OVERFLOW_DROP_NEW},
        {.mode = ESP8266_RX_STORAGE_NONE, .overflow = ESP8266_RX_OVERFLOW_INVALIDATE}
    };
    f.h.config.features = ESP8266_FEATURE_TCP;
    f.h.config.network = (esp8266_network_config_t){
        .connections = {records, 2u}, .initial_rx = initial, .initial_rx_count = 2u,
        .max_rx_chunk_size = 1u, .max_tx_chunk_size = 1u
    };
    for (size_t i = 0u; i < 2u; ++i) {
        records[i].handle.session_id = 9u;
        records[i].handle.generation = 1u;
        records[i].state = ESP8266_CONNECTION_OPEN;
        records[i].buffered_rx_bytes = 12u;
    }
    f.h.network.table_valid = true;
    assert(esp8266_bootstrap_commit_step(&f.h, 1u).status == ESP8266_OK);
    assert(!f.h.network.table_valid && f.h.network.mode == ESP8266_CONNECTION_MODE_UNKNOWN);
    for (size_t i = 0u; i < 2u; ++i) {
        assert(!records[i].handle.session_id && !records[i].handle.generation);
        assert(!records[i].buffered_rx_bytes && records[i].state == ESP8266_CONNECTION_UNKNOWN);
        assert(records[i].rx.overflow == initial[i].overflow);
    }
}
#endif

int main(void)
{
    test_success();
    test_failures();
#if ESP8266_ENABLE_NETWORK && ESP8266_ENABLE_TCP
    test_network_retirement();
#endif
    puts("PASS T08C5: session publication, RX gate, generation and retirement");
    return 0;
}
