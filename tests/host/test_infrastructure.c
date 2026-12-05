#include <assert.h>
#include <stdio.h>
#include "esp8266.h"
#include "esp8266_time.h"
#include "mock_port.h"

static esp8266_config_t config(uint8_t *line, uint8_t *cmd)
{
    return (esp8266_config_t){ .uart = {115200u, 8u, ESP8266_STOP_1, ESP8266_PARITY_NONE, 0u},
        .command_timeout_ms = 1000u, .features = ESP8266_SW_COMPILED,
        .line_buffer = line, .line_capacity = 32u, .command_buffer = cmd, .command_capacity = 32u };
}
static void test_caps(void)
{
    mock_t m = {0}; uint8_t line[32], cmd[32];
    const esp8266_config_t c = config(line, cmd);
    esp8266_t d = {0};
    for (uint32_t h = 0u; h <= ESP8266_HW_ALL; ++h) {
        esp8266_port_t p = mock_port(&m); p.capabilities = h;
        assert(esp8266_init(&d, &c, &p) == ESP8266_OK);
        assert(d.snapshot.hardware_capabilities == h && d.snapshot.firmware_capabilities == 0u);
        assert(esp8266_deinit(&d) == ESP8266_OK);
    }
    esp8266_port_t p = mock_port(&m);
    p.capabilities = ESP8266_HW_ALL;
#define MISSING(field) do { esp8266_port_t q = p; q.field = NULL; \
    assert(esp8266_init(&d, &c, &q) == ESP8266_INVALID_CONFIGURATION); } while (0)
    MISSING(required.read_rx); MISSING(required.write_tx); MISSING(required.now_ms);
    MISSING(optional.set_enabled); MISSING(optional.set_reset_asserted); MISSING(optional.set_powered);
    MISSING(optional.set_bootloader); MISSING(optional.configure_uart); MISSING(optional.request_abort);
    MISSING(optional.query_tx_idle); MISSING(optional.has_rx_work);
#undef MISSING
    p.capabilities = UINT32_C(0x80000000);
    assert(esp8266_init(&d, &c, &p) == ESP8266_INVALID_CONFIGURATION);
    p.capabilities = 0u; p.optional = (esp8266_optional_ops_t){0};
    assert(esp8266_init(&d, &c, &p) == ESP8266_OK);
    assert(esp8266_init(&d, &c, &p) == ESP8266_INVALID_STATE);
    assert(esp8266_deinit(&d) == ESP8266_OK && m.calls == 0u);
}
static void test_config(void)
{
    mock_t m = {0}; uint8_t line[32], cmd[32]; esp8266_t d = {0};
    const esp8266_port_t p = mock_port(&m); const esp8266_config_t c = config(line, cmd);
#define BAD(field, value) do { esp8266_config_t q = c; q.field = (value); \
    assert(esp8266_init(&d, &q, &p) == ESP8266_INVALID_CONFIGURATION); } while (0)
    BAD(uart.baud_rate, 0u); BAD(uart.data_bits, 6u); BAD(uart.stop_bits, (esp8266_stop_t)99);
    BAD(uart.parity, (esp8266_parity_t)99); BAD(uart.flow, ESP8266_FLOW_CTS);
    BAD(uart.flow, 4u); BAD(profile, (esp8266_profile_selection_t)99);
    BAD(features, UINT32_C(0x80000000)); BAD(command_timeout_ms, 0u);
    BAD(command_timeout_ms, UINT32_C(0x80000000)); BAD(line_buffer, NULL);
    BAD(line_capacity, 0u); BAD(command_buffer, NULL); BAD(command_capacity, 3u);
    BAD(command_buffer, line);
#if !ESP8266_ENABLE_DIAGNOSTICS
    BAD(features, ESP8266_SW_DIAGNOSTICS);
#endif
#undef BAD
    assert(esp8266_init(NULL, &c, &p) == ESP8266_INVALID_ARGUMENT);
    assert(esp8266_init(&d, NULL, &p) == ESP8266_INVALID_ARGUMENT);
    assert(esp8266_init(&d, &c, NULL) == ESP8266_INVALID_ARGUMENT);
    assert(d.snapshot.state == ESP8266_UNINITIALIZED && m.calls == 0u);
}
static void test_process(void)
{
    mock_t a = {0}, b = {0}; uint8_t line[2][32], cmd[2][32];
    esp8266_port_t p = mock_port(&a), q = mock_port(&b);
    esp8266_config_t c = config(line[0], cmd[0]), e = config(line[1], cmd[1]);
    esp8266_t x = {0}, y = {0}; esp8266_work_t w; esp8266_snapshot_t s;
    const esp8266_budget_t budget = {0u, 0u, 1u, 0u}, zero = {0};
    assert(esp8266_init(&x, &c, &p) == ESP8266_OK && esp8266_init(&y, &e, &q) == ESP8266_OK);
    c.command_timeout_ms = 1u; assert(x.config.command_timeout_ms == 1000u);
    assert(esp8266_process(&x, &zero, &w) == ESP8266_INVALID_ARGUMENT && a.calls == 0u);
    assert(esp8266_process(&x, &budget, &w) == ESP8266_OK && a.calls == 1u);
    assert(w.rx_bytes == 0u && w.tx_bytes == 0u && w.transitions == 0u && w.events == 0u);
    a.rx.faults = ESP8266_RX_OVERRUN;
    assert(esp8266_process(&x, &budget, &w) == ESP8266_BUFFER_OVERFLOW && w.transitions == 1u);
    assert(esp8266_get_state(&x, &s) == ESP8266_OK && s.state == ESP8266_STATE_FAULT);
    assert(s.uart_faults == ESP8266_RX_OVERRUN && s.last_error == ESP8266_BUFFER_OVERFLOW);
#if ESP8266_ENABLE_DIAGNOSTICS
    assert(s.uart_fault_count == 1u);
#endif
    assert(esp8266_process(&x, &budget, &w) == ESP8266_FAULT && a.calls == 2u);
    assert(esp8266_process(&y, &budget, &w) == ESP8266_OK && b.calls == 1u);
    b.rx.count = 1u; assert(esp8266_process(&y, &budget, &w) == ESP8266_UART_ERROR);
    assert(esp8266_deinit(&x) == ESP8266_OK && esp8266_deinit(&y) == ESP8266_OK);
}
static void test_time(void)
{
    assert(!esp8266_interval_valid(0u) && !esp8266_interval_valid(UINT32_C(0x80000000)));
    assert(esp8266_interval_valid(1u) && esp8266_interval_valid(ESP8266_INTERVAL_MAX));
    const uint32_t d = esp8266_deadline(UINT32_MAX - 2u, 5u);
    assert(d == 2u && !esp8266_deadline_reached(UINT32_MAX, d));
    assert(!esp8266_deadline_reached(1u, d) && esp8266_deadline_reached(2u, d));
    assert(esp8266_deadline_reached(3u, d));
    assert(!esp8266_deadline_reached(0u, ESP8266_INTERVAL_MAX));
    assert(esp8266_deadline_reached(ESP8266_INTERVAL_MAX, 0u));
}
int main(void)
{
    test_caps(); test_config(); test_process(); test_time();
    printf("ESP-01 infrastructure passed; 512 capability masks; diagnostics=%d; sizeof(handle)=%zu\n",
           ESP8266_ENABLE_DIAGNOSTICS, sizeof(esp8266_t));
    return 0;
}
