/**
 * @file test_recovery_port.c
 * @brief Host model for physical recovery interlocks and boot epochs.
 */
#include "esp8266_recovery_port.h"

#include <assert.h>
#include <stdio.h>

typedef struct {
    esp8266_recovery_port_t b;
    esp8266_port_t uart;
    esp8266_io_status_t idle, control, retire, boot, abort;
    uint32_t faults;
    unsigned int controls, retires, boots, aborts, writes, reads;
    bool inactive, armed, byte_pending, fault_on_boot;
    bool busy_on_boot;
    esp8266_io_status_t rx_status;
} fixture_t;

static esp8266_rx_result_t read_rx(void *context, uint8_t *destination, size_t capacity)
{
    fixture_t *f = context;
    esp8266_rx_result_t r = {.faults = f->faults, .status = f->rx_status};
    if (capacity && f->byte_pending && !f->faults) {
        destination[0] = 'x';
        r.count = 1u;
        f->byte_pending = false;
        ++f->reads;
    }
    return r;
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *source, size_t length)
{
    fixture_t *f = context;
    assert(source && length && !f->inactive);
    ++f->writes;
    return (esp8266_tx_result_t){.accepted = length};
}

static uint32_t now_ms(void *context)
{
    (void)context;
    return UINT32_MAX;
}

static esp8266_io_status_t idle(void *context)
{
    const fixture_t *f = context;
    return f->idle;
}

static bool has_rx_work(void *context)
{
    const fixture_t *f = context;
    return f->byte_pending || f->faults;
}

static esp8266_io_status_t control(void *context, bool inactive)
{
    fixture_t *f = context;
    ++f->controls;
    if (f->control == ESP8266_IO_OK) {
        assert(inactive || f->armed);
        f->inactive = inactive;
        if (inactive) {
            f->armed = false;
        }
    }
    return f->control;
}

static esp8266_io_status_t retire(void *context)
{
    fixture_t *f = context;
    assert(f->inactive);
    ++f->retires;
    if (f->retire == ESP8266_IO_OK) {
        f->faults = 0u;
        f->byte_pending = false;
        f->armed = true;
    }
    return f->retire;
}

static esp8266_io_status_t boot(void *context)
{
    fixture_t *f = context;
    assert(f->armed && !f->inactive);
    ++f->boots;
    if (f->fault_on_boot) {
        f->faults = ESP8266_RX_LOSS;
    }
    if (f->busy_on_boot) {
        f->rx_status = ESP8266_IO_BUSY;
    }
    return f->boot;
}

static esp8266_io_status_t abort_tx(void *context)
{
    fixture_t *f = context;
    ++f->aborts;
    return f->abort;
}

static void setup(fixture_t *f, esp8266_recovery_port_actuator_t actuator)
{
    *f = (fixture_t){0};
    f->uart = (esp8266_port_t){
        .context = f, .required = {read_rx, write_tx, now_ms},
        .optional = {.query_tx_idle = idle, .has_rx_work = has_rx_work},
        .capabilities = ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_RX_NOTIFICATION
    };
    const esp8266_recovery_port_config_t config = {
        .uart = &f->uart, .context = f, .ops = {control, retire, boot, abort_tx},
        .actuator = actuator, .timing = {3u, 4u, 5u, 7u}
    };
    assert(esp8266_recovery_port_init(&f->b, &config));
}

static esp8266_io_status_t set_inactive(fixture_t *f, bool inactive)
{
    const esp8266_port_t *p = &f->b.port;
    switch (f->b.config.actuator) {
    case ESP8266_RECOVERY_PORT_RESET:
        return p->optional.set_reset_asserted(p->context, inactive);
    case ESP8266_RECOVERY_PORT_ENABLE:
        return p->optional.set_enabled(p->context, !inactive);
    default:
        return p->optional.set_powered(p->context, !inactive);
    }
}

static void blocked(fixture_t *f)
{
    const esp8266_port_t *p = &f->b.port;
    uint8_t byte = 0xa5u;
    const unsigned int writes = f->writes, reads = f->reads;
    assert(p->required.write_tx(p->context, &byte, 1u).status == ESP8266_IO_ERROR);
    assert(p->required.read_rx(p->context, &byte, 1u).status == ESP8266_IO_ERROR);
    assert(byte == 0xa5u && f->writes == writes && f->reads == reads);
}

static void test_epoch(esp8266_recovery_port_actuator_t actuator)
{
    fixture_t f;
    setup(&f, actuator);
    const esp8266_port_t *p = &f.b.port;
    assert(p->required.now_ms(p->context) == UINT32_MAX);
    assert(!f.controls && !f.retires && !f.boots);
    assert(!(p->capabilities & (ESP8266_HW_BOOT | ESP8266_HW_SOFTWARE_RESET_EPOCH)));
    for (unsigned int epoch = 0u; epoch < 2u; ++epoch) {
        f.byte_pending = true;
        f.faults = ESP8266_RX_LOSS;
        f.idle = ESP8266_IO_BUSY;
        assert(p->optional.qualify_boot(p->context) == ESP8266_IO_ERROR);
        assert(set_inactive(&f, true) == ESP8266_IO_BUSY);
        f.abort = ESP8266_IO_BUSY;
        assert(p->optional.request_abort(p->context) == ESP8266_IO_BUSY);
        f.abort = ESP8266_IO_OK;
        assert(p->optional.request_abort(p->context) == ESP8266_IO_OK);
        const unsigned int aborts = f.aborts;
        assert(p->optional.request_abort(p->context) == ESP8266_IO_OK && f.aborts == aborts);
        blocked(&f);
        assert(p->optional.query_tx_idle(p->context) == ESP8266_IO_BUSY);
        f.idle = ESP8266_IO_OK;
        f.control = ESP8266_IO_BUSY;
        assert(set_inactive(&f, true) == ESP8266_IO_BUSY);
        f.control = ESP8266_IO_OK;
        assert(set_inactive(&f, true) == ESP8266_IO_OK && f.inactive);
        assert(set_inactive(&f, false) == ESP8266_IO_ERROR);
        f.retire = ESP8266_IO_BUSY;
        assert(p->optional.retire_rx(p->context) == ESP8266_IO_BUSY && f.faults);
        f.retire = ESP8266_IO_OK;
        assert(p->optional.retire_rx(p->context) == ESP8266_IO_OK && !f.faults && !f.byte_pending);
        assert(set_inactive(&f, false) == ESP8266_IO_OK && !f.inactive);
        f.byte_pending = true;
        f.boot = ESP8266_IO_BUSY;
        assert(p->optional.qualify_boot(p->context) == ESP8266_IO_BUSY);
        blocked(&f);
        f.boot = ESP8266_IO_OK;
        assert(p->optional.qualify_boot(p->context) == ESP8266_IO_OK);
        assert(f.b.state == ESP8266_RECOVERY_PORT_ONLINE && f.byte_pending);
        uint8_t byte;
        assert(p->required.read_rx(p->context, &byte, 1u).count == 1u && byte == 'x');
        assert(p->required.write_tx(p->context, &byte, 1u).accepted == 1u);
    }
    assert(f.writes == 2u && f.reads == 2u);
}

static void test_failure(unsigned int kind)
{
    fixture_t f;
    setup(&f, ESP8266_RECOVERY_PORT_RESET);
    const esp8266_port_t *p = &f.b.port;
    if (kind == 0u) {
        f.control = ESP8266_IO_ERROR;
        assert(set_inactive(&f, true) == ESP8266_IO_ERROR);
    } else {
        assert(set_inactive(&f, true) == ESP8266_IO_OK);
        if (kind == 1u) {
            f.retire = ESP8266_IO_ERROR;
            assert(p->optional.retire_rx(p->context) == ESP8266_IO_ERROR);
            assert(set_inactive(&f, false) == ESP8266_IO_ERROR);
        } else {
            assert(p->optional.retire_rx(p->context) == ESP8266_IO_OK);
            if (kind == 2u) {
                f.control = ESP8266_IO_ERROR;
                assert(set_inactive(&f, false) == ESP8266_IO_ERROR);
            } else {
                assert(set_inactive(&f, false) == ESP8266_IO_OK);
                if (kind == 3u) {
                    f.faults = ESP8266_RX_LOSS;
                } else if (kind == 4u) {
                    f.fault_on_boot = true;
                } else {
                    f.boot = ESP8266_IO_ERROR;
                }
                assert(p->optional.qualify_boot(p->context) == ESP8266_IO_ERROR);
                assert(f.boots == (kind == 3u ? 0u : 1u));
            }
        }
    }
    assert(f.b.state == ESP8266_RECOVERY_PORT_FAILED);
    blocked(&f);
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_ERROR);
}

static void test_pending_boot(unsigned int kind)
{
    fixture_t f;
    setup(&f, ESP8266_RECOVERY_PORT_RESET);
    const esp8266_port_t *p = &f.b.port;
    assert(set_inactive(&f, true) == ESP8266_IO_OK);
    assert(p->optional.retire_rx(p->context) == ESP8266_IO_OK);
    assert(set_inactive(&f, false) == ESP8266_IO_OK);
    f.byte_pending = true;
    f.rx_status = ESP8266_IO_BUSY;
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_BUSY && !f.boots);
    f.rx_status = ESP8266_IO_OK;
    f.busy_on_boot = kind != 0u;
    f.idle = kind == 0u ? ESP8266_IO_BUSY : ESP8266_IO_OK;
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_BUSY);
    assert(f.b.state == ESP8266_RECOVERY_PORT_BOOT_PROVEN && f.boots == 1u);
    blocked(&f);
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_BUSY && f.boots == 1u);
    f.rx_status = ESP8266_IO_OK;
    f.idle = ESP8266_IO_OK;
    if (kind == 2u) {
        f.faults = ESP8266_RX_LOSS;
        assert(p->optional.qualify_boot(p->context) == ESP8266_IO_ERROR);
        assert(f.b.state == ESP8266_RECOVERY_PORT_FAILED);
        blocked(&f);
    } else {
        assert(p->optional.qualify_boot(p->context) == ESP8266_IO_OK);
        assert(f.b.state == ESP8266_RECOVERY_PORT_ONLINE);
    }
    assert(f.boots == 1u && f.byte_pending);
}

static void test_pending_recovery(unsigned int kind)
{
    fixture_t f;
    setup(&f, ESP8266_RECOVERY_PORT_RESET);
    const esp8266_port_t *p = &f.b.port;
    assert(set_inactive(&f, true) == ESP8266_IO_OK);
    assert(p->optional.request_abort(p->context) == ESP8266_IO_ERROR && !f.aborts);
    assert(p->optional.retire_rx(p->context) == ESP8266_IO_OK);
    assert(p->optional.request_abort(p->context) == ESP8266_IO_ERROR && !f.aborts);
    assert(set_inactive(&f, false) == ESP8266_IO_OK);
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_OK);
    if (kind == 0u) {
        f.idle = ESP8266_IO_BUSY;
        assert(set_inactive(&f, true) == ESP8266_IO_BUSY);
    } else if (kind == 1u) {
        f.control = ESP8266_IO_BUSY;
        assert(set_inactive(&f, true) == ESP8266_IO_BUSY);
    } else if (kind == 2u) {
        f.abort = ESP8266_IO_BUSY;
        assert(p->optional.request_abort(p->context) == ESP8266_IO_BUSY);
    } else {
        f.idle = ESP8266_IO_ERROR;
        assert(set_inactive(&f, true) == ESP8266_IO_ERROR);
    }
    assert(f.b.state == (kind == 3u ? ESP8266_RECOVERY_PORT_FAILED :
                                     ESP8266_RECOVERY_PORT_QUIESCING));
    blocked(&f);
    assert(set_inactive(&f, false) == ESP8266_IO_ERROR);
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_ERROR);
    f.idle = f.control = f.abort = ESP8266_IO_OK;
    assert(set_inactive(&f, true) == ESP8266_IO_OK);
    assert(p->optional.retire_rx(p->context) == ESP8266_IO_OK);
    assert(set_inactive(&f, false) == ESP8266_IO_OK);
    assert(p->optional.qualify_boot(p->context) == ESP8266_IO_OK && f.boots == 2u);
}

int main(void)
{
    for (unsigned int i = 0u; i < 3u; ++i) {
        test_pending_boot(i);
    }
    for (unsigned int i = 0u; i < 4u; ++i) {
        test_pending_recovery(i);
    }
    test_epoch(ESP8266_RECOVERY_PORT_RESET);
    test_epoch(ESP8266_RECOVERY_PORT_ENABLE);
    test_epoch(ESP8266_RECOVERY_PORT_POWER);
    for (unsigned int i = 0u; i < 6u; ++i) {
        test_failure(i);
    }
    fixture_t f;
    setup(&f, ESP8266_RECOVERY_PORT_RESET);
    esp8266_recovery_port_config_t bad = f.b.config;
    bad.timing.reset_hold_ms = 0u;
    assert(!esp8266_recovery_port_init(&f.b, &bad));
    assert(f.b.config.timing.reset_hold_ms == 3u);
    bad = f.b.config;
    bad.ops.request_abort = NULL;
    assert(esp8266_recovery_port_init(&f.b, &bad));
    assert(!(f.b.port.capabilities & ESP8266_HW_ABORT) && !f.b.port.optional.request_abort);
    puts("recovery port: PASS");
    return 0;
}
