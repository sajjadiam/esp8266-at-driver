/** @file test_port_integration.c
 * @brief Core + buffered UART + physical recovery end-to-end host model.
 */
#include "esp8266.h"
#include "esp8266_buffered_port.h"
#include "esp8266_recovery_port.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t h;
    esp8266_buffered_port_t uart;
    esp8266_recovery_port_t physical;
    esp8266_profile_t profile;
    const esp8266_profile_t *registry[1];
    uint8_t rx[256], tx[3], line[128], command[256], chunk[64];
    uint8_t wire[12];
    size_t written;
    uint32_t now;
    unsigned int epoch;
    bool locked, inactive, armed, qualified;
} fixture_t;

static const esp8266_recovery_method_t methods[] = {ESP8266_RECOVERY_RESET};
static const char *const stems[] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR"
};
static const char identity[] =
    "AT version:2.3.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.2.0(ESP8266_1MB)\r\n";
static const uint8_t probes[] = "AT\r\nAT+GMR\r\n";
#if ESP8266_ENABLE_CUSTOM_AT
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT}
};
#endif

static uintptr_t enter(void *context)
{
    fixture_t *f = context;
    assert(!f->locked);
    f->locked = true;
    return 1u;
}

static void leave(void *context, uintptr_t state)
{
    fixture_t *f = context;
    assert(f->locked && state == 1u);
    f->locked = false;
}

static uint32_t now_ms(void *context)
{
    const fixture_t *f = context;
    return f->now;
}

static void enqueue(fixture_t *f, const char *text)
{
    const size_t n = strlen(text);
    assert(esp8266_buffered_port_rx_push(&f->uart, (const uint8_t *)text, n) == n);
}

static esp8266_io_status_t control(void *context, bool inactive)
{
    fixture_t *f = context;
    assert(f->uart.port.optional.query_tx_idle(&f->uart) == ESP8266_IO_OK);
    assert(inactive != f->inactive);
    if (inactive) {
        f->armed = false;
        f->qualified = false;
    } else {
        assert(f->armed);
        enqueue(f, "ready\r\n");
    }
    f->inactive = inactive;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t retire(void *context)
{
    fixture_t *f = context;
    assert(f->inactive && !f->armed);
    assert(esp8266_buffered_port_rearm(&f->uart));
    f->written = 0u;
    f->armed = true;
    ++f->epoch;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t boot(void *context)
{
    fixture_t *f = context;
    assert(f->armed && !f->inactive && !f->qualified);
    /* Release is independently modeled as normal AT boot; not a real proof. */
    uint8_t bytes[7];
    const esp8266_rx_result_t r = f->uart.port.required.read_rx(&f->uart, bytes, sizeof(bytes));
    assert(r.status == ESP8266_IO_OK && !r.faults && r.count == sizeof(bytes));
    assert(!memcmp(bytes, "ready\r\n", sizeof(bytes)));
    f->qualified = true;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t abort_tx(void *context)
{
    fixture_t *f = context;
    assert(!f->uart.active_ticket);
    esp8266_buffered_port_tx_shutdown(&f->uart);
    return ESP8266_IO_OK;
}

static void setup(fixture_t *f, uint32_t now)
{
    *f = (fixture_t){0};
    f->now = now;
    const esp8266_buffered_port_config_t uart = {
        .context = f, .enter = enter, .leave = leave, .now_ms = now_ms,
        .rx = f->rx, .rx_capacity = sizeof(f->rx), .tx = f->tx, .tx_capacity = sizeof(f->tx)
    };
    assert(esp8266_buffered_port_init(&f->uart, &uart));
    const esp8266_recovery_port_config_t physical = {
        .uart = &f->uart.port, .context = f, .ops = {control, retire, boot, abort_tx},
        .actuator = ESP8266_RECOVERY_PORT_RESET, .timing = {.reset_hold_ms = 2u}
    };
    assert(esp8266_recovery_port_init(&f->physical, &physical));
    const uint32_t base = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY | ESP8266_FW_NORMAL_MODE;
    f->profile = (esp8266_profile_t){
        .limits = {.max_command_length = 256u}, .version = {2u, 2u, 0u, 0u},
        .identity = {(const uint8_t *)identity, sizeof(identity) - 1u},
        .capabilities = {base, base}, .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    f->registry[0] = &f->profile;
    esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {f->line, sizeof(f->line)},
            .command = {f->command, sizeof(f->command)}, .rx_chunk = {f->chunk, sizeof(f->chunk)}},
        .timeouts = {.tx_ms = 1000u, .command_ms = 1000u, .overall_ms = 2000u,
            .frame_ms = 1000u, .boot_ms = 1000u, .recovery_ms = 2000u,
            .prompt_ms = 1000u, .send_result_ms = 1000u},
        .command_table = {stems, sizeof(stems) / sizeof(stems[0])},
        .attach_mode = ESP8266_ATTACH_CONTROLLED_RESET,
        .profile_registry = {f->registry, 1u},
        .recovery = {.methods = methods, .method_count = 1u, .max_attempts = 1u}
    };
#if ESP8266_ENABLE_CUSTOM_AT
    f->profile.rules = rules;
    f->profile.rule_count = ESP8266_CMD_COUNT;
    config.features = ESP8266_FEATURE_CUSTOM_AT;
#endif
    assert(esp8266_init(&f->h, &config, &f->physical.port) == ESP8266_OK);
    assert(esp8266_start(&f->h) == ESP8266_PENDING);
}

/* Hardware consumes a single byte each scheduling turn; no acceptance shortcut. */
static void pump(fixture_t *f)
{
    uint8_t byte;
    uint32_t ticket = 0u;
    if (!esp8266_buffered_port_tx_take(&f->uart,
        &(const esp8266_buffered_tx_staging_t){.data = &byte, .capacity = 1u}, &ticket)) {
        return;
    }
    assert(f->qualified && !f->inactive && f->written < sizeof(f->wire));
    assert(byte == probes[f->written]);
    f->wire[f->written++] = byte;
    assert(esp8266_buffered_port_tx_finish(&f->uart, ticket, true));
    if (f->written == 4u) {
        enqueue(f, "\r\nOK\r\n");
    } else if (f->written == sizeof(f->wire)) {
        enqueue(f, identity);
        enqueue(f, "\r\nOK\r\n");
    }
}

static esp8266_status_t step(fixture_t *f, size_t rx, size_t tx, bool service)
{
    const esp8266_budget_t budget = {rx, tx, 1u, 0u};
    esp8266_work_t work = {0};
    const esp8266_status_t s = esp8266_process(&f->h, &budget, &work);
    assert(work.rx_bytes <= rx && work.tx_bytes <= tx && work.transitions <= 1u);
    if (service) {
        pump(f);
    }
    ++f->now;
    return s;
}

static void ready(fixture_t *f, size_t rx, size_t tx, esp8266_session_id_t session)
{
    for (size_t i = 0u; i < 900u && f->h.state != ESP8266_STATE_READY; ++i) {
        const esp8266_status_t s = step(f, rx, tx, true);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
    }
    assert(f->h.state == ESP8266_STATE_READY && f->h.synchronized);
    assert(f->h.session_id == session && f->epoch == session);
    assert(f->written == sizeof(f->wire) && !memcmp(f->wire, probes, sizeof(f->wire)));
    assert(step(f, rx, tx, true) == ESP8266_OK && !f->h.tx_quiescence_required);
}

static void test_lifecycle(size_t rx, size_t tx, uint32_t now)
{
    fixture_t f;
    setup(&f, now);
    ready(&f, rx, tx, 1u);
    const uint32_t next_ticket = f.uart.next_ticket;
#if ESP8266_ENABLE_CUSTOM_AT
    const esp8266_command_t cmd = {.command = {(const uint8_t *)"AT", 2u}};
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(&f.h, &cmd, &id) == ESP8266_PENDING);
    assert(step(&f, rx, 1u, false) == ESP8266_PENDING);
    assert(f.uart.tx.count == 1u);
#endif
    enqueue(&f, "old\r\n");
    esp8266_buffered_port_fault(&f.uart, ESP8266_RX_LOSS | ESP8266_RX_OVERRUN);
    assert(step(&f, 0u, tx, false) == ESP8266_ERROR_DATA_LOSS);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 1u);
#if ESP8266_ENABLE_CUSTOM_AT
    assert(esp8266_recover(&f.h) == ESP8266_ERROR_BUSY);
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
    assert(result.transaction_id == id && result.session_id == 1u &&
        result.outcome == ESP8266_OUTCOME_UNKNOWN);
#endif
    assert(esp8266_recover(&f.h) == ESP8266_PENDING);
    ready(&f, rx, tx, 2u);
    assert(f.uart.next_ticket > next_ticket && !f.uart.faults);
    assert(f.h.fault.valid && !f.h.fault.latched);
    assert(esp8266_deinit(&f.h) == ESP8266_OK);
}

int main(void)
{
    if (!ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
        puts("port integration: SKIP (ESP-AT 2.3 profile disabled)");
        return 0;
    }
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            test_lifecycle(rx, tx, 7u);
            test_lifecycle(rx, tx, UINT32_MAX - 100u);
        }
    }
    puts("port integration: PASS");
    return 0;
}
