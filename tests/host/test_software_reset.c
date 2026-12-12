/** @file test_software_reset.c
 * @brief Public clean attach -> qualified software reset -> fresh session.
 * Synthetic backend, not a physical boot or UART qualification.
 */
#include "esp8266.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char *const stems[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR", [ESP8266_CMD_RST] = "AT+RST"
};
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
static const esp8266_compact_rule_t rules[] = {
    {ESP8266_CMD_RST, ESP8266_AT_EXECUTE, {.supported = true,
        .effects = ESP8266_AT_EFFECT_RESET, .required_capabilities = ESP8266_FW_BASE_AT}}
};
#else
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_RST][ESP8266_AT_EXECUTE] = {
        .supported = true, .effects = ESP8266_AT_EFFECT_RESET,
        .required_capabilities = ESP8266_FW_BASE_AT
    }
};
#endif
static const char identity[] =
    "AT version:2.3.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.2.0(ESP8266_1MB)\r\n";
static const char wire[] = "AT\r\nAT+GMR\r\nAT+RST\r\nAT\r\nAT+GMR\r\n";
static const char boot_bytes[] = "OK\r\nready\r\n";
static const esp8266_recovery_method_t methods[] = {ESP8266_RECOVERY_SOFTWARE, ESP8266_RECOVERY_RESET};

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    esp8266_profile_t profile;
    const esp8266_profile_t *registry[1];
    uint8_t line[128], command[256], chunk[64], rx[512], sent[32];
    size_t read_offset, read_length, written;
    esp8266_time_t now;
    uint32_t faults, tx_delay;
    unsigned int arms, idles, boots, reads, writes, controls, retirements;
    bool reset_asserted;
    esp8266_io_status_t arm_status, idle_status, boot_status, tx_status;
    bool armed, booted, suppress_boot;
    unsigned int reset_echo_mode; /* 0: off, 1: immediate, 2: delayed. */
    size_t reset_echo_read;
} fixture_t;

static void enqueue(fixture_t *f, const char *s)
{
    const size_t n = strlen(s);
    assert(n <= sizeof(f->rx) - f->read_length);
    memcpy(f->rx + f->read_length, s, n);
    f->read_length += n;
}

static uint32_t clock_now(void *context)
{
    return ((fixture_t *)context)->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    ++f->reads;
    /* During reset retirement and boot, only qualify_boot owns boot bytes. */
    assert(f->written < 20u || f->booted);
    const size_t available = f->read_length - f->read_offset;
    const size_t n = capacity < available ? capacity : available;
    if (n) {
        memcpy(data, f->rx + f->read_offset, n);
        f->read_offset += n;
        if (f->armed && !f->booted && f->reset_echo_mode) {
            f->reset_echo_read += n;
        }
    }
    return (esp8266_rx_result_t){n, f->faults, ESP8266_IO_OK};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    ++f->writes;
    if (f->tx_status == ESP8266_IO_BUSY) {
        return (esp8266_tx_result_t){0u, ESP8266_IO_BUSY};
    }
    assert(length <= sizeof(f->sent) - f->written);
    assert(memcmp(data, wire + f->written, length) == 0);
    if (f->written >= 12u && f->written < 20u) {
        assert(f->armed && !f->booted);
    } else if (f->written >= 20u) {
        assert(f->booted);
    }
    if (f->written >= 12u && f->written < 20u && f->reset_echo_mode == 1u) {
        char echo[9] = {0};
        assert(length < sizeof(echo));
        memcpy(echo, data, length);
        enqueue(f, echo);
    }
    memcpy(f->sent + f->written, data, length);
    f->written += length;
    f->now += f->tx_delay;
    if (f->written == 4u || f->written == 24u) {
        enqueue(f, "\r\nOK\r\n");
    } else if (f->written == 12u || f->written == 32u) {
        enqueue(f, identity);
        enqueue(f, "\r\nOK\r\n");
    } else if (f->written == 20u && !f->suppress_boot) {
        if (f->reset_echo_mode == 2u) {
            enqueue(f, "AT+RST\r\n");
        }
        enqueue(f, boot_bytes);
    }
    return (esp8266_tx_result_t){length, f->tx_status};
}

static esp8266_io_status_t arm(void *context)
{
    fixture_t *f = context;
    ++f->arms;
    assert(f->written == 12u && f->read_offset == f->read_length && !f->armed);
    if (f->arm_status == ESP8266_IO_OK) {
        f->armed = true;
    }
    return f->arm_status;
}

static esp8266_io_status_t idle(void *context)
{
    fixture_t *f = context;
    ++f->idles;
    return f->idle_status;
}

static esp8266_io_status_t reset_control(void *context, bool asserted)
{
    fixture_t *f = context;
    assert(!f->h.tx_quiescence_required && asserted != f->reset_asserted);
    if (!asserted) {
        assert(f->retirements == 1u);
    }
    ++f->controls;
    f->reset_asserted = asserted;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t retire_rx(void *context)
{
    fixture_t *f = context;
    assert(f->reset_asserted);
    ++f->retirements;
    f->read_offset = f->read_length;
    f->armed = false;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t boot(void *context)
{
    fixture_t *f = context;
    ++f->boots;
    if (f->h.recovery.method_index == 1u) {
        assert(!f->reset_asserted && f->retirements == 1u && !f->armed);
        f->booted = true;
        return ESP8266_IO_OK;
    }
    assert(f->armed && f->written == 20u && !f->h.tx_quiescence_required);
    if (f->boot_status != ESP8266_IO_OK) {
        return f->boot_status;
    }
    /* The synthetic backend observes its own read history and owns the
     * remaining echo suffix only after complete reset TX and retirement. */
    if (f->reset_echo_mode) {
        static const char reset_echo[] = "AT+RST\r\n";
        assert(f->reset_echo_read <= sizeof(reset_echo) - 1u);
        const size_t remaining = sizeof(reset_echo) - 1u - f->reset_echo_read;
        if (f->read_length - f->read_offset < remaining + sizeof(boot_bytes) - 1u) {
            return ESP8266_IO_BUSY;
        }
        assert(!memcmp(f->rx + f->read_offset, reset_echo + f->reset_echo_read, remaining));
        f->read_offset += remaining;
        f->reset_echo_read += remaining;
    }
    if (f->read_length - f->read_offset != sizeof(boot_bytes) - 1u) {
        return ESP8266_IO_BUSY;
    }
    assert(memcmp(f->rx + f->read_offset, boot_bytes, sizeof(boot_bytes) - 1u) == 0);
    f->read_offset += sizeof(boot_bytes) - 1u;
    f->booted = true;
    return ESP8266_IO_OK;
}

static esp8266_status_t step(fixture_t *f, size_t rx, size_t tx)
{
    const esp8266_budget_t budget = {rx, tx, 1u, 0u};
    esp8266_work_t work = {0};
    const size_t before = f->written;
    const unsigned int reads = f->reads, writes = f->writes;
    const unsigned int aux = f->arms + f->idles + f->boots + f->controls + f->retirements;
    const esp8266_status_t s = esp8266_process(&f->h, &budget, &work);
    assert(work.rx_bytes <= rx && work.tx_bytes <= tx && work.events == 0u);
    assert(work.tx_bytes == f->written - before && work.transitions == 1u);
    assert(f->reads - reads <= 1u && f->writes - writes <= 1u);
    assert(f->arms + f->idles + f->boots + f->controls + f->retirements - aux <= 1u);
    ++f->now;
    return s;
}

static void setup_policy(fixture_t *f, esp8266_time_t now, bool fallback)
{
    *f = (fixture_t){0};
    f->now = now;
    f->port = (esp8266_port_t){
        .context = f, .required = {read_rx, write_tx, clock_now},
         .optional = {.query_tx_idle = idle, .qualify_boot = boot, .prepare_software_reset = arm,
            .set_reset_asserted = reset_control, .retire_rx = retire_rx},
        .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_BOOT_QUALIFICATION |
            ESP8266_HW_SOFTWARE_RESET_EPOCH | ESP8266_HW_RESET | ESP8266_HW_RX_RETIREMENT,
        .timing = {.reset_hold_ms = 2u}
    };
    const uint32_t caps = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY | ESP8266_FW_NORMAL_MODE;
    f->profile = (esp8266_profile_t){
        .commands = {stems, sizeof(stems) / sizeof(stems[0])},
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
        .compact_rules = rules, .compact_rule_count = sizeof(rules) / sizeof(rules[0]),
#else
        .rules = rules, .rule_count = sizeof(rules) / sizeof(rules[0]),
#endif
        .limits = {.max_command_length = 256u}, .version = {2u, 2u, 0u, 0u},
        .identity = {(const uint8_t *)identity, sizeof(identity) - 1u},
        .capabilities = {caps, caps}, .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    f->registry[0] = &f->profile;
    const esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {f->line, sizeof(f->line)},
            .command = {f->command, sizeof(f->command)}, .rx_chunk = {f->chunk, sizeof(f->chunk)}},
        .timeouts = {.tx_ms = 1000u, .command_ms = 1000u, .overall_ms = 2000u,
            .frame_ms = 1000u, .boot_ms = 1000u, .recovery_ms = 3000u},
        .command_table = {stems, sizeof(stems) / sizeof(stems[0])},
        .attach_mode = ESP8266_ATTACH_CLEAN_SESSION,
        .profile_registry = {f->registry, 1u},
        .recovery = {.methods = methods, .method_count = fallback ? 2u : 1u,
            .max_attempts = fallback ? 2u : 1u, .backoff_ms = fallback ? 3u : 0u}
    };
    if (!ESP8266_ENABLE_SOFTWARE_RESET) {
        assert(esp8266_init(&f->h, &config, &f->port) == ESP8266_ERROR_INVALID_CONFIG);
        assert(f->h.state == ESP8266_STATE_UNINITIALIZED);
        assert(!f->arms && !f->reads && !f->writes && !f->controls);
        return;
    }
    assert(esp8266_init(&f->h, &config, &f->port) == ESP8266_OK);
    assert(esp8266_start(&f->h) == ESP8266_PENDING);
    for (size_t i = 0u; i < 400u && f->h.state != ESP8266_STATE_READY; ++i) {
        const esp8266_status_t s = step(f, 16u, 8u);
        assert(s == ESP8266_PENDING || s == ESP8266_OK);
    }
    assert(f->h.state == ESP8266_STATE_READY && f->h.session_id == 1u && f->written == 12u);
    assert(step(f, 1u, 0u) == ESP8266_OK && !f->h.tx_quiescence_required);
    assert(esp8266_recover(&f->h) == ESP8266_PENDING);
}

static void setup(fixture_t *f, esp8266_time_t now)
{
    setup_policy(f, now, false);
}

static void test_sequences(void)
{
    for (size_t tx = 1u; tx <= 8u; ++tx) {
        for (size_t rx = 1u; rx <= 4u; ++rx) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                fixture_t f;
                setup(&f, wrap ? UINT32_MAX - 100u : 7u);
                const esp8266_time_t deadline = f.h.recovery.deadline_ms;
                assert(step(&f, 0u, 0u) == ESP8266_PENDING);
                assert(step(&f, 0u, tx) == ESP8266_PENDING && !f.arms);
                f.arm_status = ESP8266_IO_BUSY;
                assert(step(&f, rx, tx) == ESP8266_PENDING && f.arms == 1u);
                f.arm_status = ESP8266_IO_OK;
                assert(step(&f, rx, tx) == ESP8266_PENDING && f.armed);
                f.tx_status = ESP8266_IO_BUSY;
                assert(step(&f, rx, tx) == ESP8266_PENDING && f.written == 12u);
                f.tx_status = ESP8266_IO_OK;
                for (size_t i = 0u; i < 600u && f.h.state != ESP8266_STATE_READY; ++i) {
                    const esp8266_status_t s = step(&f, rx, tx);
                    assert(s == ESP8266_PENDING || s == ESP8266_OK);
                    if (f.h.state != ESP8266_STATE_READY) {
                        assert(f.h.session_id == 1u && !f.h.synchronized);
                        assert(f.h.recovery.deadline_ms == deadline);
                    }
                }
                assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 2u);
                assert(f.arms == 2u && f.boots == 1u && f.idles == 2u && f.written == 32u);
                assert(!memcmp(f.sent, wire, sizeof(f.sent)) && f.h.profile == &f.profile);
                assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY && f.h.next_transaction_id == 1u);
            }
        }
    }
}

/* Echo ownership is split at complete command acceptance, not at a
 * guessed delay or a ready token. No extra software reset is permitted. */
static void test_reset_echo(void)
{
    for (unsigned int mode = 1u; mode <= 2u; ++mode) {
        for (size_t tx = 1u; tx <= 8u; ++tx) {
            for (size_t rx = 1u; rx <= 4u; rx *= 2u) {
                fixture_t f;
                setup(&f, UINT32_MAX - 100u);
                f.reset_echo_mode = mode;
                const esp8266_time_t deadline = f.h.recovery.deadline_ms;
                for (size_t n = 0u; n < 800u && f.h.state != ESP8266_STATE_READY; ++n) {
                    const esp8266_status_t status = step(&f, rx, tx);
                    assert(status == ESP8266_PENDING || status == ESP8266_OK);
                    if (f.h.state != ESP8266_STATE_READY) {
                        assert(f.h.session_id == 1u && !f.h.synchronized);
                        assert(f.h.recovery.deadline_ms == deadline);
                    }
                }
                assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 2u);
                assert(f.arms == 1u && f.boots == 1u && f.written == sizeof(f.sent));
                assert(!memcmp(f.sent, wire, sizeof(f.sent)));
                assert(f.reset_echo_read == 8u && f.read_offset == f.read_length);
            }
        }
    }

    /* Before full TX, a mismatch or a byte beyond the accepted prefix
     * must stop the epoch without consuming boot evidence or replaying TX. */
    for (unsigned int mode = 0u; mode < 3u; ++mode) {
        fixture_t f;
        setup(&f, 0u);
        assert(step(&f, 1u, 1u) == ESP8266_PENDING);
        assert(step(&f, 1u, 1u) == ESP8266_PENDING && f.armed);
        assert(step(&f, 1u, 1u) == ESP8266_PENDING && f.written == 13u);
        enqueue(&f, mode == 0u ? "X" : mode == 1u ? "AT" : "AA");
        if (mode) {
            assert(step(&f, 1u, 1u) == ESP8266_PENDING);
            assert(f.written == 13u);
        }
        assert(step(&f, 1u, 1u) == ESP8266_ERROR_PROTOCOL);
        assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 1u);
        assert(!f.h.synchronized && !f.boots && f.written == 13u && f.arms == 1u);
    }
    puts("PASS: software reset echo partitions and rejection");
}

static void test_guards(void)
{
    fixture_t f;
    setup(&f, 0u);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    f.faults = ESP8266_RX_OVERRUN;
    assert(step(&f, 0u, 8u) == ESP8266_ERROR_DATA_LOSS && f.written == 12u);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.arms);
    setup(&f, 0u);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    enqueue(&f, "ready\r\n");
    assert(step(&f, 1u, 8u) == ESP8266_ERROR_PROTOCOL && f.written == 12u);
    setup(&f, 0u);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    f.arm_status = ESP8266_IO_ERROR;
    assert(step(&f, 1u, 8u) == ESP8266_ERROR_PORT && f.written == 12u);
    setup(&f, 0u);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    esp8266_time_t next = 0u;
    assert(esp8266_next_deadline(&f.h, &next) == ESP8266_OK);
    assert(next == f.h.recovery.physical_deadline_ms);
    f.tx_delay = 1000u;
    assert(step(&f, 1u, 2u) == ESP8266_ERROR_TIMEOUT && f.written == 14u);
    assert(f.h.tx_quiescence_required && f.h.session_id == 1u);
    setup(&f, 0u);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    f.tx_status = ESP8266_IO_ERROR;
    assert(step(&f, 1u, 2u) == ESP8266_ERROR_UART && f.written == 14u);
    assert(f.h.tx_quiescence_required && f.h.recovery.attempt == 1u);
    setup(&f, 0u);
    f.suppress_boot = true;
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING);
    assert(step(&f, 1u, 8u) == ESP8266_PENDING && f.written == 20u);
    f.idle_status = ESP8266_IO_BUSY;
    assert(step(&f, 0u, 0u) == ESP8266_PENDING && !f.boots);
    f.idle_status = ESP8266_IO_OK;
    assert(step(&f, 0u, 0u) == ESP8266_PENDING && !f.boots);
    assert(step(&f, 0u, 0u) == ESP8266_PENDING);
    assert(step(&f, 0u, 0u) == ESP8266_PENDING && f.boots == 1u);
    f.now = f.h.recovery.physical_deadline_ms;
    assert(step(&f, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 1u && f.written == 20u);
}

static void test_physical_fallback(void)
{
    for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
        fixture_t f;
        setup_policy(&f, wrap ? UINT32_MAX - 100u : 7u, true);
        f.suppress_boot = true;
        const esp8266_time_t deadline = f.h.recovery.deadline_ms;
        for (unsigned int i = 0u; i < 30u && f.h.recovery.boot_phase != ESP8266_BOOT_WAIT; ++i) {
            assert(step(&f, 4u, 2u) == ESP8266_PENDING);
        }
        assert(f.written == 20u && f.h.recovery.boot_phase == ESP8266_BOOT_WAIT);
        f.now = f.h.recovery.physical_deadline_ms;
        assert(step(&f, 0u, 0u) == ESP8266_PENDING);
        assert(f.h.recovery.retry_wait && f.h.recovery.method_index == 1u &&
               f.h.recovery.attempt == 2u);
        assert(f.h.fault.latched && f.h.fault.status == ESP8266_ERROR_TIMEOUT);
        assert(f.h.session_id == 1u && !f.h.synchronized);
        for (unsigned int i = 0u; i < 400u && f.h.state != ESP8266_STATE_READY; ++i) {
            const esp8266_status_t status = step(&f, 4u, 2u);
            assert(status == ESP8266_PENDING || status == ESP8266_OK);
            if (f.h.state != ESP8266_STATE_READY) {
                assert(f.h.recovery.deadline_ms == deadline && f.h.recovery.attempt == 2u);
            }
        }
        assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 2u);
        assert(f.arms == 1u && f.controls == 2u && f.retirements == 1u);
        assert(f.written == sizeof(f.sent) && !memcmp(f.sent, wire, sizeof(f.sent)));
        assert(f.h.fault.valid && !f.h.fault.latched &&
               f.h.fault.status == ESP8266_ERROR_TIMEOUT);
    }
}

int main(void)
{
    if (ESP8266_ENABLE_PROFILE_ESP_AT_2_3 && !ESP8266_ENABLE_SOFTWARE_RESET) {
        fixture_t f;
        setup_policy(&f, 0u, false);
        setup_policy(&f, 0u, true);
        puts("PASS: disabled software reset policy rejected without callbacks");
        return 0;
    }
    if (ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
        test_sequences();
        test_reset_echo();
        test_guards();
        test_physical_fallback();
    }
    puts("PASS T08C6C: 64 software reset sequences and fault guards (when enabled)");
    return 0;
}
