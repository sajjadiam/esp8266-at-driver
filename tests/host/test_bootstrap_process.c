/** @file test_bootstrap_process.c
 * @brief T08C6A public bootstrap executor tests.
 */
#include "esp8266_recovery.h"
#if ESP8266_ENABLE_TCP_SERVER
#include "esp8266_server_executor.h"
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>

typedef struct {
    esp8266_handle_t h;
    esp8266_port_t port;
    uint8_t line[128];
    uint8_t identity[256];
    uint8_t chunk[64];
    uint8_t rx[512];
    uint8_t wire[12];
    const char *echo_reply; /* Optional ATE0 terminal; NULL means no response. */
    uint8_t echo_wire[6];
    size_t read_offset;
    size_t read_length;
    size_t written;
    esp8266_time_t now;
    uint32_t rx_delay;
    uint32_t tx_delay;
    uint32_t faults;
    unsigned int rx_calls;
    unsigned int tx_calls;
    unsigned int clock_calls;
    esp8266_io_status_t rx_status;
    esp8266_io_status_t tx_status;
    bool echo;
    bool respond;
    bool tail;
    bool invalid_tx;
    bool public_command;
#if ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
    const char *net_wire, *net_reply;
#endif
#if ESP8266_ENABLE_NETWORK
#if ESP8266_ENABLE_SERVER_SHARED_RX
    esp8266_connection_t links[5];
#else
    esp8266_connection_t links[2];
#endif
#if ESP8266_ENABLE_UDP
    uint8_t udp_rx[2][16];
    esp8266_datagram_t udp_descriptors[2][3];
    esp8266_rx_config_t udp_initial_rx[2];
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    uint8_t udp_tx[8];
#endif
#endif
#if ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    uint8_t socket_rx[2][16];
    esp8266_rx_config_t initial_rx[2];
#endif
#endif
    bool inactive;
    bool retired;
    bool qualified;
    unsigned int physical_calls;
    unsigned int idle_calls;
    unsigned int abort_calls;
    esp8266_io_status_t idle_status;
    esp8266_io_status_t abort_status;
    uint32_t idle_delay;
    uint32_t abort_delay;
    esp8266_io_status_t boot_status;
    uint32_t boot_delay;
    esp8266_recovery_method_t method;
    esp8266_profile_t profile;
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES && (ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI)
    esp8266_compact_rule_t compact[(size_t)ESP8266_CMD_COUNT * ESP8266_AT_TYPE_COUNT];
#endif
    const esp8266_profile_t *registry[1];
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_t events[8];
#endif
} fixture_t;

static const char *const stems[] = {
    [ESP8266_CMD_AT] = "AT", [ESP8266_CMD_GMR] = "AT+GMR",
    [ESP8266_CMD_ATE] = "ATE"
#if ESP8266_ENABLE_WIFI
    , [ESP8266_CMD_SYSSTORE] = "AT+SYSSTORE",
    [ESP8266_CMD_CWMODE] = "AT+CWMODE",
    [ESP8266_CMD_CWJAP] = "AT+CWJAP",
    [ESP8266_CMD_CWQAP] = "AT+CWQAP",
    [ESP8266_CMD_CWDHCP] = "AT+CWDHCP",
    [ESP8266_CMD_CIPSTA] = "AT+CIPSTA",
    [ESP8266_CMD_CWLAPOPT] = "AT+CWLAPOPT",
    [ESP8266_CMD_CWLAP] = "AT+CWLAP",
    [ESP8266_CMD_CWSAP] = "AT+CWSAP",
    [ESP8266_CMD_CWLIF] = "AT+CWLIF",
    [ESP8266_CMD_CIPAP] = "AT+CIPAP",
    [ESP8266_CMD_CIPSTAMAC] = "AT+CIPSTAMAC",
    [ESP8266_CMD_CIPAPMAC] = "AT+CIPAPMAC",
    [ESP8266_CMD_CWDHCPS] = "AT+CWDHCPS",
    [ESP8266_CMD_CWHOSTNAME] = "AT+CWHOSTNAME",
    [ESP8266_CMD_CIPDNS] = "AT+CIPDNS"
#endif
#if ESP8266_ENABLE_NETWORK
    , [ESP8266_CMD_CIPMUX] = "AT+CIPMUX",
    [ESP8266_CMD_CIPRECVMODE] = "AT+CIPRECVMODE",
    [ESP8266_CMD_CIPSTATE] = "AT+CIPSTATE",
    [ESP8266_CMD_CIPDINFO] = "AT+CIPDINFO",
    [ESP8266_CMD_CIPSTART] = "AT+CIPSTART",
    [ESP8266_CMD_CIPCLOSE] = "AT+CIPCLOSE",
    [ESP8266_CMD_CIPRECVDATA] = "AT+CIPRECVDATA",
    [ESP8266_CMD_CIPSEND] = "AT+CIPSEND"
#if ESP8266_ENABLE_TCP_SERVER
    , [ESP8266_CMD_CIPSERVER] = "AT+CIPSERVER",
    [ESP8266_CMD_CIPSERVERMAXCONN] = "AT+CIPSERVERMAXCONN",
    [ESP8266_CMD_CIPSTO] = "AT+CIPSTO"
#endif
#endif
};
static const uint8_t command[] = "AT\r\nAT+GMR\r\n";
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
static const esp8266_command_rule_t rules[ESP8266_CMD_COUNT][ESP8266_AT_TYPE_COUNT] = {
    [ESP8266_CMD_AT][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT}
#if ESP8266_ENABLE_WIFI
    , [ESP8266_CMD_SYSSTORE][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_PERSISTENT},
    [ESP8266_CMD_CWMODE][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CWJAP][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CWQAP][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CWDHCP][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CWDHCP][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPSTA][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CWLAPOPT][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA, .effects = ESP8266_AT_EFFECT_PARSER},
    [ESP8266_CMD_CWLAP][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA},
    [ESP8266_CMD_CWLIF][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_AP},
    [ESP8266_CMD_CWSAP][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_AP,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPAP][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_AP},
    [ESP8266_CMD_CIPSTA][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA},
    [ESP8266_CMD_CIPSTAMAC][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA},
    [ESP8266_CMD_CIPAPMAC][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_AP},
    [ESP8266_CMD_CWDHCPS][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CWDHCPS][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_AP,
        .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CWHOSTNAME][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA, .effects = ESP8266_AT_EFFECT_WIFI},
    [ESP8266_CMD_CWHOSTNAME][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA},
    [ESP8266_CMD_CIPDNS][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPDNS][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_WIFI_STA}
#endif
#if ESP8266_ENABLE_NETWORK
    , [ESP8266_CMD_CIPMUX][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CIPRECVMODE][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CIPSTATE][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CIPMUX][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_PARSER | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPRECVMODE][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_PARSER | ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPDINFO][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_PARSER},
    [ESP8266_CMD_CIPSTART][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPCLOSE][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPRECVDATA][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_PASSIVE_RX_TCP, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPCLOSE][ESP8266_AT_EXECUTE] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPSEND][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE,
        .effects = ESP8266_AT_EFFECT_NETWORK, .completion = ESP8266_COMPLETION_PROMPT_SEND}
#if ESP8266_ENABLE_TCP_SERVER
    , [ESP8266_CMD_CIPSERVER][ESP8266_AT_QUERY] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT},
    [ESP8266_CMD_CIPSERVER][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPSERVERMAXCONN][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK},
    [ESP8266_CMD_CIPSTO][ESP8266_AT_SET] = {.supported = true,
        .required_capabilities = ESP8266_FW_BASE_AT, .effects = ESP8266_AT_EFFECT_NETWORK}
#endif
#endif
};
#endif
static const char identity[] =
    "AT version:2.3.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.2.0(ESP8266_1MB)\r\n";

static void enqueue(fixture_t *f, const uint8_t *bytes, size_t count)
{
    assert(count <= sizeof(f->rx) - f->read_length);
    memcpy(f->rx + f->read_length, bytes, count);
    f->read_length += count;
}

static void enqueue_text(fixture_t *f, const char *text)
{
    enqueue(f, (const uint8_t *)text, strlen(text));
}

static uint32_t clock_now(void *context)
{
    fixture_t *f = context;
    ++f->clock_calls;
    return f->now;
}

static esp8266_rx_result_t read_rx(void *context, uint8_t *data, size_t capacity)
{
    fixture_t *f = context;
    ++f->rx_calls;
    f->now += f->rx_delay;
    if (f->rx_status == ESP8266_IO_BUSY) {
        return (esp8266_rx_result_t){.status = ESP8266_IO_BUSY};
    }
    const size_t available = f->read_length - f->read_offset;
    const size_t count = capacity < available ? capacity : available;
    if (count) {
        memcpy(data, f->rx + f->read_offset, count);
        f->read_offset += count;
    }
    return (esp8266_rx_result_t){count, f->faults, f->rx_status};
}

static esp8266_tx_result_t write_tx(void *context, const uint8_t *data, size_t length)
{
    fixture_t *f = context;
    ++f->tx_calls;
    f->now += f->tx_delay;
    if (f->invalid_tx) {
        return (esp8266_tx_result_t){length + 1u, ESP8266_IO_OK};
    }
    if (f->tx_status == ESP8266_IO_BUSY) {
        return (esp8266_tx_result_t){0u, ESP8266_IO_BUSY};
    }
#if ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
    if (f->net_wire) {
        const size_t total = strlen(f->net_wire);
        assert(length <= total - f->written);
        assert(memcmp(data, f->net_wire + f->written, length) == 0);
        f->written += length;
        if (f->written == total) {
            enqueue_text(f, f->net_reply);
        }
        return (esp8266_tx_result_t){length, f->tx_status};
    }
#endif
    if (f->h.config.disable_command_echo && f->written >= sizeof(f->wire)) {
        const size_t offset = f->written - sizeof(f->wire);
        assert(offset < sizeof(f->echo_wire));
        assert(length <= sizeof(f->echo_wire) - offset);
        assert(!memcmp(data, &"ATE0\r\n"[offset], length));
        assert(f->h.recovery.gmr.phase == ESP8266_GMR_DONE);
        assert(!f->h.synchronized);
        memcpy(f->echo_wire + offset, data, length);
        f->written += length;
        if (f->echo) {
            enqueue(f, data, length);
        }
        if (offset + length == sizeof(f->echo_wire) && f->echo_reply) {
            enqueue_text(f, f->echo_reply);
        }
        return (esp8266_tx_result_t){length, f->tx_status};
    }
    assert(length <= sizeof(f->wire) - f->written);
    assert(memcmp(data, command + f->written, length) == 0);
    memcpy(f->wire + f->written, data, length);
    f->written += length;
    if (f->echo) {
        enqueue(f, data, length);
    }
    if (f->written == 4u && f->respond) {
        enqueue_text(f, "\r\nOK\r\n");
    }
    if (!f->public_command && f->written == sizeof(f->wire) && f->respond) {
        enqueue_text(f, identity);
        enqueue_text(f, "\r\nOK\r\n");
        if (f->tail) {
            enqueue_text(f, "Z");
        }
    }
    return (esp8266_tx_result_t){length, f->tx_status};
}


static esp8266_io_status_t idle(void *context)
{
    fixture_t *f = context;
    ++f->idle_calls;
    f->now += f->idle_delay;
    return f->idle_status;
}

static esp8266_io_status_t request_abort(void *context)
{
    fixture_t *f = context;
    ++f->abort_calls;
    f->now += f->abort_delay;
    assert(f->h.tx_quiescence_required && !f->inactive);
    return f->abort_status;
}

static esp8266_io_status_t control(void *context, bool value)
{
    fixture_t *f = context;
    ++f->physical_calls;
    assert(!f->h.tx_quiescence_required);
    const esp8266_recovery_method_t method = f->h.config.recovery.methods[f->h.recovery.method_index];
    const bool inactive = method == ESP8266_RECOVERY_RESET ? value : !value;
    assert(inactive != f->inactive);
    if (!inactive) {
        assert(f->retired);
    }
    f->inactive = inactive;
    if (inactive) {
        f->retired = false;
        f->qualified = false;
    }
    return ESP8266_IO_OK;
}

static esp8266_io_status_t retire(void *context)
{
    fixture_t *f = context;
    ++f->physical_calls;
    assert(f->inactive);
    f->retired = true;
    return ESP8266_IO_OK;
}

static esp8266_io_status_t boot(void *context)
{
    fixture_t *f = context;
    ++f->physical_calls;
    assert(!f->inactive && f->retired);
    f->now += f->boot_delay;
    f->qualified = f->boot_status == ESP8266_IO_OK;
    return f->boot_status;
}

static void setup_policy(fixture_t *f, unsigned int owner, esp8266_recovery_method_t method,
                         esp8266_time_t now, bool events,
                         const esp8266_recovery_method_t *methods, size_t count,
                         uint8_t attempts, uint32_t backoff)
{
#if ESP8266_ENABLE_SERVER_SHARED_RX && !ESP8266_ENABLE_TCP_CLIENT
    const bool shared = owner == 10u;
    if (shared) {
        owner = 9u;
    }
#endif
    *f = (fixture_t){0};
    f->now = now;
    f->method = method;
    f->respond = true;
    f->port = (esp8266_port_t){
        .context = f, .required = {read_rx, write_tx, clock_now},
        .optional = {.set_reset_asserted = control, .set_enabled = control,
            .set_powered = control, .retire_rx = retire, .query_tx_idle = idle,
            .qualify_boot = boot, .request_abort = request_abort},
        .capabilities = ESP8266_HW_RESET | ESP8266_HW_ENABLE | ESP8266_HW_POWER |
            ESP8266_HW_RX_RETIREMENT | ESP8266_HW_TX_QUIESCENCE | ESP8266_HW_BOOT_QUALIFICATION |
            ESP8266_HW_ABORT,
        .timing = {2u, 3u, 4u, 5u}
    };
    const uint32_t base = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY | ESP8266_FW_NORMAL_MODE;
    f->profile = (esp8266_profile_t){
        .limits = {.max_command_length = 256u}, .version = {2u, 2u, 0u, 0u},
        .identity = {(const uint8_t *)identity, sizeof(identity) - 1u},
        .capabilities = {base, base}, .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    f->registry[0] = &f->profile;
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
    if (owner == 4u || owner == 5u || owner == 6u || owner == 7u || owner == 8u || owner == 9u) {
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
        size_t count = 0u;
        for (size_t i = 0u; i < (size_t)ESP8266_CMD_COUNT; ++i) {
            for (size_t j = 0u; j < (size_t)ESP8266_AT_TYPE_COUNT; ++j) {
                if (rules[i][j].supported) {
                    f->compact[count++] = (esp8266_compact_rule_t){(uint16_t)i, (uint8_t)j, rules[i][j]};
                }
            }
        }
        f->profile.compact_rules = f->compact;
        f->profile.compact_rule_count = count;
#else
        f->profile.rules = rules;
        f->profile.rule_count = ESP8266_CMD_COUNT;
#endif
    }
#if ESP8266_ENABLE_WIFI
    if (owner == 8u) {
        const uint32_t optional = ESP8266_FW_PERSISTENCE | ESP8266_FW_WIFI_STA |
            ESP8266_FW_WIFI_SCAN | ESP8266_FW_WIFI_AP | ESP8266_FW_WIFI_STA_AP | ESP8266_FW_DNS;
        f->profile.capabilities.known |= optional;
        f->profile.capabilities.supported |= optional;
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if (owner == 5u || owner == 6u || owner == 9u) {
        const uint32_t optional = ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX |
            ESP8266_FW_PASSIVE_RX_TCP | ESP8266_FW_TCP_CLIENT
#if ESP8266_ENABLE_TCP_SERVER
            | ESP8266_FW_TCP_SERVER
#endif
            ;
        f->profile.capabilities.known |= optional;
        f->profile.capabilities.supported |= optional;
        f->profile.limits.max_connections = 2u;
        f->profile.limits.max_frame_length = 32u;
        f->profile.limits.max_receive_length = 6u;
        if (owner == 9u) {
            f->profile.limits.max_send_length = 8u;
        }
    }
#if ESP8266_ENABLE_UDP
    if (owner == 7u) {
        const uint32_t optional = ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX |
            ESP8266_FW_UDP | ESP8266_FW_UDP_DATAGRAM;
        f->profile.capabilities.known |= optional;
        f->profile.capabilities.supported |= optional;
        f->profile.limits.max_connections = 2u;
        f->profile.limits.max_frame_length = 32u;
        f->profile.limits.max_send_length = 8u;
    }
#endif
#endif
#endif
    esp8266_config_t config = {
        .uart = {.baud_rate = 115200u, .data_bits = 8u},
        .workspace = {.line = {f->line, sizeof(f->line)},
            .command = {f->identity, sizeof(f->identity)},
            .rx_chunk = {f->chunk, sizeof(f->chunk)}},
        .timeouts = {.tx_ms = 1000u, .command_ms = 1000u, .overall_ms = 2000u,
            .frame_ms = 1000u, .boot_ms = 1000u, .recovery_ms = 2000u,
            .prompt_ms = 1000u, .send_result_ms = 1000u},
        .command_table = {stems, sizeof(stems) / sizeof(stems[0])},
        .attach_mode = owner == 1u ? ESP8266_ATTACH_CONTROLLED_RESET : ESP8266_ATTACH_CLEAN_SESSION,
        .profile_registry = {f->registry, 1u},
        .recovery = {.methods = methods ? methods : &f->method,
            .method_count = methods ? count : 1u, .max_attempts = attempts, .backoff_ms = backoff}
    };
#if ESP8266_ENABLE_WIFI
    if (owner == 8u) {
        config.features |= ESP8266_FEATURE_WIFI;
#if ESP8266_ENABLE_WIFI_STA
        config.features |= ESP8266_FEATURE_WIFI_STA;
#if ESP8266_ENABLE_DNS
        config.features |= ESP8266_FEATURE_DNS;
#endif
#endif
#if ESP8266_ENABLE_WIFI_SCAN
        config.features |= ESP8266_FEATURE_WIFI_SCAN;
#endif
#if ESP8266_ENABLE_WIFI_AP
        config.features |= ESP8266_FEATURE_WIFI_AP;
#endif
    }
#endif
#if ESP8266_ENABLE_CUSTOM_AT
    if (owner == 4u || owner == 5u) {
        config.features |= ESP8266_FEATURE_CUSTOM_AT;
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if (owner == 5u || owner == 6u || owner == 9u) {
#if ESP8266_ENABLE_TCP
        config.features |= ESP8266_FEATURE_TCP;
#elif ESP8266_ENABLE_TLS
        config.features |= ESP8266_FEATURE_TLS;
#else
        config.features |= ESP8266_FEATURE_UDP;
#endif
        config.network.connections = (esp8266_connection_storage_t){f->links, 2u};
        config.network.max_rx_chunk_size = 8u;
        config.network.max_tx_chunk_size = 8u;
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX
        config.features |= ESP8266_FEATURE_PASSIVE_RX;
#endif
#if ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
#if ESP8266_ENABLE_RX_RING_BUFFER
        config.features |= ESP8266_FEATURE_RX_RING;
        const esp8266_rx_storage_mode_t storage = ESP8266_RX_STORAGE_RING;
#else
        config.features |= ESP8266_FEATURE_RX_LINEAR;
        const esp8266_rx_storage_mode_t storage = ESP8266_RX_STORAGE_LINEAR;
#endif
        for (size_t i = 0u; i < 2u; ++i) {
            f->initial_rx[i] = (esp8266_rx_config_t){
                .mode = storage, .buffer = {f->socket_rx[i], sizeof(f->socket_rx[i])}
            };
        }
        config.network.initial_rx = f->initial_rx;
        config.network.initial_rx_count = 2u;
#if ESP8266_ENABLE_TCP_SERVER
        if (owner == 9u) {
            config.features |= ESP8266_FEATURE_TCP_SERVER;
        }
#endif
#endif
    }
#if ESP8266_ENABLE_UDP
    if (owner == 7u) {
        config.features |= ESP8266_FEATURE_UDP;
        config.network.connections = (esp8266_connection_storage_t){f->links, 2u};
        config.network.max_rx_chunk_size = 8u;
        config.network.max_tx_chunk_size = 8u;
        for (size_t i = 0u; i < 2u; ++i) {
            f->udp_initial_rx[i] = (esp8266_rx_config_t){
                .mode = ESP8266_RX_STORAGE_DATAGRAM,
                .datagrams = {{f->udp_rx[i], sizeof(f->udp_rx[i])}, f->udp_descriptors[i], 3u}
            };
        }
        config.network.initial_rx = f->udp_initial_rx;
        config.network.initial_rx_count = 2u;
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
        config.workspace.tx_chunk = (esp8266_buffer_t){f->udp_tx, sizeof(f->udp_tx)};
#if ESP8266_ENABLE_TX_COPY
        config.features |= ESP8266_FEATURE_TX_COPY;
#endif
#if ESP8266_ENABLE_TX_STREAM
        config.features |= ESP8266_FEATURE_TX_STREAM;
#endif
#endif
    }
#endif
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (owner == 3u) {
        config.features |= ESP8266_FEATURE_AUTO_RECOVERY;
        config.recovery.automatic = true;
    }
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    if (events) {
        config.features |= ESP8266_FEATURE_EVENT_QUEUE;
        config.event_storage = (esp8266_event_storage_t){f->events, 8u};
    }
#else
    (void)events;
#endif
#if ESP8266_ENABLE_SERVER_SHARED_RX && !ESP8266_ENABLE_TCP_CLIENT
    if (shared) {
        config.network.connections.capacity = 5u;
        config.network.initial_rx_count = 1u;
        config.features &= ~ESP8266_FEATURE_PASSIVE_RX;
        f->profile.limits.max_connections = 5u;
    }
#endif
    assert(esp8266_init(&f->h, &config, &f->port) == ESP8266_OK);
    if (owner == 2u) {
        /* Synthetic historical generation and actual containment/recovery admission. */
        f->h.session_id = 9u;
        f->h.tx_quiescence_required = true;
        const esp8266_fault_observation_t observation = {
            ESP8266_RX_OVERRUN, ESP8266_ERROR_DATA_LOSS, ESP8266_ERROR_SOURCE_UART
        };
        assert(esp8266_fault_latch(&f->h, &observation, now) == ESP8266_OK);
        assert(esp8266_recover(&f->h) == ESP8266_PENDING);
    } else {
        assert(esp8266_start(&f->h) == ESP8266_PENDING);
    }
}

static void setup(fixture_t *f, unsigned int owner, esp8266_recovery_method_t method,
                  esp8266_time_t now, bool events)
{
    setup_policy(f, owner, method, now, events, NULL, 0u, 1u, 0u);
}

static esp8266_status_t step(fixture_t *f, size_t rx, size_t tx, size_t events)
{
    const esp8266_budget_t budget = {rx, tx, 1u, events};
    esp8266_work_t work = {0};
    const size_t written = f->written;
    const unsigned int reads = f->rx_calls;
    const unsigned int writes = f->tx_calls;
    const unsigned int physical = f->physical_calls + f->idle_calls + f->abort_calls;
    const unsigned int controls = f->physical_calls, aborts = f->abort_calls;
    const esp8266_state_t before = f->h.state;
    const esp8266_status_t status = esp8266_process(&f->h, &budget, &work);
    assert(work.rx_bytes <= rx && work.tx_bytes <= tx && work.events <= events);
    assert(work.transitions == 1u && work.tx_bytes == f->written - written);
    assert(f->rx_calls - reads <= 1u && f->tx_calls - writes <= 1u);
    assert(f->physical_calls + f->idle_calls + f->abort_calls - physical <= 1u);
    if (f->physical_calls + f->idle_calls + f->abort_calls != physical) {
        assert(f->tx_calls == writes);
        if (before == ESP8266_STATE_READY) {
            /* READY retirement follows a successful positive-capacity empty RX read. */
            assert(f->physical_calls == controls && f->abort_calls == aborts);
            assert(rx && f->rx_calls == reads + 1u && work.rx_bytes == 0u);
        } else {
            assert(f->rx_calls == reads);
        }
    }
    ++f->now;
    return status;
}

static void test_sequences(void)
{
    const esp8266_recovery_method_t methods[] = {
        ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_POWER_CYCLE
    };
    unsigned int cases = 0u;
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (size_t method = 0u; method < (ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u); ++method) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                for (unsigned int echo = 0u; echo < 2u; ++echo) {
                    fixture_t f;
                    setup(&f, owner, methods[method], wrap ? UINT32_MAX - 4u : 7u, true);
                    f.echo = echo != 0u;
                    const esp8266_session_id_t old = f.h.session_id;
                    for (unsigned int i = 0u; i < 600u; ++i) {
                        const esp8266_status_t status = step(&f, 3u, 2u, echo);
                        assert(status == ESP8266_OK || status == ESP8266_PENDING);
                        if (owner && f.written) {
                            assert(f.qualified && f.retired && !f.inactive);
                        }
                        if (status == ESP8266_OK) {
                            break;
                        }
                        assert(f.h.session_id == old && !f.h.synchronized);
                    }
                    assert(f.h.state == ESP8266_STATE_READY && f.h.synchronized);
                    assert(f.h.session_id == old + 1u && f.written == sizeof(f.wire));
                    assert(memcmp(f.wire, command, sizeof(f.wire)) == 0);
                    assert(f.h.profile == &f.profile && !f.h.fault.latched);
                    assert(f.idle_calls == (owner == 2u ? 1u : 0u));
#if ESP8266_ENABLE_EVENT_QUEUE
                    assert(f.h.event_loss == (echo == 0u));
#endif
                    ++cases;
                }
            }
        }
    }
    printf("PASS: %u public bootstrap executor sequences\n", cases);
}

/* Exercise the public bootstrap executor with the optional echo policy.
 * All existing sequences retain their original default-off wire contract. */
static void test_bootstrap_echo_policy(void)
{
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (size_t rx = 1u; rx <= 8u; rx *= 2u) {
            for (size_t tx = 1u; tx <= 8u; tx *= 2u) {
                for (unsigned int echo = 0u; echo < 2u; ++echo) {
                    fixture_t f;
                    setup(&f, owner, ESP8266_RECOVERY_RESET, UINT32_MAX - 4u, false);
                    f.h.config.disable_command_echo = true;
                    f.echo = echo != 0u;
                    f.echo_reply = "\r\nOK\r\n";
                    const esp8266_session_id_t old = f.h.session_id;
                    for (size_t n = 0u; n < 800u; ++n) {
                        assert(esp8266_has_pending(&f.h));
                        const esp8266_status_t status = step(&f, rx, tx, 0u);
                        assert(status == ESP8266_PENDING || status == ESP8266_OK);
                        if (f.h.state == ESP8266_STATE_READY) {
                            break;
                        }
                        assert(!f.h.synchronized && f.h.session_id == old);
                        if (f.h.recovery.echo_probe_phase == ESP8266_AT_PROBE_TX ||
                            f.h.recovery.echo_probe_phase == ESP8266_AT_PROBE_WAIT) {
                            esp8266_time_t deadline;
                            assert(esp8266_next_deadline(&f.h, &deadline) == ESP8266_OK);
                            const uint32_t phase_left =
                                f.h.recovery.physical_deadline_ms - f.now;
                            assert((uint32_t)(deadline - f.now) <= phase_left);
                        }
                    }
                    assert(f.h.state == ESP8266_STATE_READY && f.h.synchronized);
                    assert(f.h.session_id == old + 1u && f.h.profile == &f.profile);
                    assert(f.written == sizeof(f.wire) + sizeof(f.echo_wire));
                    assert(!memcmp(f.wire, command, sizeof(f.wire)));
                    assert(!memcmp(f.echo_wire, "ATE0\r\n", sizeof(f.echo_wire)));
                    assert(f.read_offset == f.read_length && !f.h.fault.latched);
                }
            }
        }
    }

    /* Failure must not publish the candidate or start a public transaction. */
    for (unsigned int mode = 0u; mode < 7u; ++mode) {
        fixture_t f;
        setup(&f, 0u, ESP8266_RECOVERY_RESET, 7u, false);
        f.h.config.disable_command_echo = true;
        f.echo_reply = mode == 0u ? "\r\nERROR\r\n" :
            mode == 1u ? NULL : mode == 2u ? "ATE0\r\nATE0\r\nOK\r\n" :
            mode == 3u ? "OK\r\nready\r\n" : "\r\nOK\r\n";
        for (size_t n = 0u; n < 400u &&
                f.h.recovery.echo_probe_phase != ESP8266_AT_PROBE_TX; ++n) {
            assert(step(&f, 8u, 1u, 0u) == ESP8266_PENDING);
        }
        assert(f.h.recovery.echo_probe_phase == ESP8266_AT_PROBE_TX);
        assert(f.written == sizeof(f.wire));
        if (mode == 4u || mode == 5u) {
            assert(step(&f, 8u, 1u, 0u) == ESP8266_PENDING);
            enqueue_text(&f, mode == 4u ? "X" : "AT");
        } else if (mode == 6u) {
            f.faults = ESP8266_RX_OVERRUN;
        }
        esp8266_status_t status = ESP8266_PENDING;
        for (size_t n = 0u; n < 400u && f.h.state != ESP8266_STATE_FAULT; ++n) {
            if (mode == 1u && f.h.recovery.echo_probe_phase == ESP8266_AT_PROBE_WAIT) {
                f.now = f.h.recovery.physical_deadline_ms;
            }
            status = step(&f, 8u, 1u, 0u);
        }
        const esp8266_status_t expected = mode == 1u ? ESP8266_ERROR_TIMEOUT :
            mode == 6u ? ESP8266_ERROR_DATA_LOSS : ESP8266_ERROR_PROTOCOL;
        assert(status == expected && f.h.state == ESP8266_STATE_FAULT);
        assert(!f.h.synchronized && !f.h.session_id && f.h.fault.latched);
        assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
        if (mode == 4u || mode == 5u) {
            assert(f.written == sizeof(f.wire) + 1u);
        } else if (mode == 6u) {
            assert(f.written == sizeof(f.wire));
        }
    }
    puts("PASS: optional ATE0 bootstrap/recovery and containment");
}

static void test_failures(void)
{
    fixture_t f;
    setup(&f, 0u, ESP8266_RECOVERY_RESET, 0u, false);
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.faults = ESP8266_RX_OVERRUN;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_DATA_LOSS);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.fault.uart_faults == ESP8266_RX_OVERRUN);
    assert(f.written == 0u);

    setup(&f, 1u, ESP8266_RECOVERY_RESET, 0u, false);
    f.boot_delay = 1000u;
    for (unsigned int i = 0u; i < 20u && f.h.state != ESP8266_STATE_FAULT; ++i) {
        const esp8266_status_t status = step(&f, 8u, 8u, 0u);
        assert(status == ESP8266_PENDING || status == ESP8266_ERROR_TIMEOUT);
    }
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.fault.status == ESP8266_ERROR_TIMEOUT);
    assert(f.written == 0u && f.h.recovery.boot_phase == ESP8266_BOOT_FAILED);

    setup(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false);
    f.method = ESP8266_RECOVERY_SOFTWARE; /* Synthetic selected software path. */
    assert(step(&f, 8u, 8u, 0u) == ESP8266_ERROR_UNSUPPORTED);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
    assert(f.h.last_error == ESP8266_ERROR_RECOVERY_FAILED && f.written == 0u);

    setup(&f, 0u, ESP8266_RECOVERY_RESET, 0u, false);
    f.tail = true;
    for (unsigned int i = 0u; i < 100u && f.h.state != ESP8266_STATE_FAULT; ++i) {
        const esp8266_status_t status = step(&f, 64u, 8u, 0u);
        assert(status == ESP8266_PENDING || status == ESP8266_ERROR_PROTOCOL);
    }
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 0u);
    const esp8266_budget_t budget = {1u, 1u, 1u, 0u};
    esp8266_work_t work = {0};
    assert(esp8266_process(&f.h, &budget, &work) == ESP8266_OK && !work.transitions);
}

/* Confirm one hardware callback per pass, no actuator before proven idle,
 * no duplicate accepted abort, and no deadline renewal. */
static void test_abort_policy(void)
{
    const esp8266_recovery_method_t methods[] = {
        ESP8266_RECOVERY_RESET, ESP8266_RECOVERY_ENABLE, ESP8266_RECOVERY_POWER_CYCLE
    };
    for (size_t method = 0u; method < (ESP8266_ENABLE_POWER_CYCLE ? 3u : 2u); ++method) {
        for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
            for (unsigned int busy = 0u; busy < 2u; ++busy) {
                fixture_t f;
                setup(&f, 2u, methods[method], wrap ? UINT32_MAX - 2u : 7u, false);
                const esp8266_time_t deadline = f.h.recovery.deadline_ms;
                f.idle_status = ESP8266_IO_BUSY;
                f.abort_status = busy ? ESP8266_IO_BUSY : ESP8266_IO_OK;
                assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                assert(f.idle_calls == 1u && !f.abort_calls && !f.physical_calls);
                assert(f.h.recovery.retire_phase == ESP8266_RETIRE_ABORT);
                assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                assert(f.abort_calls == 1u && f.idle_calls == 1u);
                if (busy) {
                    assert(f.h.recovery.retire_phase == ESP8266_RETIRE_QUERY);
                    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                    assert(f.idle_calls == 2u && f.abort_calls == 1u);
                    f.abort_status = ESP8266_IO_OK;
                    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                }
                assert(f.h.recovery.retire_phase == ESP8266_RETIRE_ABORT_ACCEPTED);
                const unsigned int aborts = f.abort_calls;
                for (unsigned int i = 0u; i < 3u; ++i) {
                    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                    assert(f.abort_calls == aborts && !f.physical_calls);
                    assert(f.h.tx_quiescence_required && !f.written);
                    assert(f.h.recovery.deadline_ms == deadline && f.h.session_id == 9u);
                    assert(f.h.fault.latched && f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
                }
                f.idle_status = ESP8266_IO_OK;
                assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                assert(!f.h.tx_quiescence_required && !f.physical_calls);
                assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                assert(f.physical_calls == 1u && f.inactive);
                for (unsigned int i = 0u; i < 400u && f.h.state != ESP8266_STATE_READY; ++i) {
                    const esp8266_status_t status = step(&f, 8u, 4u, 0u);
                    assert(status == ESP8266_OK || status == ESP8266_PENDING);
                }
                assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 10u);
                assert(f.abort_calls == aborts && f.written == sizeof(f.wire));
                assert(f.h.fault.valid && !f.h.fault.latched &&
                       f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
            }
        }
    }

    fixture_t f;
    setup(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false);
    f.port.capabilities &= ~ESP8266_HW_ABORT;
    f.idle_status = ESP8266_IO_BUSY;
    for (unsigned int i = 0u; i < 3u; ++i) {
        assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    }
    assert(f.idle_calls == 3u && !f.abort_calls && !f.physical_calls);
    f.idle_status = ESP8266_IO_OK;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING && !f.h.tx_quiescence_required);

    setup(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false);
    f.idle_status = ESP8266_IO_BUSY;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.abort_status = ESP8266_IO_ERROR;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_PORT);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.tx_quiescence_required);
    assert(f.h.fault.status == ESP8266_ERROR_DATA_LOSS && f.h.last_error == ESP8266_ERROR_PORT);
    assert(f.abort_calls == 1u && !f.physical_calls && !f.written);

    setup(&f, 2u, ESP8266_RECOVERY_RESET, UINT32_MAX - 2u, false);
    f.idle_status = ESP8266_IO_BUSY;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.now = f.h.recovery.deadline_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(!f.abort_calls && !f.physical_calls && f.h.tx_quiescence_required);

    setup(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false);
    f.idle_status = ESP8266_IO_BUSY;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.abort_delay = f.h.config.timeouts.recovery_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.abort_calls == 1u && !f.physical_calls && f.h.tx_quiescence_required);
    assert(f.h.state == ESP8266_STATE_FAULT);

    setup(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false);
    f.idle_delay = f.h.config.timeouts.recovery_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.idle_calls == 1u && !f.abort_calls && !f.physical_calls && !f.written);
    assert(f.h.state == ESP8266_STATE_FAULT);
}

static void reach_boot_wait(fixture_t *f)
{
    for (unsigned int i = 0u; i < 50u && f->h.recovery.boot_phase != ESP8266_BOOT_WAIT; ++i) {
        assert(step(f, 8u, 4u, 0u) == ESP8266_PENDING);
    }
    assert(f->h.recovery.boot_phase == ESP8266_BOOT_WAIT);
    assert(!f->inactive && f->retired && !f->written);
}

static void test_retry_policy(void)
{
    static const esp8266_recovery_method_t methods[] = {
        ESP8266_RECOVERY_RESET,
#if ESP8266_ENABLE_SOFTWARE_RESET
        ESP8266_RECOVERY_SOFTWARE,
#endif
        ESP8266_RECOVERY_ENABLE
    };
    const size_t method_count = sizeof(methods) / sizeof(methods[0]);
    for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
        for (unsigned int rotate = 0u; rotate < 2u; ++rotate) {
            for (unsigned int delay = 0u; delay < 2u; ++delay) {
                fixture_t f;
                const uint32_t backoff = delay ? 10u : 0u;
                setup_policy(&f, 2u, ESP8266_RECOVERY_RESET,
                    wrap ? UINT32_MAX - 100u : 7u, false,
                    methods, rotate ? method_count : 1u, 2u, backoff);
                const esp8266_time_t deadline = f.h.recovery.deadline_ms;
                reach_boot_wait(&f);
                assert(f.h.recovery.attempt == 1u);
                f.now = f.h.recovery.physical_deadline_ms;
                const esp8266_time_t failure = f.now;
                assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
                assert(f.h.state == ESP8266_STATE_RECOVERING && f.h.recovery.retry_wait);
                assert(f.h.recovery.attempt == 2u &&
                       f.h.recovery.method_index == (rotate ? method_count - 1u : 0u));
                assert(f.h.recovery.deadline_ms == deadline && f.h.session_id == 9u);
                assert(f.h.fault.latched && f.h.fault.status == ESP8266_ERROR_DATA_LOSS &&
                       f.h.last_error == ESP8266_ERROR_TIMEOUT);
                assert(f.h.parser.state == ESP8266_PARSER_LOST);
                assert(f.h.recovery.physical_phase == ESP8266_PHYSICAL_IDLE &&
                       f.h.recovery.boot_phase == ESP8266_BOOT_IDLE &&
                       f.h.recovery.gmr.phase == ESP8266_GMR_IDLE);
                const unsigned int calls = f.physical_calls + f.idle_calls + f.abort_calls;
                const unsigned int reads = f.rx_calls, writes = f.tx_calls;
                esp8266_time_t next = 0u;
                assert(esp8266_next_deadline(&f.h, &next) == ESP8266_OK);
                assert(next == failure + backoff);
                if (backoff) {
                    assert(!esp8266_has_pending(&f.h));
                    f.now = next - 1u;
                    assert(step(&f, 8u, 4u, 0u) == ESP8266_PENDING && f.h.recovery.retry_wait);
                }
                assert(esp8266_has_pending(&f.h));
                assert(step(&f, 8u, 4u, 0u) == ESP8266_PENDING && !f.h.recovery.retry_wait);
                assert(f.physical_calls + f.idle_calls + f.abort_calls == calls);
                assert(f.rx_calls == reads && f.tx_calls == writes);
                for (unsigned int i = 0u; i < 400u && f.h.state != ESP8266_STATE_READY; ++i) {
                    const esp8266_status_t status = step(&f, 8u, 4u, 0u);
                    assert(status == ESP8266_PENDING || status == ESP8266_OK);
                    if (f.h.state != ESP8266_STATE_READY) {
                        assert(f.h.recovery.attempt == 2u && f.h.recovery.deadline_ms == deadline);
                    }
                }
                assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 10u);
                assert(f.h.fault.valid && !f.h.fault.latched &&
                       f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
            }
        }
    }

    fixture_t f;
    setup_policy(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false, methods, method_count, 2u, 0u);
    reach_boot_wait(&f);
    f.now = f.h.recovery.physical_deadline_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING && f.h.recovery.retry_wait);
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING && !f.h.recovery.retry_wait);
    reach_boot_wait(&f);
    /* Trigger a stream fault after boot, while the overall deadline is still live. */
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.faults = ESP8266_RX_OVERRUN;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_DATA_LOSS);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.recovery.attempt == 2u &&
           !f.h.recovery.retry_wait);

    setup_policy(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false, methods, method_count, 2u, 2000u);
    reach_boot_wait(&f);
    f.now = f.h.recovery.physical_deadline_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.h.state == ESP8266_STATE_FAULT && f.h.recovery.attempt == 1u);

    setup_policy(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false, methods, method_count, 2u, 1u);
    reach_boot_wait(&f);
    f.boot_status = ESP8266_IO_ERROR;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_PORT);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.h.recovery.retry_wait);

    setup_policy(&f, 2u, ESP8266_RECOVERY_RESET, 0u, false, methods, method_count, 2u, 1u);
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING); /* retire old TX */
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING && f.inactive);
    f.now = f.h.recovery.deadline_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.h.state == ESP8266_STATE_FAULT && f.inactive && !f.h.recovery.retry_wait);
    assert(esp8266_recover(&f.h) == ESP8266_ERROR_INVALID_STATE);

    setup_policy(&f, 1u, ESP8266_RECOVERY_RESET, 0u, false, methods, method_count, 2u, 1u);
    reach_boot_wait(&f);
    f.now = f.h.recovery.physical_deadline_ms;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_TIMEOUT);
    assert(f.h.state == ESP8266_STATE_FAULT && !f.h.recovery.retry_wait);
}

#if ESP8266_ENABLE_AUTO_RECOVERY
static void auto_setup(fixture_t *f, esp8266_time_t now, bool enabled)
{
    setup_policy(f, enabled ? 3u : 0u, ESP8266_RECOVERY_RESET, now, false,
                 NULL, 0u, 1u, 5u);
    for (unsigned int i = 0u; i < 300u && f->h.state != ESP8266_STATE_READY; ++i) {
        const esp8266_status_t s = step(f, 8u, 4u, 0u);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
    }
    assert(f->h.state == ESP8266_STATE_READY && f->h.session_id == 1u);
    assert(f->written == sizeof(f->wire) && f->read_offset == f->read_length);
    /* New capture interval for the next physical epoch. */
    f->written = 0u;
    f->read_offset = f->read_length = 0u;
}

static esp8266_status_t auto_step(fixture_t *f, size_t expected_steps)
{
    const esp8266_budget_t budget = {8u, 4u, 1u, 0u};
    esp8266_work_t work = {0};
    const unsigned int calls = f->physical_calls + f->idle_calls + f->abort_calls;
    const unsigned int reads = f->rx_calls, writes = f->tx_calls;
    const esp8266_status_t s = esp8266_process(&f->h, &budget, &work);
    assert(work.transitions == expected_steps && !work.events && !work.rx_bytes && !work.tx_bytes);
    assert(f->physical_calls + f->idle_calls + f->abort_calls == calls);
    assert(f->rx_calls == reads && f->tx_calls == writes);
    return s;
}

static void test_auto_recovery(void)
{
    const esp8266_fault_observation_t fault = {
        ESP8266_RX_OVERRUN, ESP8266_ERROR_DATA_LOSS, ESP8266_ERROR_SOURCE_UART
    };
    for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
        for (unsigned int pending = 0u; pending < 2u; ++pending) {
            for (unsigned int fail = 0u; fail < 2u; ++fail) {
                fixture_t f;
                auto_setup(&f, 0u, true);
                f.now = wrap ? UINT32_MAX - 2u : 10u;
                if (pending) {
                    /* Synthetic already-published result; real take_result consumes it. */
                    f.h.terminal.state = ESP8266_MAILBOX_PENDING;
                    f.h.transaction.state = ESP8266_TRANSACTION_TERMINAL;
                    f.h.terminal.result.transaction_id = 17u;
                    f.h.terminal.result.session_id = 1u;
                    f.h.terminal.result.status = ESP8266_OK;
                }
                const esp8266_time_t fault_time = f.now;
                assert(esp8266_fault_latch(&f.h, &fault, f.now) == ESP8266_OK);
                assert(f.h.state == ESP8266_STATE_FAULT && f.h.fault.latched);
                esp8266_time_t deadline = 0u;
                if (pending) {
                    assert(f.h.auto_recovery_wait_result && !f.h.auto_recovery_due_valid);
                    assert(!esp8266_has_pending(&f.h));
                    assert(esp8266_next_deadline(&f.h, &deadline) == ESP8266_ERROR_NO_DATA);
                    /* Arbitrarily long result retention is not a modular deadline. */
                    f.now += UINT32_C(0x80000010);
                    assert(auto_step(&f, 0u) == ESP8266_PENDING);
                    esp8266_transaction_result_t result;
                    assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
                    assert(result.transaction_id == 17u && result.session_id == 1u &&
                           result.status == ESP8266_OK);
                    assert(esp8266_has_pending(&f.h));
                    assert(auto_step(&f, 1u) == ESP8266_PENDING);
                }
                assert(f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
                assert(esp8266_next_deadline(&f.h, &deadline) == ESP8266_OK);
                assert(deadline == f.now + 5u);
                f.now += 1u;
                assert(esp8266_fault_latch(&f.h, &fault, f.now) == ESP8266_OK);
                assert(f.h.auto_recovery_due_ms == deadline);
                assert(f.h.fault.timestamp_ms == fault_time);
                f.now = deadline - 1u;
                assert(!esp8266_has_pending(&f.h));
                assert(auto_step(&f, 0u) == ESP8266_PENDING);
                f.now = deadline;
                assert(esp8266_has_pending(&f.h));
                assert(auto_step(&f, 1u) == ESP8266_PENDING);
                assert(f.h.state == ESP8266_STATE_RECOVERING && !f.h.auto_recovery_due_valid);
                assert(f.h.recovery.deadline_ms == f.now + f.h.config.timeouts.recovery_ms);
                if (fail) {
                    reach_boot_wait(&f);
                    f.boot_status = ESP8266_IO_ERROR;
                    assert(step(&f, 8u, 4u, 0u) == ESP8266_ERROR_PORT);
                    assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 1u);
                    assert(!f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
                    assert(!esp8266_has_pending(&f.h));
                    assert(auto_step(&f, 0u) == ESP8266_OK);
                } else {
                    for (unsigned int i = 0u; i < 400u && f.h.state != ESP8266_STATE_READY; ++i) {
                        const esp8266_status_t s = step(&f, 8u, 4u, 0u);
                        assert(s == ESP8266_PENDING || s == ESP8266_OK);
                    }
                    assert(f.h.state == ESP8266_STATE_READY && f.h.session_id == 2u);
                    assert(!f.h.fault.latched && f.h.fault.status == ESP8266_ERROR_DATA_LOSS);
                }
            }
        }
    }

    fixture_t f;
    auto_setup(&f, 0u, false);
    assert(esp8266_fault_latch(&f.h, &fault, f.now) == ESP8266_OK);
    assert(!f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
    auto_setup(&f, 0u, true);
    const esp8266_fault_observation_t port_fault = {
        0u, ESP8266_ERROR_PORT, ESP8266_ERROR_SOURCE_PORT
    };
    assert(esp8266_fault_latch(&f.h, &port_fault, f.now) == ESP8266_OK);
    assert(!f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
    auto_setup(&f, 0u, true);
    assert(esp8266_fault_latch(&f.h, &fault, f.now) == ESP8266_OK);
    assert(esp8266_recover(&f.h) == ESP8266_PENDING);
    assert(!f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
    /* No automatic initial attach retry, even when enabled. */
    setup_policy(&f, 3u, ESP8266_RECOVERY_RESET, 0u, false, NULL, 0u, 1u, 5u);
    assert(step(&f, 0u, 0u, 0u) == ESP8266_PENDING);
    f.faults = ESP8266_RX_OVERRUN;
    assert(step(&f, 0u, 0u, 0u) == ESP8266_ERROR_DATA_LOSS);
    assert(!f.h.auto_recovery_due_valid && !f.h.auto_recovery_wait_result);
}
#endif

#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
/* Public API only for lifecycle transitions; fake backend owns wire simulation. */
static void lifecycle_ready(fixture_t *f, size_t rx, size_t tx)
{
    for (unsigned int i = 0u; i < 500u && f->h.state != ESP8266_STATE_READY; ++i) {
        const esp8266_status_t s = step(f, rx, tx, 0u);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
    }
    assert(f->h.state == ESP8266_STATE_READY && f->h.synchronized);
    assert(f->written == sizeof(f->wire) && !memcmp(f->wire, command, sizeof(f->wire)));
    assert(step(f, rx, tx, 0u) == ESP8266_OK && !f->h.tx_quiescence_required);
    assert(f->read_offset == f->read_length);
    f->written = f->read_offset = f->read_length = 0u;
    f->public_command = true;
}

#endif

#if ESP8266_ENABLE_CUSTOM_AT
static esp8266_transaction_id_t lifecycle_submit(fixture_t *f)
{
    uint8_t text[8];
    esp8266_buffer_t dest = {text, sizeof(text)};
    const esp8266_command_request_t request = {.id = ESP8266_CMD_AT, .type = ESP8266_AT_EXECUTE};
    size_t written = 0u;
    assert(esp8266_build_command(&f->h, &request,
        &(const esp8266_command_output_t){.destination = &dest, .written = &written}) == ESP8266_OK);
    assert(written == 2u && !memcmp(text, "AT", 2u));
    const esp8266_command_t cmd = {.command = {text, written}};
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_submit(&f->h, &cmd, &id) == ESP8266_PENDING);
    /* submit copied the command; stack text is no longer needed. */
    return id;
}

static void lifecycle_result(fixture_t *f, size_t rx, size_t tx,
    esp8266_transaction_id_t id, esp8266_session_id_t session)
{
    for (unsigned int i = 0u; i < 40u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t s = step(f, rx, tx, 0u);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
    }
    assert(f->h.terminal.state == ESP8266_MAILBOX_PENDING);
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_OK);
    assert(result.transaction_id == id && result.session_id == session &&
           result.outcome == ESP8266_OUTCOME_SUCCEEDED && result.status == ESP8266_OK);
    assert(esp8266_take_result(&f->h, &result) == ESP8266_ERROR_NO_DATA);
    assert(step(f, rx, tx, 0u) == ESP8266_OK);
    assert(f->written == 4u && !memcmp(f->wire, "AT\r\n", 4u));
}

static void test_full_lifecycle(void)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
                fixture_t f;
                setup_policy(&f, 4u, ESP8266_RECOVERY_RESET,
                    wrap ? UINT32_MAX - 100u : 7u, false, NULL, 0u, 1u, 0u);
                lifecycle_ready(&f, rx, tx);
                const esp8266_transaction_id_t first = lifecycle_submit(&f);
                lifecycle_result(&f, rx, tx, first, 1u);
                f.written = f.read_offset = f.read_length = 0u;
                const esp8266_transaction_id_t second = lifecycle_submit(&f);
                assert(second == first + 1u);
                assert(step(&f, rx, 1u, 0u) == ESP8266_PENDING && f.written == 1u);
                f.faults = ESP8266_RX_OVERRUN;
                assert(step(&f, 0u, tx, 0u) == ESP8266_ERROR_DATA_LOSS);
                assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == 1u);
                assert(esp8266_recover(&f.h) == ESP8266_ERROR_BUSY);
                esp8266_transaction_result_t result;
                assert(esp8266_take_result(&f.h, &result) == ESP8266_OK);
                assert(result.transaction_id == second && result.session_id == 1u &&
                       result.outcome == ESP8266_OUTCOME_UNKNOWN);
                f.faults = 0u;
                f.public_command = false;
                f.written = f.read_offset = f.read_length = 0u;
                assert(esp8266_recover(&f.h) == ESP8266_PENDING);
                lifecycle_ready(&f, rx, tx);
                assert(f.h.session_id == 2u && f.h.fault.valid && !f.h.fault.latched);
                const esp8266_transaction_id_t third = lifecycle_submit(&f);
                assert(third == second + 1u);
                lifecycle_result(&f, rx, tx, third, 2u);
                assert(esp8266_deinit(&f.h) == ESP8266_OK);
                assert(f.h.state == ESP8266_STATE_UNINITIALIZED);
            }
        }
    }
}
#endif

#if ESP8266_ENABLE_WIFI
static esp8266_transaction_result_t wifi_result(fixture_t *f, size_t rx, size_t tx,
                                                 esp8266_transaction_id_t id)
{
    for (size_t i = 0u; i < 160u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t status = step(f, rx, tx, 0u);
        assert(status == ESP8266_OK || status == ESP8266_PENDING);
    }
    esp8266_transaction_result_t r;
    assert(esp8266_take_result(&f->h, &r) == ESP8266_OK && r.transaction_id == id);
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
    unsigned int valid = (unsigned int)r.interface_ipv4_valid +
        (unsigned int)r.interface_mac_valid;
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    valid += (unsigned int)r.dhcp_state_valid + (unsigned int)r.dhcp_pool_valid;
#endif
#if ESP8266_ENABLE_WIFI_STA
    valid += (unsigned int)r.hostname_valid;
#if ESP8266_ENABLE_DNS
    valid += (unsigned int)r.dns_valid;
#endif
#endif
    assert(valid <= 1u);
    assert(r.status == ESP8266_OK || !valid);
#endif
    if (f->h.state == ESP8266_STATE_READY) {
        assert(step(f, rx, tx, 0u) == ESP8266_OK && !f->h.tx_quiescence_required);
    }
    return r;
}

static void wifi_wire(fixture_t *f, const char *wire, const char *reply)
{
    f->net_wire = wire;
    f->net_reply = reply;
    f->written = f->read_offset = f->read_length = 0u;
}

#if ESP8266_ENABLE_WIFI_STA
static void wifi_hostname_case(fixture_t *f, size_t rx, size_t tx)
{
    esp8266_transaction_id_t id = 99u;
    static const char *const invalid[] = {"", "-host", "host-", "a.b", "a_b", "a\r", "a,b",
        "123456789012345678901234567890123"};
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const esp8266_const_buffer_t name = {(const uint8_t *)invalid[i], strlen(invalid[i])};
        assert(esp8266_wifi_set_hostname(&f->h, &name, &id) == ESP8266_ERROR_INVALID_ARG && id == 99u);
    }
    uint8_t bytes[] = "esp-node-01";
    const esp8266_const_buffer_t name = {bytes, sizeof(bytes) - 1u};
    wifi_wire(f, "AT+CWHOSTNAME=\"esp-node-01\"\r\n", "OK\r\n");
    assert(esp8266_wifi_set_hostname(&f->h, &name, &id) == ESP8266_PENDING);
    memset(bytes, 'x', sizeof(bytes) - 1u);
    esp8266_transaction_result_t r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && !r.hostname_valid);
    wifi_wire(f, "AT+CWHOSTNAME?\r\n", "+CWHOSTNAME:esp-node-01\r\nOK\r\n");
    assert(esp8266_wifi_query_hostname(&f->h, &id) == ESP8266_PENDING);
    assert(!f->h.transaction.hostname_candidate.length);
    for (size_t i = 0u; i < sizeof(f->h.transaction.hostname_candidate.bytes); ++i) {
        assert(!f->h.transaction.hostname_candidate.bytes[i]);
    }
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.hostname_valid && r.hostname.length == 11u &&
        !memcmp(r.hostname.bytes, "esp-node-01", 11u));
    wifi_wire(f, "AT+CWHOSTNAME?\r\n", "+CWHOSTNAME:\"esp-node-01\"\r\nERROR\r\n");
    assert(esp8266_wifi_query_hostname(&f->h, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_ERROR_FIRMWARE && !r.hostname_valid);
}

#if ESP8266_ENABLE_DNS
static void wifi_dns_case(fixture_t *f, size_t rx, size_t tx)
{
    const esp8266_dns_config_t config = {
        .manual = true, .server_count = 3u,
        .servers = {{{192u, 0u, 2u, 1u}}, {{198u, 51u, 100u, 2u}}, {{203u, 0u, 113u, 3u}}}
    };
    esp8266_transaction_id_t id = 99u;
    for (unsigned int i = 0u; i < 6u; ++i) {
        esp8266_dns_config_t bad = config;
        switch (i) {
        case 0u: bad.server_count = 0u; break;
        case 1u: bad.server_count = 4u; break;
        case 2u: bad.manual = false; break;
        case 3u: bad.servers[1] = bad.servers[0]; break;
        case 4u: bad.servers[0].bytes[0] = 224u; break;
        default: bad.servers[0].bytes[0] = 0u; break;
        }
        assert(esp8266_wifi_configure_dns(&f->h, &bad, &id) == ESP8266_ERROR_INVALID_ARG && id == 99u);
    }
    const uint32_t caps = f->profile.capabilities.known;
    f->profile.capabilities.known &= ~ESP8266_FW_DNS;
    assert(esp8266_wifi_configure_dns(&f->h, &config, &id) == ESP8266_ERROR_UNSUPPORTED && id == 99u);
    f->profile.capabilities.known = caps;
    wifi_wire(f, "AT+CIPDNS=1,\"192.0.2.1\",\"198.51.100.2\",\"203.0.113.3\"\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_dns(&f->h, &config, &id) == ESP8266_PENDING);
    esp8266_transaction_result_t r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && !r.dns_valid && (f->h.firmware_caps.supported & ESP8266_FW_DNS));
    wifi_wire(f, "AT+CIPDNS?\r\n", "+CIPDNS:1,\"192.0.2.1\",\"198.51.100.2\",\"203.0.113.3\"\r\nOK\r\n");
    assert(esp8266_wifi_query_dns(&f->h, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.dns_valid && r.dns.manual &&
        r.dns.server_count == 3u && r.dns.servers[2].bytes[3] == 3u);
    const esp8266_dns_config_t automatic = {0};
    wifi_wire(f, "AT+CIPDNS=0\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_dns(&f->h, &automatic, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.outcome == ESP8266_OUTCOME_NOT_EXECUTED && !r.dns_valid && !f->written);
    assert(esp8266_wifi_configure_dns(&f->h, &automatic, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    wifi_wire(f, "AT+CIPDNS?\r\n", "+CIPDNS:0,\"192.0.2.1\"\r\nOK\r\n");
    assert(esp8266_wifi_query_dns(&f->h, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.dns_valid && !r.dns.manual && r.dns.server_count == 1u);
}
#endif

static void wifi_sta_query_case(fixture_t *f, size_t rx, size_t tx)
{
    esp8266_transaction_id_t id = 99u;
    wifi_wire(f, "AT+CIPSTA?\r\n", "+CIPSTA:netmask:\"255.255.255.0\"\r\n"
        "+CIPSTA:ip:\"192.168.9.200\"\r\n+CIPSTA:gateway:\"192.168.9.1\"\r\nOK\r\n");
    assert(esp8266_wifi_qualify_sta_ipv4(&f->h, &id) == ESP8266_PENDING);
    esp8266_transaction_result_t r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.interface_ipv4_valid && !r.interface_mac_valid &&
        r.interface_mode == ESP8266_WIFI_MODE_STATION &&
        r.interface_ipv4.address.bytes[3] == 200u && r.interface_ipv4.gateway.bytes[3] == 1u &&
        r.interface_ipv4.netmask.bytes[3] == 0u);
    wifi_wire(f, "AT+CIPSTAMAC?\r\n", "+CIPSTAMAC:\"02:01:ab:CD:ef:99\"\r\nOK\r\n");
    assert(esp8266_wifi_query_sta_mac(&f->h, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.interface_mac_valid && !r.interface_ipv4_valid &&
        r.interface_mode == ESP8266_WIFI_MODE_STATION &&
        r.interface_mac.bytes[2] == 0xabu && r.interface_mac.bytes[3] == 0xcdu);
    wifi_wire(f, "AT+CIPSTA?\r\n", "+CIPSTA:ip:\"192.168.9.200\"\r\nERROR\r\n");
    assert(esp8266_wifi_qualify_sta_ipv4(&f->h, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_ERROR_FIRMWARE && !r.interface_ipv4_valid && !r.interface_mac_valid);
    wifi_wire(f, "AT+CIPSTAMAC?\r\n", "OK\r\n");
    assert(esp8266_wifi_query_sta_mac(&f->h, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.outcome == ESP8266_OUTCOME_NOT_EXECUTED && !r.interface_mac_valid && !f->written);
}

static void wifi_ipv4_case(fixture_t *f, size_t rx, size_t tx)
{
    const esp8266_station_ipv4_config_t dhcp = {.mode = ESP8266_IP_MODE_DHCP};
    const esp8266_station_ipv4_config_t fixed = {
        .mode = ESP8266_IP_MODE_STATIC,
        .static_ip = {.address = {{192u, 168u, 6u, 100u}},
            .gateway = {{192u, 168u, 6u, 1u}}, .netmask = {{255u, 255u, 255u, 0u}}}
    };
    esp8266_transaction_id_t id = 99u;
    const unsigned int before = f->tx_calls;
    const esp8266_station_ipv4_config_t unknown = {0};
    assert(esp8266_wifi_configure_ipv4(&f->h, &unknown, &id) ==
        ESP8266_ERROR_INVALID_ARG && id == 99u);
    for (unsigned int i = 0u; i < 9u; ++i) {
        esp8266_station_ipv4_config_t bad = fixed;
        switch (i) {
        case 0u: bad.static_ip.netmask = (esp8266_ipv4_t){{255u, 0u, 255u, 0u}}; break;
        case 1u: bad.static_ip.netmask = (esp8266_ipv4_t){{0u, 0u, 0u, 0u}}; break;
        case 2u: bad.static_ip.netmask.bytes[3] = 254u; break;
        case 3u: bad.static_ip.address.bytes[3] = 0u; break;
        case 4u: bad.static_ip.address.bytes[3] = 255u; break;
        case 5u: bad.static_ip.gateway.bytes[2] = 7u; break;
        case 6u: bad.static_ip.gateway = bad.static_ip.address; break;
        case 7u: bad.static_ip.address.bytes[0] = 224u; break;
        default: bad.static_ip.gateway.bytes[3] = 0u; break;
        }
        assert(esp8266_wifi_configure_ipv4(&f->h, &bad, &id) ==
            ESP8266_ERROR_INVALID_ARG && id == 99u);
    }
    assert(f->tx_calls == before);
    const char *wire = "AT+CIPSTA=\"192.168.6.100\",\"192.168.6.1\",\"255.255.255.0\"\r\n";
    wifi_wire(f, wire, "OK\r\n");
    assert(esp8266_wifi_configure_ipv4(&f->h, &fixed, &id) == ESP8266_PENDING);
    assert(f->h.wifi.ip_mode == ESP8266_IP_MODE_UNKNOWN);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ip_mode == ESP8266_IP_MODE_STATIC &&
        f->h.wifi.station == ESP8266_WIFI_STATE_UNKNOWN);
    wifi_wire(f, "AT+CWDHCP=1,1\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_ipv4(&f->h, &dhcp, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(f->h.wifi.ip_mode == ESP8266_IP_MODE_STATIC && !f->written);
    wifi_wire(f, "AT+CWDHCP=1,1\r\n", "ERROR\r\n");
    assert(esp8266_wifi_configure_ipv4(&f->h, &dhcp, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE);
    assert(f->h.wifi.ip_mode == ESP8266_IP_MODE_UNKNOWN);
    wifi_wire(f, "AT+CWDHCP=1,1\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_ipv4(&f->h, &dhcp, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ip_mode == ESP8266_IP_MODE_DHCP &&
        f->h.wifi.station == ESP8266_WIFI_STATE_UNKNOWN);
}

static void wifi_join_case(fixture_t *f, size_t rx, size_t tx)
{
    uint8_t ssid[] = {'a', ',', '"', '\\'};
    uint8_t password[] = "12345678";
    const esp8266_station_config_t config = {
        .ssid = {ssid, sizeof(ssid)}, .password = {password, sizeof(password) - 1u},
        .bssid = {{0x02u, 0x01u, 0x02u, 0x03u, 0x04u, 0x05u}}, .use_bssid = true
    };
    const char *wire = "AT+CWJAP=\"a\\,\\\"\\\\\",\"12345678\",\"02:01:02:03:04:05\"\r\n";
    esp8266_transaction_id_t id = 99u;
    esp8266_station_config_t bad = config;
    bad.ssid = (esp8266_const_buffer_t){(const uint8_t *)"a\r", 2u};
    assert(esp8266_wifi_join(&f->h, &bad, &id) == ESP8266_ERROR_INVALID_ARG && id == 99u);
    wifi_wire(f, wire, "+CWJAP:2\r\nERROR\r\n");
    assert(esp8266_wifi_join(&f->h, &config, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE);
    assert(f->h.wifi.station == ESP8266_WIFI_STATE_UNKNOWN);
    for (size_t i = 0u; i < sizeof(f->identity); ++i) {
        assert(!f->identity[i]);
    }
    wifi_wire(f, wire, "WIFI CONNECTED\r\nWIFI GOT IP\r\nOK\r\n");
    assert(esp8266_wifi_join(&f->h, &config, &id) == ESP8266_PENDING);
    memset(password, 'x', sizeof(password) - 1u);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.station == ESP8266_WIFI_STATE_GOT_IP);
    for (size_t i = 0u; i < sizeof(f->identity); ++i) {
        assert(!f->identity[i]);
    }
    wifi_wire(f, "AT+CWQAP\r\n", "WIFI DISCONNECT\r\nOK\r\n");
    assert(esp8266_wifi_leave(&f->h, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.station == ESP8266_WIFI_STATE_DISCONNECTED);
}
#endif

#if ESP8266_ENABLE_WIFI_STA && ESP8266_ENABLE_WIFI_SCAN
static void wifi_scan_case(fixture_t *f, size_t rx, size_t tx)
{
    static const char rows[] =
        "+CWLAP:(3,\"a\\,b\\\"c\\\\d\",-71,\"02:01:02:03:04:05\",14)\r\n"
        "+CWLAP:0,\"\",-100,\"02:AA:BB:CC:DD:EE\",1\r\nOK\r\n";
    uint8_t storage[sizeof(rows)];
    esp8266_buffer_t buffer = {storage, sizeof(storage)};
    esp8266_transaction_id_t id = 99u;
    assert(esp8266_wifi_scan(&f->h, &buffer, &id) == ESP8266_ERROR_INVALID_STATE && id == 99u);
    wifi_wire(f, "AT+CWLAPOPT=1,31,-100,65535\r\n", "ERROR\r\n");
    assert(esp8266_wifi_prepare_scan(&f->h, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE);
    assert(!f->h.wifi.scan_prepared);
    wifi_wire(f, "AT+CWLAPOPT=1,31,-100,65535\r\n", "OK\r\n");
    assert(esp8266_wifi_prepare_scan(&f->h, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK && f->h.wifi.scan_prepared);
    wifi_wire(f, "AT+CWLAP\r\n", rows);
    assert(esp8266_wifi_scan(&f->h, &buffer, &id) == ESP8266_PENDING);
    esp8266_transaction_result_t r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && !r.response_truncated &&
        r.response_length == sizeof(rows) - sizeof("OK\r\n"));
    const esp8266_const_buffer_t response = {storage, r.response_length};
    size_t at = 0u;
    esp8266_scan_entry_t entry;
    assert(esp8266_wifi_scan_next(&response, &at, &entry) == ESP8266_OK);
    assert(entry.result.auth_mode == ESP8266_AUTH_WPA2_PSK &&
        entry.result.rssi_dbm == -71 && entry.result.channel == 14u &&
        entry.result.bssid.bytes[5] == 5u && entry.ssid_length == 7u &&
        !memcmp(entry.ssid, "a,b\"c\\d", 7u));
    const size_t first = at;
    assert(esp8266_wifi_scan_next(&response, &at, &entry) == ESP8266_OK);
    assert(!entry.ssid_length && entry.result.auth_mode == ESP8266_AUTH_OPEN &&
        entry.result.rssi_dbm == -100 && entry.result.bssid.bytes[5] == 0xeeu);
    assert(esp8266_wifi_scan_next(&response, &at, &entry) == ESP8266_ERROR_NO_DATA);
    buffer.capacity = first + 1u;
    wifi_wire(f, "AT+CWLAP\r\n", rows);
    assert(esp8266_wifi_scan(&f->h, &buffer, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.response_truncated && r.response_length == first &&
        f->h.synchronized);
    buffer.capacity = 1u;
    wifi_wire(f, "AT+CWLAP\r\n", rows);
    assert(esp8266_wifi_scan(&f->h, &buffer, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.response_truncated && !r.response_length);
    wifi_wire(f, "AT+CWLAP\r\n", "OK\r\n");
    assert(esp8266_wifi_scan(&f->h, &buffer, &id) == ESP8266_PENDING);
    r = wifi_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && !r.response_truncated && !r.response_length);
    static const char *const invalid[] = {
        "+CWLAP:(8,\"x\",-40,\"02:01:02:03:04:05\",1)\r\n",
        "+CWLAP:(0,\"x\",-129,\"02:01:02:03:04:05\",1)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:0z\",1)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:05\",0)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:05\",15)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:05\",1,0)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:05\",1\r\n",
        "+CWLAP:(0,\"x\\z\",-40,\"02:01:02:03:04:05\",1)\r\n",
        "+CWLAP:(0,\"123456789012345678901234567890123\",-40,\"02:01:02:03:04:05\",1)\r\n",
        "+CWLAP:(0,\"x\",-40,\"02:01:02:03:04:05\",1)"
    };
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        const esp8266_const_buffer_t bad = {(const uint8_t *)invalid[i], strlen(invalid[i])};
        at = 0u;
        memset(&entry, 0x5a, sizeof(entry));
        uint8_t before[sizeof(entry)];
        memcpy(before, &entry, sizeof(entry));
        assert(esp8266_wifi_scan_next(&bad, &at, &entry) == ESP8266_ERROR_PROTOCOL);
        assert(!at && !memcmp(before, &entry, sizeof(entry)));
    }
}
#endif

#if ESP8266_ENABLE_WIFI_AP
static void wifi_dhcp_server_case(fixture_t *f, size_t rx, size_t tx)
{
    const esp8266_dhcp_server_config_t config = {
        .start_address = {{192u, 168u, 9u, 10u}},
        .end_address = {{192u, 168u, 9u, 20u}}, .lease_time_s = 180u, .enabled = true
    };
    esp8266_transaction_id_t id = 99u;
    assert(esp8266_wifi_configure_dhcp_server(&f->h, &config, &id) ==
        ESP8266_ERROR_INVALID_STATE && id == 99u);
    wifi_wire(f, "AT+CWDHCP=1,2\r\n", "OK\r\n");
    assert(esp8266_wifi_set_dhcp_server_enabled(&f->h, true, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ap_dhcp_known && f->h.wifi.ap_dhcp_enabled && !f->h.wifi.ap_ipv4_known);
    wifi_wire(f, "AT+CIPAP?\r\n", "+CIPAP:ip:\"192.168.9.1\"\r\n"
        "+CIPAP:gateway:\"192.168.9.1\"\r\n+CIPAP:netmask:\"255.255.255.0\"\r\nOK\r\n");
    assert(esp8266_wifi_qualify_ap_ipv4(&f->h, &id) == ESP8266_PENDING);
    esp8266_transaction_result_t result = wifi_result(f, rx, tx, id);
    assert(result.status == ESP8266_OK && f->h.wifi.ap_ipv4_known &&
        result.interface_ipv4_valid && result.interface_mode == ESP8266_WIFI_MODE_SOFTAP &&
        result.interface_ipv4.address.bytes[2] == 9u);
    wifi_wire(f, "AT+CIPAPMAC?\r\n", "+CIPAPMAC:\"02:01:02:03:04:05\"\r\nOK\r\n");
    assert(esp8266_wifi_query_ap_mac(&f->h, &id) == ESP8266_PENDING);
    result = wifi_result(f, rx, tx, id);
    assert(result.status == ESP8266_OK && result.interface_mac_valid && !result.interface_ipv4_valid &&
        result.interface_mode == ESP8266_WIFI_MODE_SOFTAP && result.interface_mac.bytes[5] == 5u);
    id = 99u;
    for (unsigned int i = 0u; i < 8u; ++i) {
        esp8266_dhcp_server_config_t bad = config;
        switch (i) {
        case 0u: bad.lease_time_s = 59u; break;
        case 1u: bad.lease_time_s = 61u; break;
        case 2u: bad.lease_time_s = UINT32_C(172860); break;
        case 3u: bad.end_address.bytes[3] = 9u; break;
        case 4u: bad.start_address.bytes[3] = 1u; break;
        case 5u: bad.start_address.bytes[3] = 0u; break;
        case 6u: bad.end_address.bytes[3] = 255u; break;
        default: bad.end_address.bytes[2] = 10u; break;
        }
        assert(esp8266_wifi_configure_dhcp_server(&f->h, &bad, &id) ==
            ESP8266_ERROR_INVALID_ARG && id == 99u);
    }
    /* The documented lease limits are inclusive; check the actual wire
     * conversion at both ends, including the four-digit minute field. */
    const uint32_t lease_seconds[] = {60u, UINT32_C(172800)};
    const char *const lease_wires[] = {
        "AT+CWDHCPS=1,1,\"192.168.9.10\",\"192.168.9.20\"\r\n",
        "AT+CWDHCPS=1,2880,\"192.168.9.10\",\"192.168.9.20\"\r\n"
    };
    for (size_t i = 0u; i < sizeof(lease_seconds) / sizeof(lease_seconds[0]); ++i) {
        esp8266_dhcp_server_config_t edge = config;
        edge.lease_time_s = lease_seconds[i];
        wifi_wire(f, lease_wires[i], "OK\r\n");
        assert(esp8266_wifi_configure_dhcp_server(&f->h, &edge, &id) == ESP8266_PENDING);
        assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
        assert(f->h.wifi.ap_lease_known && f->h.wifi.ap_dhcp_enabled &&
            f->h.wifi.ap_ipv4_known);
    }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    const char *const pool_replies[] = {
        "+CWDHCPS:1,\"192.168.9.10\",\"192.168.9.20\"\r\nOK\r\n",
        "+CWDHCPS:2880,192.168.9.10,192.168.9.20\r\nOK\r\n"
    };
    for (size_t i = 0u; i < 2u; ++i) {
        wifi_wire(f, "AT+CWDHCPS?\r\n", pool_replies[i]);
        assert(esp8266_wifi_query_dhcp_pool(&f->h, &id) == ESP8266_PENDING);
        assert(!f->h.transaction.dhcp_pool_candidate.enabled &&
            !f->h.transaction.dhcp_pool_candidate.lease_time_s);
        result = wifi_result(f, rx, tx, id);
        assert(result.status == ESP8266_OK && result.dhcp_pool_valid);
        assert(result.dhcp_pool.enabled && result.dhcp_pool.lease_time_s == lease_seconds[i]);
        assert(!memcmp(&result.dhcp_pool.start_address, &config.start_address,
            sizeof(config.start_address)));
        assert(!memcmp(&result.dhcp_pool.end_address, &config.end_address,
            sizeof(config.end_address)));
        assert(!result.interface_ipv4_valid && !result.dhcp_state_valid);
        assert(f->h.wifi.ap_lease_known && f->h.wifi.ap_ipv4_known);
    }
    wifi_wire(f, "AT+CWDHCPS?\r\n", pool_replies[0]);
    assert(esp8266_wifi_query_dhcp_pool(&f->h, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    result = wifi_result(f, rx, tx, id);
    assert(result.outcome == ESP8266_OUTCOME_NOT_EXECUTED && !result.dhcp_pool_valid);
    assert(!f->written && f->h.wifi.ap_lease_known && f->h.wifi.ap_ipv4_known);
    wifi_wire(f, "AT+CWDHCPS?\r\n", "ERROR\r\n");
    assert(esp8266_wifi_query_dhcp_pool(&f->h, &id) == ESP8266_PENDING);
    result = wifi_result(f, rx, tx, id);
    assert(result.status == ESP8266_ERROR_FIRMWARE && !result.dhcp_pool_valid);
    assert(!f->h.wifi.ap_lease_known);
#endif

    const char *wire = "AT+CWDHCPS=1,3,\"192.168.9.10\",\"192.168.9.20\"\r\n";
    wifi_wire(f, wire, "OK\r\n");
    assert(esp8266_wifi_configure_dhcp_server(&f->h, &config, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK && f->h.wifi.ap_lease_known);
    wifi_wire(f, wire, "ERROR\r\n");
    assert(esp8266_wifi_configure_dhcp_server(&f->h, &config, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE &&
        !f->h.wifi.ap_lease_known && f->h.wifi.ap_dhcp_enabled);
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    /* All four masks belong to the successful query, not the preceding SET. */
    const char *const replies[] = {"+CWDHCP:2\r\nOK\r\n", "+CWDHCP:3\r\nOK\r\n",
        "+CWDHCP:0\r\nOK\r\n", "+CWDHCP:1\r\nOK\r\n"};
    const uint8_t masks[] = {2u, 3u, 0u, 1u};
    for (size_t i = 0u; i < sizeof(masks); ++i) {
        wifi_wire(f, "AT+CWDHCP?\r\n", replies[i]);
        assert(esp8266_wifi_query_dhcp_server(&f->h, &id) == ESP8266_PENDING);
        assert(!f->h.transaction.dhcp_candidate);
        result = wifi_result(f, rx, tx, id);
        assert(result.status == ESP8266_OK && result.dhcp_state_valid &&
            result.dhcp_state == masks[i]);
        assert(f->h.wifi.ap_dhcp_known && f->h.wifi.ap_dhcp_enabled == ((masks[i] & 2u) != 0u));
        assert(f->h.wifi.ap_ipv4_known == (i < 2u));
    }
    wifi_wire(f, "AT+CWDHCP?\r\n", "+CWDHCP:2\r\nOK\r\n");
    assert(esp8266_wifi_query_dhcp_server(&f->h, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    result = wifi_result(f, rx, tx, id);
    assert(result.outcome == ESP8266_OUTCOME_NOT_EXECUTED && !result.dhcp_state_valid);
    assert(!f->written && f->h.wifi.ap_dhcp_known && !f->h.wifi.ap_dhcp_enabled);
    wifi_wire(f, "AT+CWDHCP?\r\n", "ERROR\r\n");
    assert(esp8266_wifi_query_dhcp_server(&f->h, &id) == ESP8266_PENDING);
    result = wifi_result(f, rx, tx, id);
    assert(result.status == ESP8266_ERROR_FIRMWARE && !result.dhcp_state_valid);
    assert(f->h.wifi.ap_dhcp_known && !f->h.wifi.ap_dhcp_enabled);
    wifi_wire(f, "AT+CWDHCP=1,2\r\n", "OK\r\n");
    assert(esp8266_wifi_set_dhcp_server_enabled(&f->h, true, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
#endif

    const esp8266_dhcp_server_config_t disabled = {0};
    wifi_wire(f, "AT+CWDHCP=0,2\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_dhcp_server(&f->h, &disabled, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(f->h.wifi.ap_dhcp_known && f->h.wifi.ap_dhcp_enabled && !f->written);
    assert(esp8266_wifi_configure_dhcp_server(&f->h, &disabled, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ap_dhcp_known && !f->h.wifi.ap_dhcp_enabled && !f->h.wifi.ap_ipv4_known);
}

/* Exercise the exact largest encoded AP command and the hexadecimal PSK branch. */
static void wifi_ap_credential_bounds(fixture_t *f, size_t rx, size_t tx)
{
    uint8_t ssid[32], password[64];
    char expected[217];
    memset(ssid, '\\', sizeof(ssid));
    memset(password, '\\', sizeof(password));
    esp8266_softap_config_t config = {
        .ssid = {ssid, sizeof(ssid)}, .password = {password, sizeof(password)},
        .auth_mode = ESP8266_AUTH_WPA2_PSK, .max_stations = 10u,
        .channel = 11u, .hidden = true
    };
    esp8266_transaction_id_t id = 99u;
    uint8_t snapshot[sizeof(*f)];
    memcpy(snapshot, f, sizeof(*f));
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) ==
        ESP8266_ERROR_INVALID_ARG && id == 99u);
    assert(!memcmp(snapshot, f, sizeof(*f)));

    const size_t capacity = f->h.config.workspace.command.capacity;
    for (size_t i = 0u; i < 2u; ++i) {
        config.password.length = i ? sizeof(password) : sizeof(password) - 1u;
        memset(password, i ? 'a' : '\\', sizeof(password));
        size_t n = sizeof("AT+CWSAP=\"") - 1u;
        memcpy(expected, "AT+CWSAP=\"", n);
        memset(expected + n, '\\', 2u * sizeof(ssid));
        n += 2u * sizeof(ssid);
        memcpy(expected + n, "\",\"", 3u);
        n += 3u;
        const size_t encoded = i ? sizeof(password) : 2u * (sizeof(password) - 1u);
        memset(expected + n, i ? 'a' : '\\', encoded);
        n += encoded;
        memcpy(expected + n, "\",11,3,10,1\r\n", sizeof("\",11,3,10,1\r\n"));
        n += sizeof("\",11,3,10,1\r\n") - 1u;
        assert(n == (i ? 154u : 216u));

        wifi_wire(f, expected, "OK\r\n");
        id = 99u;
        f->h.config.workspace.command.capacity = n - 1u;
        memcpy(snapshot, f, sizeof(*f));
        assert(esp8266_wifi_configure_ap(&f->h, &config, &id) ==
            ESP8266_ERROR_BUFFER_OVERFLOW && id == 99u);
        assert(!memcmp(snapshot, f, sizeof(*f)));

        f->h.config.workspace.command.capacity = n;
        const unsigned int clocks = f->clock_calls;
        const unsigned int writes = f->tx_calls;
        const esp8266_transaction_id_t next = f->h.next_transaction_id;
        assert(esp8266_wifi_configure_ap(&f->h, &config, &id) == ESP8266_PENDING);
        assert(id == next && f->clock_calls == clocks + 1u && f->tx_calls == writes);
        assert(f->h.transaction.command_length == n);
        assert(!memcmp(f->identity, expected, n));
        assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
        assert(wifi_result(f, rx, tx, id).outcome == ESP8266_OUTCOME_NOT_EXECUTED);
        assert(f->tx_calls == writes);
        for (size_t j = 0u; j < sizeof(f->identity); ++j) {
            assert(!f->identity[j]);
        }
        f->h.config.workspace.command.capacity = capacity;
    }
    wifi_wire(f, "", "");
}

static void wifi_ap_case(fixture_t *f, size_t rx, size_t tx)
{
    uint8_t password[] = "12345678";
    const esp8266_softap_config_t config = {
        .ssid = {(const uint8_t *)"a,b\"c\\d", 7u},
        .password = {password, sizeof(password) - 1u},
        .auth_mode = ESP8266_AUTH_WPA2_PSK, .max_stations = 10u,
        .channel = 11u, .hidden = true
    };
    esp8266_transaction_id_t id = 99u;
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) ==
        ESP8266_ERROR_INVALID_STATE && id == 99u);
    wifi_wire(f, "AT+CWMODE=2\r\n", "OK\r\n");
    assert(esp8266_wifi_set_mode(&f->h, ESP8266_WIFI_MODE_SOFTAP, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ap == ESP8266_AP_STATE_UNKNOWN);
    const unsigned int before = f->tx_calls;
    id = 99u;
    for (unsigned int i = 0u; i < 9u; ++i) {
        esp8266_softap_config_t bad = config;
        switch (i) {
        case 0u: bad.channel = 0u; break;
        case 1u: bad.channel = 12u; break;
        case 2u: bad.max_stations = 0u; break;
        case 3u: bad.max_stations = 11u; break;
        case 4u: bad.ssid.length = 0u; break;
        case 5u: bad.password.length = 7u; break;
        case 6u: bad.auth_mode = ESP8266_AUTH_OPEN; break;
        case 7u: bad.password = (esp8266_const_buffer_t){(const uint8_t *)"1234567\r", 8u}; break;
        default: bad.auth_mode = ESP8266_AUTH_WEP; break;
        }
        assert(esp8266_wifi_configure_ap(&f->h, &bad, &id) ==
            (i == 8u ? ESP8266_ERROR_UNSUPPORTED : ESP8266_ERROR_INVALID_ARG) && id == 99u);
    }
    assert(f->tx_calls == before);
    /* The shared admission descriptor must not expose credentials or
     * mutate the instance when timeout or storage validation fails late. */
    const uint32_t tx_ms = f->h.config.timeouts.tx_ms;
    f->h.config.timeouts.tx_ms = 0u;
    uint8_t snapshot[sizeof(*f)];
    memcpy(snapshot, f, sizeof(*f));
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) ==
        ESP8266_ERROR_INVALID_ARG && id == 99u);
    assert(!memcmp(snapshot, f, sizeof(*f)));
    assert(!memcmp(password, "12345678", sizeof(password)));
    f->h.config.timeouts.tx_ms = tx_ms;
    const size_t capacity = f->h.config.workspace.command.capacity;
    f->h.config.workspace.command.capacity = 16u;
    memcpy(snapshot, f, sizeof(*f));
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) ==
        ESP8266_ERROR_BUFFER_OVERFLOW && id == 99u);
    assert(!memcmp(snapshot, f, sizeof(*f)));
    assert(!memcmp(password, "12345678", sizeof(password)));
    f->h.config.workspace.command.capacity = capacity;
    const char *wire = "AT+CWSAP=\"a\\,b\\\"c\\\\d\",\"12345678\",11,3,10,1\r\n";
    wifi_wire(f, wire, "ERROR\r\n");
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE);
    assert(f->h.wifi.ap == ESP8266_AP_STATE_UNKNOWN);
    wifi_wire(f, wire, "OK\r\n");
    assert(esp8266_wifi_configure_ap(&f->h, &config, &id) == ESP8266_PENDING);
    memset(password, 'x', sizeof(password) - 1u);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ap == ESP8266_AP_STATE_ACTIVE);
    for (size_t i = 0u; i < sizeof(f->identity); ++i) {
        assert(!f->identity[i]);
    }
    const esp8266_softap_config_t open = {
        .ssid = {(const uint8_t *)"test", 4u}, .auth_mode = ESP8266_AUTH_OPEN,
        .max_stations = 1u, .channel = 1u
    };
    wifi_wire(f, "AT+CWSAP=\"test\",\"\",1,0,1,0\r\n", "OK\r\n");
    assert(esp8266_wifi_configure_ap(&f->h, &open, &id) == ESP8266_PENDING);
    assert(esp8266_cancel(&f->h, id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).outcome == ESP8266_OUTCOME_NOT_EXECUTED);
    assert(f->h.wifi.ap == ESP8266_AP_STATE_ACTIVE && !f->written);
    for (size_t i = 0u; i < sizeof(f->identity); ++i) {
        assert(!f->identity[i]);
    }
    assert(esp8266_wifi_configure_ap(&f->h, &open, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    assert(f->h.wifi.ap == ESP8266_AP_STATE_ACTIVE);
    wifi_ap_credential_bounds(f, rx, tx);
}
#endif

#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
/* Rebootstrap for every negative wire case; never reuse an uncertain session. */
static void wifi_regression_setup(fixture_t *f, esp8266_wifi_mode_t mode,
                                  size_t rx, size_t tx)
{
    setup_policy(f, 8u, ESP8266_RECOVERY_RESET, UINT32_MAX - 100u,
                 false, NULL, 0u, 1u, 0u);
    lifecycle_ready(f, rx, tx);
    esp8266_transaction_id_t id = 0u;
    wifi_wire(f, "AT+SYSSTORE=0\r\n", "OK\r\n");
    assert(esp8266_wifi_prepare_volatile(&f->h, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
    wifi_wire(f, mode == ESP8266_WIFI_MODE_STATION ? "AT+CWMODE=1,0\r\n" :
        "AT+CWMODE=2\r\n", "OK\r\n");
    assert(esp8266_wifi_set_mode(&f->h, mode, &id) == ESP8266_PENDING);
    assert(wifi_result(f, rx, tx, id).status == ESP8266_OK);
}

static void wifi_failure_result(fixture_t *f, size_t rx, size_t tx,
                                esp8266_transaction_id_t id, esp8266_status_t expected)
{
    for (size_t i = 0u; i < 200u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t status = step(f, rx, tx, 0u);
        assert(status == ESP8266_PENDING || status == ESP8266_OK || status == expected);
    }
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_OK && result.transaction_id == id);
    assert(result.status == expected && result.outcome == ESP8266_OUTCOME_UNKNOWN);
    assert(!result.interface_ipv4_valid && !result.interface_mac_valid);
#if ESP8266_ENABLE_WIFI_STA
    assert(!result.hostname_valid && f->h.wifi.ip_mode == ESP8266_IP_MODE_UNKNOWN);
#if ESP8266_ENABLE_DNS
    assert(!result.dns_valid);
#endif
#endif
#if ESP8266_ENABLE_WIFI_SCAN
    assert(!f->h.wifi.scan_prepared);
#endif
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    assert(!result.dhcp_state_valid && !result.dhcp_pool_valid);
#endif
#if ESP8266_ENABLE_WIFI_AP
    assert(!f->h.wifi.ap_ipv4_known && !f->h.wifi.ap_dhcp_known && !f->h.wifi.ap_lease_known);
#endif
    assert(!f->h.synchronized && !f->h.wifi.volatile_config);
    esp8266_snapshot_t snapshot;
    assert(esp8266_get_snapshot(&f->h, &snapshot) == ESP8266_OK);
    assert(!snapshot.network.configuration_valid &&
        snapshot.network.wifi_mode == ESP8266_WIFI_MODE_UNKNOWN &&
        snapshot.network.station_state == ESP8266_WIFI_STATE_UNKNOWN &&
        snapshot.network.ap_state == ESP8266_AP_STATE_UNKNOWN);
    id = 99u;
    assert(esp8266_wifi_prepare_volatile(&f->h, &id) != ESP8266_PENDING && id == 99u);
}

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
static void test_dhcp_station_listing(void)
{
    static const char first[] = "+CWLIF:192.168.9.10,02:01:02:03:04:05\r\n";
    static const char rows[] =
        "+CWLIF:192.168.9.10,02:01:02:03:04:05\r\n"
        "+CWLIF:\"192.168.9.20\",\"02:AA:BB:CC:DD:EE\"\r\nOK\r\n";
    const size_t total = sizeof(rows) - sizeof("OK\r\n");
    const size_t capacities[] = {1u, sizeof(first) - 2u, sizeof(first) - 1u,
        total - 1u, total, sizeof(rows)};
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            fixture_t f;
            wifi_regression_setup(&f, ESP8266_WIFI_MODE_SOFTAP, rx, tx);
            uint8_t storage[sizeof(rows) + 1u];
            esp8266_buffer_t buffer = {storage, sizeof(rows)};
            esp8266_transaction_id_t id = 99u;
            assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) ==
                ESP8266_ERROR_INVALID_STATE && id == 99u);
            wifi_wire(&f, "AT+CWDHCP?\r\n", "+CWDHCP:2\r\nOK\r\n");
            assert(esp8266_wifi_query_dhcp_server(&f.h, &id) == ESP8266_PENDING);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
            for (size_t i = 0u; i < sizeof(capacities) / sizeof(capacities[0]); ++i) {
                memset(storage, 0x5a, sizeof(storage));
                buffer.capacity = capacities[i];
                wifi_wire(&f, "AT+CWLIF\r\n", rows);
                assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) == ESP8266_PENDING);
                const esp8266_session_id_t session = f.h.session_id;
                for (size_t n = 0u; n < 200u &&
                        f.h.terminal.state != ESP8266_MAILBOX_PENDING; ++n) {
                    const esp8266_status_t status = step(&f, rx, tx, 0u);
                    assert(status == ESP8266_PENDING || status == ESP8266_OK);
                }
                assert(f.h.terminal.state == ESP8266_MAILBOX_PENDING);
                esp8266_transaction_id_t rejected = 99u;
                assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &rejected) ==
                    ESP8266_ERROR_BUSY && rejected == 99u);
                const esp8266_transaction_result_t r = wifi_result(&f, rx, tx, id);
                const size_t expected = buffer.capacity >= total ? total :
                    buffer.capacity >= sizeof(first) - 1u ? sizeof(first) - 1u : 0u;
                assert(r.status == ESP8266_OK && r.outcome == ESP8266_OUTCOME_SUCCEEDED &&
                    r.session_id == session && r.response_length == expected &&
                    r.response_truncated == (expected != total));
                assert(!r.interface_ipv4_valid && !r.interface_mac_valid &&
                    !r.dhcp_state_valid && !r.dhcp_pool_valid);
                assert(!memcmp(storage, rows, expected));
                for (size_t n = expected; n < sizeof(storage); ++n) {
                    assert(storage[n] == 0x5au);
                }
                const esp8266_const_buffer_t response = {storage, expected};
                esp8266_dhcp_station_t station;
                size_t at = 0u;
                if (expected) {
                    assert(esp8266_wifi_station_next(&response, &at, &station) == ESP8266_OK);
                    assert(at == sizeof(first) - 1u && station.address.bytes[3] == 10u &&
                        station.mac.bytes[5] == 5u);
                }
                if (expected == total) {
                    assert(esp8266_wifi_station_next(&response, &at, &station) == ESP8266_OK);
                    assert(station.address.bytes[3] == 20u && station.mac.bytes[5] == 0xeeu);
                }
                assert(esp8266_wifi_station_next(&response, &at, &station) == ESP8266_ERROR_NO_DATA);
                assert(at == expected && f.h.synchronized);
            }
            buffer.capacity = sizeof(rows);
            wifi_wire(&f, "AT+CWLIF\r\n", "OK\r\n");
            assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) == ESP8266_PENDING);
            esp8266_transaction_result_t result = wifi_result(&f, rx, tx, id);
            assert(result.status == ESP8266_OK && !result.response_length && !result.response_truncated);
            wifi_wire(&f, "AT+CWLIF\r\n", rows);
            assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) == ESP8266_PENDING);
            assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
            result = wifi_result(&f, rx, tx, id);
            assert(result.outcome == ESP8266_OUTCOME_NOT_EXECUTED &&
                !result.response_length && !f.written && f.h.synchronized);
            wifi_wire(&f, "AT+CWLIF\r\n", "ERROR\r\n");
            assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) == ESP8266_PENDING);
            result = wifi_result(&f, rx, tx, id);
            assert(result.status == ESP8266_ERROR_FIRMWARE && !result.response_length);
        }
    }

    static const char *const invalid[] = {
        "+CWLIF:192.168.9.256,02:01:02:03:04:05\r\nOK\r\n",
        "+CWLIF:224.1.1.1,02:01:02:03:04:05\r\nOK\r\n",
        "+CWLIF:192.168.9.10,01:01:02:03:04:05\r\nOK\r\n",
        "+CWLIF:192.168.9.10,00:00:00:00:00:00\r\nOK\r\n",
        "+CWLIF:192.168.9.10,02:01:02:03:04:0z\r\nOK\r\n",
        "+CWLIF:192.168.9.10,02:01:02:03:04:05,1\r\nOK\r\n",
        ("+CWLIF:192.168.9.10,02:01:02:03:04:05\r\n"
         "+CWLIF:192.168.9.20,00:00:00:00:00:00\r\nOK\r\n"),
        "", ""
    };
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
                fixture_t f;
                wifi_regression_setup(&f, ESP8266_WIFI_MODE_SOFTAP, rx, tx);
                esp8266_transaction_id_t id = 0u;
                wifi_wire(&f, "AT+CWDHCP?\r\n", "+CWDHCP:2\r\nOK\r\n");
                assert(esp8266_wifi_query_dhcp_server(&f.h, &id) == ESP8266_PENDING);
                assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
                uint8_t storage = 0x5au;
                esp8266_buffer_t buffer = {&storage, 1u};
                wifi_wire(&f, "AT+CWLIF\r\n", invalid[i]);
                assert(esp8266_wifi_list_dhcp_stations(&f.h, &buffer, &id) == ESP8266_PENDING);
                esp8266_status_t expected = ESP8266_ERROR_PROTOCOL;
                if (i == 7u) {
                    for (size_t n = 0u; n < 100u &&
                            f.h.transaction.state != ESP8266_TRANSACTION_WAIT_RESPONSE; ++n) {
                        assert(step(&f, rx, tx, 0u) == ESP8266_PENDING);
                    }
                    assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
                    f.now = f.h.transaction.phase_deadline_ms;
                    expected = ESP8266_ERROR_TIMEOUT;
                } else if (i == 8u) {
                    for (size_t n = 0u; n < 100u && !f.written; ++n) {
                        assert(step(&f, rx, 1u, 0u) == ESP8266_PENDING);
                    }
                    assert(f.written == 1u);
                    assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
                    expected = ESP8266_ERROR_CANCELED;
                }
                wifi_failure_result(&f, rx, tx, id, expected);
                assert(storage == 0x5au);
                if (i < 6u) {
                    const esp8266_const_buffer_t bad = {
                        (const uint8_t *)invalid[i], strlen(invalid[i])
                    };
                    esp8266_dhcp_station_t station;
                    memset(&station, 0x5a, sizeof(station));
                    uint8_t before[sizeof(station)];
                    memcpy(before, &station, sizeof(station));
                    size_t at = 0u;
                    assert(esp8266_wifi_station_next(&bad, &at, &station) == ESP8266_ERROR_PROTOCOL);
                    assert(!at && !memcmp(before, &station, sizeof(station)));
                }
            }
        }
    }
}

static void test_dhcp_pool_failures(void)
{
    static const char *const replies[] = {
        "OK\r\n",
        "+CWDHCPS:0,192.168.9.10,192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:2881,192.168.9.10,192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:9999999999,192.168.9.10,192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.20,192.168.9.10\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.10,192.168.10.20\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.0,192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.10,192.168.9.255\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.1,192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.10,192.168.9.256\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.10,192.168.9\r\nOK\r\n",
        "+CWDHCPS:1,\"192.168.9.10\",192.168.9.20\r\nOK\r\n",
        "+CWDHCPS:1,192.168.9.10,192.168.9.20,0\r\nOK\r\n",
        ("+CWDHCPS:1,192.168.9.10,192.168.9.20\r\n"
        "+CWDHCPS:1,192.168.9.10,192.168.9.20\r\nOK\r\n")
    };
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
                fixture_t f;
                wifi_regression_setup(&f, ESP8266_WIFI_MODE_SOFTAP, rx, tx);
                esp8266_transaction_id_t id = 99u;
                assert(esp8266_wifi_query_dhcp_pool(&f.h, &id) ==
                    ESP8266_ERROR_INVALID_STATE && id == 99u);
                wifi_wire(&f, "AT+CWDHCP?\r\n", "+CWDHCP:2\r\nOK\r\n");
                assert(esp8266_wifi_query_dhcp_server(&f.h, &id) == ESP8266_PENDING);
                assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
                id = 99u;
                assert(esp8266_wifi_query_dhcp_pool(&f.h, &id) ==
                    ESP8266_ERROR_INVALID_STATE && id == 99u);
                wifi_wire(&f, "AT+CIPAP?\r\n", "+CIPAP:ip:\"192.168.9.1\"\r\n"
                    "+CIPAP:gateway:\"192.168.9.1\"\r\n+CIPAP:netmask:\"255.255.255.0\"\r\nOK\r\n");
                assert(esp8266_wifi_qualify_ap_ipv4(&f.h, &id) == ESP8266_PENDING);
                assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
                wifi_wire(&f, "AT+CWDHCPS?\r\n", replies[i]);
                assert(esp8266_wifi_query_dhcp_pool(&f.h, &id) == ESP8266_PENDING);
                wifi_failure_result(&f, rx, tx, id, ESP8266_ERROR_PROTOCOL);
            }
        }
    }
}
#endif

static void test_wifi_query_failures(void)
{
    static const struct {
        esp8266_wifi_mode_t mode;
        esp8266_status_t (*query)(esp8266_handle_t *, esp8266_transaction_id_t *);
        const char *wire;
        const char *reply;
    } cases[] = {
#if ESP8266_ENABLE_WIFI_STA
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_qualify_sta_ipv4, "AT+CIPSTA?\r\n", "OK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_qualify_sta_ipv4, "AT+CIPSTA?\r\n",
            "+CIPSTA:ip:\"192.168.9.200\"\r\n+CIPSTA:ip:\"192.168.9.201\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_qualify_sta_ipv4, "AT+CIPSTA?\r\n",
            "+CIPSTA:ip:\"192.168.9.256\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_qualify_sta_ipv4, "AT+CIPSTA?\r\n",
            "+CIPSTA:ip:\"192.168.9.200\"\r\nWIFI DISCONNECT\r\n"
            "+CIPSTA:gateway:\"192.168.9.1\"\r\n+CIPSTA:netmask:\"255.255.255.0\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_qualify_sta_ipv4, "AT+CIPSTA?\r\n",
            "+CIPAP:ip:\"192.168.9.1\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_sta_mac, "AT+CIPSTAMAC?\r\n",
            "+CIPAPMAC:\"02:01:02:03:04:05\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_sta_mac, "AT+CIPSTAMAC?\r\n",
            "+CIPSTAMAC:\"01:02:03:04:05:06\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_sta_mac, "AT+CIPSTAMAC?\r\n",
            "+CIPSTAMAC:\"02:01:02:03:04:05\"\r\n+CIPSTAMAC:\"02:01:02:03:04:06\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_hostname, "AT+CWHOSTNAME?\r\n", "OK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_hostname, "AT+CWHOSTNAME?\r\n",
            "+CWHOSTNAME:node-1\r\n+CWHOSTNAME:node-2\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_hostname, "AT+CWHOSTNAME?\r\n",
            "+CWHOSTNAME:\"node,1\"\r\nOK\r\n"},
#if ESP8266_ENABLE_DNS
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_dns, "AT+CIPDNS?\r\n", "OK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_dns, "AT+CIPDNS?\r\n",
            "+CIPDNS:2,\"192.0.2.1\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_dns, "AT+CIPDNS?\r\n",
            "+CIPDNS:1,\"192.0.2.1\"\r\n+CIPDNS:0\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_STATION, esp8266_wifi_query_dns, "AT+CIPDNS?\r\n",
            "+CIPDNS:1,\"192.0.2.1\",\"192.0.2.2\",\"192.0.2.3\",\"192.0.2.4\"\r\nOK\r\n"},
#endif
#endif
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n", "OK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n",
            "+CWDHCP:2\r\n+CWDHCP:3\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n",
            "+CWDHCP:4\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n",
            "+CWDHCP:02\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n",
            "+CWDHCP:\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_dhcp_server, "AT+CWDHCP?\r\n",
            "+CWDHCP:2,1\r\nOK\r\n"},
#endif
#if ESP8266_ENABLE_WIFI_AP
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_qualify_ap_ipv4, "AT+CIPAP?\r\n",
            "+CIPAP:ip:\"192.168.9.1\"\r\n+CIPAP:gateway:\"192.168.9.1\"\r\n"
            "+CIPAP:netmask:\"255.0.255.0\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_qualify_ap_ipv4, "AT+CIPAP?\r\n",
            "+CIPSTA:ip:\"192.168.9.1\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_ap_mac, "AT+CIPAPMAC?\r\n",
            "+CIPSTAMAC:\"02:01:02:03:04:05\"\r\nOK\r\n"},
        {ESP8266_WIFI_MODE_SOFTAP, esp8266_wifi_query_ap_mac, "AT+CIPAPMAC?\r\n",
            "+CIPAPMAC:\"00:00:00:00:00:00\"\r\nOK\r\n"},
#endif
    };
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
                fixture_t f;
                wifi_regression_setup(&f, cases[i].mode, rx, tx);
                wifi_wire(&f, cases[i].wire, cases[i].reply);
                esp8266_transaction_id_t id = 0u;
                assert(cases[i].query(&f.h, &id) == ESP8266_PENDING);
                wifi_failure_result(&f, rx, tx, id, ESP8266_ERROR_PROTOCOL);
            }
        }
    }
}

#if ESP8266_ENABLE_WIFI_STA
static void test_wifi_join_failures(void)
{
    const esp8266_station_config_t config = {
        .ssid = {(const uint8_t *)"test", 4u},
        .password = {(const uint8_t *)"12345678", 8u}
    };
    static const char *const replies[] = {
        "OK\r\n", "WIFI GOT IP\r\nOK\r\n",
        "WIFI CONNECTED\r\nWIFI GOT IP\r\nWIFI DISCONNECT\r\nOK\r\n",
        "+CWJAP:2\r\nWIFI CONNECTED\r\nWIFI GOT IP\r\nOK\r\n",
        "", ""
    };
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
                fixture_t f;
                wifi_regression_setup(&f, ESP8266_WIFI_MODE_STATION, rx, tx);
                wifi_wire(&f, "AT+CWJAP=\"test\",\"12345678\"\r\n", replies[i]);
                esp8266_transaction_id_t id = 0u;
                assert(esp8266_wifi_join(&f.h, &config, &id) == ESP8266_PENDING);
                esp8266_status_t expected = ESP8266_ERROR_PROTOCOL;
                if (i == 4u) {
                    for (size_t n = 0u; n < 100u &&
                         f.h.transaction.state != ESP8266_TRANSACTION_WAIT_RESPONSE; ++n) {
                        assert(step(&f, rx, tx, 0u) == ESP8266_PENDING);
                    }
                    assert(f.h.transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE);
                    f.now = f.h.transaction.phase_deadline_ms;
                    expected = ESP8266_ERROR_TIMEOUT;
                } else if (i == 5u) {
                    for (size_t n = 0u; n < 100u && !f.written; ++n) {
                        assert(step(&f, rx, 1u, 0u) == ESP8266_PENDING);
                    }
                    assert(f.written == 1u);
                    assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
                    expected = ESP8266_ERROR_CANCELED;
                }
                wifi_failure_result(&f, rx, tx, id, expected);
                for (size_t n = 0u; n < sizeof(f.identity); ++n) {
                    assert(!f.identity[n]);
                }
                if (i == 5u) {
                    assert(f.written == 1u);
                }
            }
        }
    }
}
#endif

#if ESP8266_ENABLE_WIFI_STA && ESP8266_ENABLE_WIFI_SCAN
static void test_wifi_scan_failure_after_overflow(void)
{
    for (size_t rx = 1u; rx <= 4u; rx += 3u) {
        for (size_t tx = 1u; tx <= 4u; tx += 3u) {
            fixture_t f;
            wifi_regression_setup(&f, ESP8266_WIFI_MODE_STATION, rx, tx);
            esp8266_transaction_id_t id = 0u;
            wifi_wire(&f, "AT+CWLAPOPT=1,31,-100,65535\r\n", "OK\r\n");
            assert(esp8266_wifi_prepare_scan(&f.h, &id) == ESP8266_PENDING);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
            uint8_t byte = 0xa5u;
            esp8266_buffer_t response = {&byte, 1u};
            wifi_wire(&f, "AT+CWLAP\r\n",
                "+CWLAP:(0,\"test\",-40,\"02:01:02:03:04:05\",1)\r\n"
                "+CWLAP:(0,\"bad\",-40,\"02:01:02:03:04:05\",15)\r\nOK\r\n");
            assert(esp8266_wifi_scan(&f.h, &response, &id) == ESP8266_PENDING);
            wifi_failure_result(&f, rx, tx, id, ESP8266_ERROR_PROTOCOL);
            assert(byte == 0xa5u);
        }
    }
}
#endif
#endif

static void test_wifi_mode(void)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            fixture_t f;
            setup_policy(&f, 8u, ESP8266_RECOVERY_RESET, UINT32_MAX - 100u,
                         false, NULL, 0u, 1u, 0u);
            lifecycle_ready(&f, rx, tx);
            assert(!f.h.wifi.volatile_config && f.h.wifi.mode == ESP8266_WIFI_MODE_UNKNOWN);
            esp8266_transaction_id_t id = 99u;
            assert(esp8266_wifi_set_mode(&f.h, ESP8266_WIFI_MODE_DISABLED, &id) ==
                ESP8266_ERROR_INVALID_STATE && id == 99u);
            wifi_wire(&f, "AT+SYSSTORE=0\r\n", "ERROR\r\n");
            assert(esp8266_wifi_prepare_volatile(&f.h, &id) == ESP8266_PENDING);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_ERROR_FIRMWARE);
            assert(!f.h.wifi.volatile_config);
            wifi_wire(&f, "AT+SYSSTORE=0\r\n", "OK\r\n");
            assert(esp8266_wifi_prepare_volatile(&f.h, &id) == ESP8266_PENDING);
            assert(!f.h.wifi.volatile_config);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
            assert(f.h.wifi.volatile_config);
#if ESP8266_ENABLE_WIFI_STA
            wifi_wire(&f, "AT+CWMODE=1,0\r\n", "OK\r\n");
            assert(esp8266_wifi_set_mode(&f.h, ESP8266_WIFI_MODE_STATION, &id) == ESP8266_PENDING);
            assert(f.h.wifi.mode == ESP8266_WIFI_MODE_UNKNOWN);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
            assert(f.h.wifi.mode == ESP8266_WIFI_MODE_STATION);
            assert(f.h.firmware_caps.supported & ESP8266_FW_WIFI_STA);
            wifi_join_case(&f, rx, tx);
            wifi_ipv4_case(&f, rx, tx);
            wifi_sta_query_case(&f, rx, tx);
            wifi_hostname_case(&f, rx, tx);
#if ESP8266_ENABLE_DNS
            wifi_dns_case(&f, rx, tx);
#endif
#if ESP8266_ENABLE_WIFI_SCAN
            wifi_scan_case(&f, rx, tx);
#endif
#endif
#if ESP8266_ENABLE_WIFI_AP
            wifi_ap_case(&f, rx, tx);
            wifi_dhcp_server_case(&f, rx, tx);
#endif
            wifi_wire(&f, "AT+CWMODE=0\r\n", "OK\r\n");
            assert(esp8266_wifi_set_mode(&f.h, ESP8266_WIFI_MODE_DISABLED, &id) == ESP8266_PENDING);
            assert(wifi_result(&f, rx, tx, id).status == ESP8266_OK);
            assert(f.h.wifi.mode == ESP8266_WIFI_MODE_DISABLED &&
                f.h.wifi.station == ESP8266_WIFI_STATE_DISABLED);
            wifi_wire(&f, "AT+SYSSTORE=0\r\n", "OK\r\n");
            assert(esp8266_wifi_prepare_volatile(&f.h, &id) == ESP8266_PENDING);
            assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
            assert(wifi_result(&f, rx, tx, id).outcome == ESP8266_OUTCOME_NOT_EXECUTED);
            assert(f.h.wifi.volatile_config);
        }
    }
}
#endif

#if ESP8266_ENABLE_NETWORK
static void net_setup(fixture_t *f, esp8266_time_t now, size_t rx, size_t tx)
{
    setup_policy(f, ESP8266_ENABLE_CUSTOM_AT ? 5u : 6u, ESP8266_RECOVERY_RESET, now, false, NULL, 0u, 1u, 0u);
    lifecycle_ready(f, rx, tx);
    assert(f->h.network.mode == ESP8266_CONNECTION_MODE_UNKNOWN);
    assert(f->h.network.rx_mode == ESP8266_RX_MODE_UNKNOWN);
    assert(!f->h.network.table_valid && !f->h.network.remote_info_known);
    assert(!(f->h.firmware_caps.known &
        (ESP8266_FW_ACTIVE_RX | ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_PASSIVE_RX_TCP)));
}

static esp8266_status_t net_command(fixture_t *f, const char *wire, const char *reply,
                                   uint32_t effects, size_t rx, size_t tx)
{
    f->net_wire = wire;
    f->net_reply = reply;
    f->written = f->read_offset = f->read_length = 0u;
    esp8266_transaction_id_t id = 0u;
    esp8266_status_t admitted;
#if ESP8266_ENABLE_CUSTOM_AT
    if (f->h.config.features & ESP8266_FEATURE_CUSTOM_AT) {
        const esp8266_command_t cmd = {
            .command = {(const uint8_t *)wire, strlen(wire) - 2u}, .effects = effects
        };
        admitted = esp8266_submit(&f->h, &cmd, &id);
    } else
#endif
    {
        (void)effects;
        if (!strcmp(wire, "AT+CIPMUX?\r\n")) {
            admitted = esp8266_qualify_network(&f->h, ESP8266_NETWORK_PROBE_MUX, &id);
        } else if (!strcmp(wire, "AT+CIPRECVMODE?\r\n")) {
            admitted = esp8266_qualify_network(&f->h, ESP8266_NETWORK_PROBE_RX_MODE, &id);
        } else if (!strcmp(wire, "AT+CIPSTATE?\r\n")) {
            admitted = esp8266_qualify_network(&f->h, ESP8266_NETWORK_PROBE_EMPTY_TABLE, &id);
        } else if (!strcmp(wire, "AT+CIPDINFO=1\r\n")) {
            admitted = esp8266_qualify_network(&f->h, ESP8266_NETWORK_PROBE_DINFO_ON, &id);
        } else {
            assert(!strcmp(wire, "AT+CIPDINFO=0\r\n"));
            admitted = esp8266_qualify_network(&f->h, ESP8266_NETWORK_PROBE_DINFO_OFF, &id);
        }
    }
    if (admitted != ESP8266_PENDING) {
        return admitted;
    }
    const esp8266_network_context_t before = f->h.network;
    const uint32_t prior_caps = f->h.firmware_caps.known;
    for (unsigned int i = 0u; i < 120u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t s = step(f, rx, tx, 0u);
        if (s != ESP8266_OK && s != ESP8266_PENDING) {
            assert(f->h.state == ESP8266_STATE_FAULT);
            break;
        }
        if (f->h.terminal.state == ESP8266_MAILBOX_RESERVED) {
            assert(f->h.network.mode == before.mode && f->h.network.rx_mode == before.rx_mode);
            assert(f->h.network.remote_info_known == before.remote_info_known);
            assert(f->h.network.remote_info == before.remote_info);
            assert(f->h.firmware_caps.known == prior_caps);
        }
    }
    assert(f->h.terminal.state == ESP8266_MAILBOX_PENDING);
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_OK && result.transaction_id == id);
    if (f->h.state == ESP8266_STATE_READY) {
        assert(step(f, rx, tx, 0u) == ESP8266_OK && !f->h.tx_quiescence_required);
    }
    return result.status;
}

static void test_network_qualification(void)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int variant = 0u; variant < 2u; ++variant) {
                fixture_t f;
                net_setup(&f, variant ? UINT32_MAX - 100u : 7u, rx, tx);
                assert(net_command(&f, "AT+CIPDINFO=0\r\n", "OK\r\n",
                    ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_ERROR_UNSUPPORTED);
                assert(!f.written);
                assert(net_command(&f, "AT+CIPMUX?\r\n", variant ? "+CIPMUX:1\r\nOK\r\n" :
                    "+CIPMUX:0\r\nOK\r\n", 0u, rx, tx) == ESP8266_OK);
                assert(f.h.network.mode == (variant ? ESP8266_CONNECTION_MODE_MULTIPLE :
                    ESP8266_CONNECTION_MODE_SINGLE));
                assert(net_command(&f, "AT+CIPRECVMODE?\r\n", variant ? "+CIPRECVMODE:1\r\nOK\r\n" :
                    "+CIPRECVMODE:0\r\nOK\r\n", 0u, rx, tx) == ESP8266_OK);
                assert(f.h.network.rx_mode == (variant ? ESP8266_RX_MODE_PASSIVE : ESP8266_RX_MODE_ACTIVE));
                assert(f.h.firmware_caps.supported & (variant ? ESP8266_FW_PASSIVE_RX_TCP : ESP8266_FW_ACTIVE_RX));
                assert(!f.h.network.table_valid && !f.h.network.remote_info_known);
                assert(net_command(&f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, rx, tx) == ESP8266_OK);
                assert(f.h.network.table_valid && !f.h.network.remote_info_known);
                assert(net_command(&f, "AT+CIPDINFO=0\r\n", "OK\r\n",
                    ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_OK);
                assert(f.h.network.remote_info_known && !f.h.network.remote_info);
                assert(f.h.network.table_valid && f.h.session_id == 1u);
            }
        }
    }

    fixture_t f;
    net_setup(&f, 0u, 4u, 4u);
    assert(net_command(&f, "AT+CIPSTATE?\r\n",
        "+CIPSTATE:0,\"TCP\",\"192.0.2.1\",80,1234,0\r\nOK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(!f.h.network.table_valid && !f.links[0].handle.generation);
    assert(net_command(&f, "AT+CIPSTATE?\r\n", "WIFI CONNECTED\r\nOK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(!f.h.network.table_valid);
    assert(net_command(&f, "AT+CIPMUX?\r\n", "ERROR\r\n", 0u, 4u, 4u) == ESP8266_ERROR_FIRMWARE);
    assert(f.h.network.mode == ESP8266_CONNECTION_MODE_UNKNOWN);
    assert(net_command(&f, "AT+CIPMUX?\r\n", "OK\r\n", 0u, 4u, 4u) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.state == ESP8266_STATE_FAULT);

    net_setup(&f, 0u, 4u, 4u);
    assert(net_command(&f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:0\r\n+CIPRECVMODE:1\r\nOK\r\n",
        0u, 4u, 4u) == ESP8266_ERROR_PROTOCOL);
    assert(f.h.state == ESP8266_STATE_FAULT);
    assert(!(f.h.firmware_caps.known & ESP8266_FW_ACTIVE_RX));

    net_setup(&f, 0u, 4u, 4u);
    assert(net_command(&f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(&f, "AT+CIPDINFO=0\r\n", "ERROR\r\n", ESP8266_AT_EFFECT_PARSER,
        4u, 4u) == ESP8266_ERROR_FIRMWARE);
    assert(!f.h.network.remote_info_known);
}
#if ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
#if ESP8266_ENABLE_TCP_CLIENT
static void net_socket_setup(fixture_t *f, bool multi, size_t rx, size_t tx, uint32_t now)
{
    net_setup(f, now, rx, tx);
    assert(net_command(f, "AT+CIPMUX?\r\n", multi ? "+CIPMUX:1\r\nOK\r\n" :
        "+CIPMUX:0\r\nOK\r\n", 0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:0\r\nOK\r\n",
        0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPDINFO=0\r\n", "OK\r\n",
        ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_OK);
}

#endif

#if ESP8266_ENABLE_TCP_SERVER
/* Exercise parent publication with real admission, followed by the existing
 * physical reset/bootstrap executor. Only the port and profile are synthetic.
 */
static void server_public_setup_mode(fixture_t *f, esp8266_time_t now, unsigned int owner)
{
    setup(f, owner, ESP8266_RECOVERY_RESET, now, false);
    assert(f->h.config.features & ESP8266_FEATURE_TCP_SERVER);
    lifecycle_ready(f, 4u, 4u);
    assert(net_command(f, "AT+CIPMUX?\r\n", "+CIPMUX:1\r\nOK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:0\r\nOK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPDINFO=0\r\n", "OK\r\n", ESP8266_AT_EFFECT_PARSER, 4u, 4u) == ESP8266_OK);
}

static void server_public_setup(fixture_t *f, esp8266_time_t now)
{
    server_public_setup_mode(f, now, 9u);
}

#if !ESP8266_ENABLE_PASSIVE_RX
/* A qualified active network must reject unsolicited passive wire records. */
static void test_server_passive_disabled(void)
{
    static const char *const wires[] = {
        "+CIPRECVDATA:4,OK\r\nOK\r\n", "+IPD,1,4\r\nOK\r\n"
    };
    for (size_t i = 0u; i < sizeof(wires) / sizeof(wires[0]); ++i) {
        for (size_t rx = 1u; rx <= 4u; ++rx) {
            fixture_t f;
            server_public_setup(&f, 7u);
            assert(f.h.network.table_valid && f.h.network.rx_mode == ESP8266_RX_MODE_ACTIVE);
            enqueue_text(&f, wires[i]);
            for (size_t j = 0u; j < 64u && f.h.state == ESP8266_STATE_READY; ++j) {
                (void)step(&f, rx, 4u, 0u);
            }
            assert(f.h.state == ESP8266_STATE_FAULT && f.h.fault.latched);
            assert(f.h.fault.source == ESP8266_ERROR_SOURCE_PARSER);
            assert(f.h.fault.status == (i == 0u ? ESP8266_ERROR_PROTOCOL : ESP8266_ERROR_PARSER));
            assert(!f.h.network.table_valid);
            for (size_t k = 0u; k < 2u; ++k) {
                assert(!f.links[k].buffered_rx_bytes && !f.links[k].firmware_pending_rx_bytes);
            }
        }
    }
}
#endif

static void test_server_recovery_result(void)
{
    static const char *const wires[] = {
        "AT+CIPSERVER?\r\n", "AT+CIPSERVERMAXCONN=2\r\n",
        "AT+CIPSERVER=1,8080\r\n", "AT+CIPSTO=60\r\n"
    };
    static const char *const replies[] = {
        "+CIPSERVER:0\r\nOK\r\n", "OK\r\n", "OK\r\n", "OK\r\n"
    };
    static const esp8266_server_phase_t phases[] = {
        ESP8266_SERVER_QUERY, ESP8266_SERVER_LIMIT,
        ESP8266_SERVER_START, ESP8266_SERVER_TIMEOUT
    };
    const esp8266_server_start_request_t request = {
        .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
        .timeout_s = 60u, .overall_ms = 500u
    };
    for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
        for (unsigned int stage = 0u; stage < 3u; ++stage) {
            fixture_t f;
            server_public_setup(&f, wrap ? UINT32_MAX - 100u : 7u);
            const esp8266_session_id_t session = f.h.session_id;
            const esp8266_transaction_id_t first = f.h.next_transaction_id;
            esp8266_transaction_id_t parent = 0u;
            assert(esp8266_server_start(&f.h, &request, &parent) == ESP8266_PENDING);
            assert(parent == first);
            if (stage == 1u) {
                f.net_wire = wires[0];
                f.net_reply = replies[0];
                f.written = f.read_offset = f.read_length = 0u;
                assert(step(&f, 4u, 4u, 0u) == ESP8266_PENDING);
                assert(f.h.transaction.server_child && !f.h.transaction.wire_exposed);
                assert(step(&f, 4u, 1u, 0u) == ESP8266_PENDING);
                assert(f.h.transaction.wire_exposed && f.written == 1u);
            } else if (stage == 2u) {
                for (size_t j = 0u; j < sizeof(wires) / sizeof(wires[0]); ++j) {
                    f.net_wire = wires[j];
                    f.net_reply = replies[j];
                    f.written = f.read_offset = f.read_length = 0u;
                    assert(f.h.network.server.phase == phases[j]);
                    for (unsigned int i = 0u; i < 100u &&
                         f.h.network.server.phase == phases[j]; ++i) {
                        const esp8266_status_t status = step(&f, 4u, 4u, 0u);
                        assert(status == ESP8266_OK || status == ESP8266_PENDING);
                    }
                    assert(f.h.network.server.phase != phases[j]);
                    assert(f.written == strlen(wires[j]) && f.read_offset == f.read_length);
                    assert(f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
                }
                assert(f.h.network.server.phase == ESP8266_SERVER_LISTENING);
                assert(f.h.server_result.pending && f.h.server_result.status == ESP8266_OK);
            }
            f.faults = ESP8266_RX_OVERRUN;
            assert(step(&f, 0u, 4u, 0u) == ESP8266_ERROR_DATA_LOSS);
            assert(f.h.state == ESP8266_STATE_FAULT && f.h.session_id == session);
            assert(!f.h.network.server.session_id && f.h.terminal.state == ESP8266_MAILBOX_EMPTY);
            const esp8266_status_t expected = stage == 2u ? ESP8266_OK : ESP8266_ERROR_DATA_LOSS;
            const esp8266_outcome_t outcome = stage == 2u ?
                ESP8266_OUTCOME_SUCCEEDED : ESP8266_OUTCOME_UNKNOWN;
            assert(f.h.server_result.pending && f.h.server_result.status == expected);
            assert(f.h.server_result.outcome == outcome);
            f.faults = 0u;
            f.public_command = false;
            f.net_wire = NULL;
            f.net_reply = NULL;
            f.written = f.read_offset = f.read_length = 0u;
            assert(esp8266_recover(&f.h) == ESP8266_PENDING);
            lifecycle_ready(&f, 4u, 4u);
            assert(f.h.session_id == session + 1u && f.h.fault.valid && !f.h.fault.latched);
            assert(!f.h.network.server.session_id && !f.h.network.table_valid);
            assert(esp8266_server_start(&f.h, &request, &parent) == ESP8266_ERROR_BUSY);
            esp8266_server_result_t result;
            assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.session_id == session && result.parent_id == first &&
                result.first_child_id == first + 1u);
            assert(result.status == expected && result.outcome == outcome && !result.stopping);
            assert(esp8266_server_take_result(&f.h, &result) == ESP8266_ERROR_NO_DATA);
            assert(result.session_id == session && result.status == expected);
            assert(esp8266_deinit(&f.h) == ESP8266_OK);
        }
    }
}
#endif


#endif
#if (ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)) || ESP8266_ENABLE_UDP
static void socket_wire(fixture_t *f, const char *wire, const char *reply)
{
    f->net_wire = wire;
    f->net_reply = reply;
    f->written = f->read_offset = f->read_length = 0u;
}

static esp8266_transaction_result_t socket_result(fixture_t *f, size_t rx, size_t tx,
                                                   esp8266_transaction_id_t id)
{
    for (size_t i = 0u; i < 200u && f->h.terminal.state != ESP8266_MAILBOX_PENDING; ++i) {
        const esp8266_status_t s = step(f, rx, tx, 0u);
        if (s != ESP8266_OK && s != ESP8266_PENDING) {
            assert(f->h.state == ESP8266_STATE_FAULT);
            break;
        }
    }
    esp8266_transaction_result_t result;
    assert(esp8266_take_result(&f->h, &result) == ESP8266_OK && result.transaction_id == id);
    if (f->h.state == ESP8266_STATE_READY) {
        assert(step(f, rx, tx, 0u) == ESP8266_OK && !f->h.tx_quiescence_required);
    }
    return result;
}


#endif
#if ESP8266_ENABLE_UDP
#if ESP8266_ENABLE_TX_STREAM
static esp8266_status_t udp_provider(void *context, uint32_t offset,
                                      esp8266_buffer_t *destination, size_t *written)
{
    (void)context;
    static const uint8_t bytes[] = "abc";
    assert(offset < sizeof(bytes) - 1u);
    const size_t remaining = sizeof(bytes) - 1u - (size_t)offset;
    *written = destination->capacity < remaining ? destination->capacity : remaining;
    memcpy(destination->data, bytes + (size_t)offset, *written);
    return ESP8266_OK;
}
#endif

static void udp_send_case(fixture_t *f, const esp8266_connection_handle_t *connection,
                          bool multi, size_t rx, size_t tx, esp8266_tx_mode_t mode)
{
    uint8_t payload[] = "abc";
    esp8266_datagram_send_t request = {
        .send = {.connection = connection, .payload = {payload, sizeof(payload) - 1u},
                 .tx_mode = mode}
    };
#if ESP8266_ENABLE_TX_STREAM
    if (mode == ESP8266_TX_STREAM) {
        request.send.payload = (esp8266_const_buffer_t){0};
        request.send.provider = udp_provider;
        request.send.stream_length = 3u;
    }
#endif
    esp8266_transaction_id_t id = 99u;
    request.remote_valid = true;
    assert(esp8266_send_datagram(&f->h, &request, &id) ==
        ESP8266_ERROR_UNSUPPORTED && id == 99u);
    request.remote_valid = false;
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
    assert(esp8266_send(&f->h, &request.send, &id) ==
        ESP8266_ERROR_UNSUPPORTED && id == 99u);
#endif
    socket_wire(f, multi ? "AT+CIPSEND=0,3\r\n" : "AT+CIPSEND=3\r\n", "OK\r\n>");
    assert(esp8266_send_datagram(&f->h, &request, &id) == ESP8266_PENDING);
    if (mode == ESP8266_TX_COPY) {
        memset(payload, 'z', sizeof(payload) - 1u);
    }
    for (size_t i = 0u; i < 100u && f->h.transaction.state != ESP8266_TRANSACTION_PAYLOAD_TX; ++i) {
        assert(step(f, rx, tx, 0u) == ESP8266_PENDING);
    }
    assert(f->h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX &&
        !f->h.transaction.payload_offset);
    socket_wire(f, "abc", "SEND OK\r\n");
    const esp8266_transaction_result_t result = socket_result(f, rx, tx, id);
    assert(result.status == ESP8266_OK && result.bytes_accepted == 3u &&
        result.bytes_confirmed_valid && result.bytes_confirmed == 3u);
}

/* Each negative case starts with a new qualified session and a typed UDP socket. */
static void udp_failure_setup(fixture_t *f, bool multi, uint32_t now,
                              esp8266_connection_handle_t *connection)
{
    setup_policy(f, 7u, ESP8266_RECOVERY_RESET, now, false, NULL, 0u, 1u, 0u);
    lifecycle_ready(f, 4u, 4u);
    assert(net_command(f, "AT+CIPMUX?\r\n", multi ? "+CIPMUX:1\r\nOK\r\n" :
        "+CIPMUX:0\r\nOK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:0\r\nOK\r\n",
        0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    assert(net_command(f, "AT+CIPDINFO=0\r\n", "OK\r\n",
        ESP8266_AT_EFFECT_PARSER, 4u, 4u) == ESP8266_OK);
    const esp8266_connect_request_t request = {
        .transport = ESP8266_TRANSPORT_UDP,
        .remote = {.hostname = {(const uint8_t *)"192.0.2.9", 9u},
                   .family = ESP8266_IP_V4, .port = 9000u}
    };
    socket_wire(f, multi ? "AT+CIPSTART=0,\"UDP\",\"192.0.2.9\",9000\r\n" :
        "AT+CIPSTART=\"UDP\",\"192.0.2.9\",9000\r\n",
        multi ? "0,CONNECT\r\nOK\r\n" : "CONNECT\r\nOK\r\n");
    esp8266_transaction_id_t id = 0u;
#if !ESP8266_ENABLE_TCP_CLIENT
    esp8266_connect_request_t rejected = request;
    rejected.transport = ESP8266_TRANSPORT_TCP;
    assert(esp8266_connect(&f->h, &rejected, &id) == ESP8266_ERROR_UNSUPPORTED);
    assert(!id && !f->written && f->h.terminal.state == ESP8266_MAILBOX_EMPTY);
#endif
    assert(esp8266_connect(&f->h, &request, &id) == ESP8266_PENDING);
    const esp8266_transaction_result_t r = socket_result(f, 4u, 4u, id);
    assert(r.status == ESP8266_OK && r.connection_valid);
    *connection = r.connection;
}

/* Advance to a phase without allowing an unbounded loop or extra TX. */
static void udp_wait_phase(fixture_t *f, esp8266_transaction_state_t phase)
{
    for (size_t i = 0u; i < 100u && f->h.transaction.state != phase; ++i) {
        assert(step(f, 4u, 1u, 0u) == ESP8266_PENDING);
    }
    assert(f->h.transaction.state == phase);
}

static void test_udp_send_failures(void)
{
    static const struct {
        esp8266_status_t status;
        esp8266_outcome_t outcome;
        uint32_t accepted;
        bool synchronized;
    } cases[] = {
        {ESP8266_ERROR_CANCELED, ESP8266_OUTCOME_NOT_EXECUTED, 0u, true},
        {ESP8266_ERROR_CANCELED, ESP8266_OUTCOME_UNKNOWN, 1u, false},
        {ESP8266_ERROR_TIMEOUT, ESP8266_OUTCOME_UNKNOWN, 0u, false},
        {ESP8266_ERROR_TIMEOUT, ESP8266_OUTCOME_UNKNOWN, 3u, false},
        {ESP8266_ERROR_FIRMWARE, ESP8266_OUTCOME_FAILED, 0u, true},
        {ESP8266_ERROR_SEND_FAILED, ESP8266_OUTCOME_FAILED, 3u, false},
        {ESP8266_ERROR_CONNECTION_LOST, ESP8266_OUTCOME_UNKNOWN, 0u, false},
        {ESP8266_ERROR_PROTOCOL, ESP8266_OUTCOME_UNKNOWN, 0u, false}
    };
    for (unsigned int multi = 0u; multi < 2u; ++multi) {
        for (size_t i = 0u; i < sizeof(cases) / sizeof(cases[0]); ++i) {
            fixture_t f;
            esp8266_connection_handle_t connection;
            udp_failure_setup(&f, multi != 0u, multi ? UINT32_MAX - 100u : 7u, &connection);
            const esp8266_datagram_send_t request = {
                .send = {.connection = &connection, .payload = {(const uint8_t *)"abc", 3u}}
            };
            const char *wire = multi ? "AT+CIPSEND=0,3\r\n" : "AT+CIPSEND=3\r\n";
            esp8266_transaction_id_t id = 99u;
            const uint32_t caps = f.h.firmware_caps.known;
            f.h.firmware_caps.known &= ~ESP8266_FW_UDP_DATAGRAM;
            assert(esp8266_send_datagram(&f.h, &request, &id) ==
                ESP8266_ERROR_UNSUPPORTED && id == 99u);
            f.h.firmware_caps.known = caps;
            esp8266_datagram_send_t invalid = {0};
            assert(esp8266_send_datagram(&f.h, &invalid, &id) ==
                ESP8266_ERROR_INVALID_ARG && id == 99u);
            invalid.send.connection = &connection;
            assert(esp8266_send_datagram(&f.h, &invalid, &id) ==
                ESP8266_ERROR_INVALID_ARG && id == 99u);
            invalid.send.payload = (esp8266_const_buffer_t){(const uint8_t *)"123456789", 9u};
            assert(esp8266_send_datagram(&f.h, &invalid, &id) ==
                ESP8266_ERROR_BUFFER_OVERFLOW && id == 99u);
            const char *reply = i == 4u ? "ERROR\r\n" : i == 7u ? "SEND OK\r\n" :
                (i == 2u || i == 6u) ? "OK\r\n" : "OK\r\n>";
            socket_wire(&f, wire, reply);
            const unsigned int before = f.tx_calls;
            assert(esp8266_send_datagram(&f.h, &request, &id) == ESP8266_PENDING);
            if (i == 0u) {
                assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
                assert(f.tx_calls == before && !f.written);
            } else if (i == 2u || i == 6u) {
                udp_wait_phase(&f, ESP8266_TRANSACTION_WAIT_PROMPT);
                if (i == 2u) {
                    f.now = f.h.transaction.phase_deadline_ms;
                } else {
                    enqueue_text(&f, multi ? "0,CLOSED\r\n" : "CLOSED\r\n");
                }
            } else if (i == 1u || i == 3u || i == 5u) {
                udp_wait_phase(&f, ESP8266_TRANSACTION_PAYLOAD_TX);
                socket_wire(&f, "abc", i == 5u ? "SEND FAIL\r\n" : "");
                if (i == 1u) {
                    assert(step(&f, 4u, 1u, 0u) == ESP8266_PENDING);
                    assert(f.h.transaction.payload_offset == 1u);
                    assert(esp8266_cancel(&f.h, id) == ESP8266_PENDING);
                } else {
                    udp_wait_phase(&f, ESP8266_TRANSACTION_WAIT_SEND_RESULT);
                    if (i == 3u) {
                        f.now = f.h.transaction.phase_deadline_ms;
                    }
                }
            }
            const esp8266_transaction_result_t result = socket_result(&f, 4u, 1u, id);
            assert(result.status == cases[i].status && result.outcome == cases[i].outcome);
            assert(result.bytes_accepted == cases[i].accepted &&
                !result.bytes_confirmed_valid && !result.bytes_confirmed);
            assert(f.h.synchronized == cases[i].synchronized &&
                f.h.network.table_valid == cases[i].synchronized);
            if (i == 1u) {
                assert(f.written == 1u);
            }
            if (!cases[i].synchronized) {
                assert(esp8266_send_datagram(&f.h, &request, &id) ==
                    ESP8266_ERROR_INVALID_STATE);
            }
        }
    }
}

static void test_udp_lifecycle(void)
{
    const esp8266_connect_request_t request = {
        .transport = ESP8266_TRANSPORT_UDP, .local_port = 1234u,
        .remote = {.hostname = {(const uint8_t *)"192.0.2.9", 9u},
                   .family = ESP8266_IP_V4, .port = 9000u}
    };
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int multi = 0u; multi < 2u; ++multi) {
                fixture_t f;
                setup_policy(&f, 7u, ESP8266_RECOVERY_RESET, multi ? UINT32_MAX - 100u : 7u,
                             false, NULL, 0u, 1u, 0u);
                lifecycle_ready(&f, rx, tx);
                assert(net_command(&f, "AT+CIPDINFO=1\r\n", "OK\r\n",
                    ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_ERROR_UNSUPPORTED);
                assert(net_command(&f, "AT+CIPMUX?\r\n", multi ? "+CIPMUX:1\r\nOK\r\n" :
                    "+CIPMUX:0\r\nOK\r\n", 0u, rx, tx) == ESP8266_OK);
                assert(net_command(&f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:0\r\nOK\r\n",
                    0u, rx, tx) == ESP8266_OK);
                assert(net_command(&f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, rx, tx) == ESP8266_OK);
                assert(net_command(&f, "AT+CIPDINFO=1\r\n", "ERROR\r\n",
                    ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_ERROR_FIRMWARE);
                assert(!f.h.network.remote_info_known);
                assert(net_command(&f, "AT+CIPDINFO=1\r\n", "OK\r\n",
                    ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_OK);
                assert(f.h.network.remote_info_known && f.h.network.remote_info);
                esp8266_transaction_id_t id = 99u;
                const uint32_t known = f.profile.capabilities.known;
                f.profile.capabilities.known &= ~ESP8266_FW_UDP_DATAGRAM;
                assert(esp8266_connect(&f.h, &request, &id) == ESP8266_ERROR_UNSUPPORTED && id == 99u);
                f.profile.capabilities.known = known;
                const char *open = multi ? "AT+CIPSTART=0,\"UDP\",\"192.0.2.9\",9000,1234,0\r\n" :
                    "AT+CIPSTART=\"UDP\",\"192.0.2.9\",9000,1234,0\r\n";
                const char *connected = multi ? "0,CONNECT\r\nOK\r\n" : "CONNECT\r\nOK\r\n";
                socket_wire(&f, open, connected);
                assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
                assert(!f.links[0].handle.generation);
                esp8266_transaction_result_t r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && r.connection_valid);
                const esp8266_connection_handle_t first = r.connection;
                assert(f.links[0].transport == ESP8266_TRANSPORT_UDP &&
                       f.links[0].role == ESP8266_ROLE_DATAGRAM);
                assert(f.h.firmware_caps.supported & ESP8266_FW_UDP_DATAGRAM);
                udp_send_case(&f, &first, multi != 0u, rx, tx, ESP8266_TX_BORROWED);
#if ESP8266_ENABLE_TX_COPY
                udp_send_case(&f, &first, multi != 0u, rx, tx, ESP8266_TX_COPY);
#endif
#if ESP8266_ENABLE_TX_STREAM
                udp_send_case(&f, &first, multi != 0u, rx, tx, ESP8266_TX_STREAM);
#endif
                enqueue_text(&f, multi ? "+IPD,0,0,\"192.0.2.9\",9000:" :
                    "+IPD,0,\"192.0.2.9\",9000:");
                for (size_t i = 0u; i < 100u && !f.links[0].datagram_count; ++i) {
                    assert(step(&f, rx, tx, 0u) == ESP8266_PENDING);
                }
                assert(f.links[0].datagram_count == 1u && !f.links[0].buffered_rx_bytes);
                socket_wire(&f, multi ? "AT+CIPCLOSE=0\r\n" : "AT+CIPCLOSE\r\n",
                    multi ? "0,CLOSED\r\nOK\r\n" : "CLOSED\r\nOK\r\n");
                assert(esp8266_disconnect(&f.h, &first, &id) == ESP8266_PENDING);
                r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && f.links[0].state == ESP8266_CONNECTION_CLOSED);
                if (!multi) {
                    assert(esp8266_connect(&f.h, &request, &id) == ESP8266_ERROR_BUSY);
                }
                esp8266_datagram_read_t out = {0};
                assert(esp8266_receive_datagram(&f.h, &first, &out) == ESP8266_OK);
                assert(!out.info.length && out.info.remote_valid && out.info.remote.port == 9000u);
                socket_wire(&f, open, connected);
                assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
                r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && r.connection.generation == 2u);
                assert(esp8266_receive_datagram(&f.h, &first, &out) == ESP8266_ERROR_CONNECTION_LOST);
                const esp8266_datagram_send_t stale = {
                    .send = {.connection = &first, .payload = {(const uint8_t *)"x", 1u}}
                };
                assert(esp8266_send_datagram(&f.h, &stale, &id) == ESP8266_ERROR_CONNECTION_LOST);
            }
        }
    }
}
#endif

#if ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
#if ESP8266_ENABLE_TCP_CLIENT
static void test_typed_modes(void)
{
    fixture_t f;
    setup_policy(&f, 6u, ESP8266_RECOVERY_RESET, 7u, false, NULL, 0u, 1u, 0u);
    lifecycle_ready(&f, 4u, 4u);
    assert(!(f.h.config.features & ESP8266_FEATURE_CUSTOM_AT));
    esp8266_transaction_id_t id = 99u;
    assert(esp8266_set_connection_mode(&f.h, ESP8266_CONNECTION_MODE_MULTIPLE, &id) ==
        ESP8266_ERROR_INVALID_STATE && id == 99u);
    assert(net_command(&f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, 4u, 4u) == ESP8266_OK);
    socket_wire(&f, "AT+CIPMUX=1\r\n", "OK\r\n");
    assert(esp8266_set_connection_mode(&f.h, ESP8266_CONNECTION_MODE_MULTIPLE, &id) == ESP8266_PENDING);
    assert(f.h.network.mode == ESP8266_CONNECTION_MODE_UNKNOWN);
    assert(socket_result(&f, 4u, 4u, id).status == ESP8266_OK);
    assert(f.h.network.mode == ESP8266_CONNECTION_MODE_MULTIPLE && f.h.network.table_valid);
    socket_wire(&f, "AT+CIPRECVMODE=0\r\n", "OK\r\n");
    assert(esp8266_set_receive_mode(&f.h, ESP8266_RX_MODE_ACTIVE, &id) == ESP8266_PENDING);
    assert(socket_result(&f, 4u, 4u, id).status == ESP8266_OK);
    assert(f.h.network.rx_mode == ESP8266_RX_MODE_ACTIVE && f.h.network.table_valid);
    socket_wire(&f, "AT+CIPMUX=0\r\n", "ERROR\r\n");
    assert(esp8266_set_connection_mode(&f.h, ESP8266_CONNECTION_MODE_SINGLE, &id) == ESP8266_PENDING);
    assert(socket_result(&f, 4u, 4u, id).status == ESP8266_ERROR_FIRMWARE);
    assert(f.h.network.mode == ESP8266_CONNECTION_MODE_MULTIPLE);
    assert(net_command(&f, "AT+CIPDINFO=0\r\n", "OK\r\n",
        ESP8266_AT_EFFECT_PARSER, 4u, 4u) == ESP8266_OK);
    const esp8266_connect_request_t request = {
        .transport = ESP8266_TRANSPORT_TCP,
        .remote = {.hostname = {(const uint8_t *)"example.org", 11u},
                   .family = ESP8266_IP_V4, .port = 80u}
    };
    socket_wire(&f, "AT+CIPSTART=0,\"TCP\",\"example.org\",80\r\n", "0,CONNECT\r\nOK\r\n");
    assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
    const esp8266_transaction_result_t opened = socket_result(&f, 4u, 4u, id);
    assert(opened.status == ESP8266_OK && opened.connection_valid);
    assert(esp8266_set_receive_mode(&f.h, ESP8266_RX_MODE_ACTIVE, &id) == ESP8266_ERROR_INVALID_STATE);
    socket_wire(&f, "AT+CIPCLOSE=0\r\n", "0,CLOSED\r\nOK\r\n");
    assert(esp8266_disconnect(&f.h, &opened.connection, &id) == ESP8266_PENDING);
    assert(socket_result(&f, 4u, 4u, id).status == ESP8266_OK);
}


#if ESP8266_ENABLE_PASSIVE_RX
static esp8266_connection_handle_t passive_setup(fixture_t *f, bool multi, size_t rx, size_t tx)
{
    setup_policy(f, 6u, ESP8266_RECOVERY_RESET, multi ? UINT32_MAX - 100u : 7u,
                 false, NULL, 0u, 1u, 0u);
    lifecycle_ready(f, rx, tx);
    assert(net_command(f, "AT+CIPMUX?\r\n", multi ? "+CIPMUX:1\r\nOK\r\n" :
        "+CIPMUX:0\r\nOK\r\n", 0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPRECVMODE?\r\n", "+CIPRECVMODE:1\r\nOK\r\n",
        0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPSTATE?\r\n", "OK\r\n", 0u, rx, tx) == ESP8266_OK);
    assert(net_command(f, "AT+CIPDINFO=0\r\n", "OK\r\n",
        ESP8266_AT_EFFECT_PARSER, rx, tx) == ESP8266_OK);
    const esp8266_connect_request_t request = {
        .transport = ESP8266_TRANSPORT_TCP,
        .remote = {.hostname = {(const uint8_t *)"example.org", 11u},
                   .family = ESP8266_IP_V4, .port = 80u}
    };
    socket_wire(f, multi ? "AT+CIPSTART=0,\"TCP\",\"example.org\",80\r\n" :
        "AT+CIPSTART=\"TCP\",\"example.org\",80\r\n", multi ? "0,CONNECT\r\nOK\r\n" :
        "CONNECT\r\nOK\r\n");
    esp8266_transaction_id_t id = 0u;
    assert(esp8266_connect(&f->h, &request, &id) == ESP8266_PENDING);
    const esp8266_transaction_result_t r = socket_result(f, rx, tx, id);
    assert(r.status == ESP8266_OK && r.connection_valid);
    return r.connection;
}

static void passive_notice(fixture_t *f, const char *line, size_t rx, uint32_t length)
{
    enqueue_text(f, line);
    for (size_t i = 0u; i < 80u; ++i) {
        const esp8266_status_t s = step(f, rx, 4u, 0u);
        assert(s == ESP8266_PENDING || s == ESP8266_OK);
        if (f->read_offset == f->read_length &&
            f->h.parser.chunk_offset == f->h.parser.chunk_length &&
            f->h.parser.state == ESP8266_PARSER_TEXT) {
            break;
        }
    }
    assert(f->links[0].pending_rx_valid && f->links[0].firmware_pending_rx_bytes == length);
}

static void test_passive_pull(void)
{
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int multi = 0u; multi < 2u; ++multi) {
                fixture_t f;
                const esp8266_connection_handle_t link = passive_setup(&f, multi != 0u, rx, tx);
                esp8266_transaction_id_t id = 99u;
                assert(esp8266_pull_rx(&f.h, &(const esp8266_pull_request_t){
                    .connection = &link, .maximum = 8u
                }, &id) == ESP8266_ERROR_NO_DATA && id == 99u);
                passive_notice(&f, multi ? "+IPD,0,8\r\n" : "+IPD,8\r\n", rx, 8u);
                assert(esp8266_disconnect(&f.h, &link, &id) == ESP8266_ERROR_BUSY);
                socket_wire(&f, multi ? "AT+CIPRECVDATA=0,6\r\n" : "AT+CIPRECVDATA=6\r\n",
                            "+CIPRECVDATA:6,OK\r\n>X\r\nOK\r\n");
                assert(esp8266_pull_rx(&f.h, &(const esp8266_pull_request_t){
                    .connection = &link, .maximum = 8u
                }, &id) == ESP8266_PENDING);
                uint8_t data[16] = {0};
                esp8266_buffer_t dest = {data, sizeof(data)};
                size_t received = 99u;
                for (size_t i = 0u; i < 160u && f.h.terminal.state == ESP8266_MAILBOX_RESERVED; ++i) {
                    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                        .connection = &link, .destination = &dest
                    }, &received) == ESP8266_ERROR_BUSY);
                    assert(received == 99u && !f.links[0].buffered_rx_bytes);
                    assert(f.h.transaction.pull_written <= 6u);
                    const esp8266_status_t s = step(&f, rx, tx, 0u);
                    assert(s == ESP8266_PENDING || s == ESP8266_OK);
                }
                esp8266_transaction_result_t r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && f.links[0].buffered_rx_bytes == 6u);
                assert(f.links[0].firmware_pending_rx_bytes == 2u);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &link, .destination = &dest
                }, &received) == ESP8266_OK);
                assert(received == 6u && !memcmp(data, "OK\r\n>X", 6u));
                socket_wire(&f, multi ? "AT+CIPRECVDATA=0,2\r\n" : "AT+CIPRECVDATA=2\r\n",
                            multi ? "+CIPRECVDATA:2,ZY\r\n0,CLOSED\r\nOK\r\n" :
                            "+CIPRECVDATA:2,ZY\r\nCLOSED\r\nOK\r\n");
                assert(esp8266_pull_rx(&f.h, &(const esp8266_pull_request_t){
                    .connection = &link, .maximum = 8u
                }, &id) == ESP8266_PENDING);
                r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && f.links[0].state == ESP8266_CONNECTION_CLOSED);
                assert(!f.links[0].firmware_pending_rx_bytes && !f.links[0].pending_rx_valid);
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &link, .destination = &dest
                }, &received) == ESP8266_OK);
                assert(received == 2u && !memcmp(data, "ZY", 2u));
            }
        }
    }

    static const char *const replies[] = {
        "+CIPRECVDATA:0,\r\nOK\r\n", "+CIPRECVDATA:2,ab\r\nOK\r\n",
        "ERROR\r\n", "OK\r\n", "+CIPRECVDATA:7,abcdefg\r\nOK\r\n",
        "+CIPRECVDATA:1,a\r\nERROR\r\n", "+CIPRECVDATA:1,a\r\n+CIPRECVDATA:1,b\r\nOK\r\n"
    };
    for (size_t i = 0u; i < sizeof(replies) / sizeof(replies[0]); ++i) {
        fixture_t f;
        const esp8266_connection_handle_t link = passive_setup(&f, false, 4u, 4u);
        passive_notice(&f, "+IPD,8\r\n", 4u, 8u);
        socket_wire(&f, "AT+CIPRECVDATA=6\r\n", replies[i]);
        esp8266_transaction_id_t id = 0u;
        assert(esp8266_pull_rx(&f.h, &(const esp8266_pull_request_t){
            .connection = &link, .maximum = 8u
        }, &id) == ESP8266_PENDING);
        const esp8266_transaction_result_t r = socket_result(&f, 4u, 4u, id);
        if (i < 2u) {
            assert(r.status == ESP8266_OK && f.links[0].buffered_rx_bytes == (i ? 2u : 0u));
            assert(!f.links[0].pending_rx_valid);
        } else if (i == 2u) {
            assert(r.status == ESP8266_ERROR_FIRMWARE && f.h.state == ESP8266_STATE_READY);
            assert(f.links[0].firmware_pending_rx_bytes == 8u);
        } else {
            assert(r.status != ESP8266_OK && f.h.state == ESP8266_STATE_FAULT);
            assert(!f.links[0].buffered_rx_bytes);
        }
    }
}
#endif

#endif

#if ESP8266_ENABLE_TCP_SERVER
static void test_server_public_lifecycle(void)
{
    static const char *const wires[] = {
        "AT+CIPSERVER?\r\n", "AT+CIPSERVERMAXCONN=2\r\n",
        "AT+CIPSERVER=1,8080\r\n", "AT+CIPSTO=60\r\n"
    };
    static const char *const replies[] = {
        "+CIPSERVER:0\r\nOK\r\n", "OK\r\n",
        "1,CONNECT\r\n+IPD,1,3:abc\r\nOK\r\n", "OK\r\n"
    };
    static const esp8266_server_phase_t phases[] = {
        ESP8266_SERVER_QUERY, ESP8266_SERVER_LIMIT,
        ESP8266_SERVER_START, ESP8266_SERVER_TIMEOUT
    };
    const esp8266_server_start_request_t request = {
        .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
        .timeout_s = 60u, .overall_ms = 500u
    };
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            fixture_t f;
            server_public_setup(&f, UINT32_MAX - 100u);
            esp8266_transaction_id_t parent = 0u, id = 0u;
            /* Late timeout rejection must not change any fixture byte or ID. */
            const uint32_t tx_ms = f.h.config.timeouts.tx_ms;
            f.h.config.timeouts.tx_ms = 0u;
            uint8_t before[sizeof(f)];
            memcpy(before, &f, sizeof(f));
            assert(esp8266_set_connection_mode(&f.h, ESP8266_CONNECTION_MODE_MULTIPLE, &id) ==
                   ESP8266_ERROR_INVALID_CONFIG && id == 0u);
            assert(!memcmp(before, &f, sizeof(f)));
            assert(esp8266_set_receive_mode(&f.h, ESP8266_RX_MODE_ACTIVE, &id) ==
                   ESP8266_ERROR_INVALID_CONFIG && id == 0u);
            assert(!memcmp(before, &f, sizeof(f)));
            f.h.config.timeouts.tx_ms = tx_ms;
            assert(esp8266_server_start(&f.h, &request, &parent) == ESP8266_PENDING);
            for (size_t j = 0u; j < 4u; ++j) {
                socket_wire(&f, wires[j], replies[j]);
                esp8266_server_phase_t phase;
                assert(esp8266_server_get_state(&f.h, &phase) == ESP8266_OK && phase == phases[j]);
                for (unsigned int i = 0u; i < 200u && f.h.network.server.phase == phases[j]; ++i) {
                    const esp8266_status_t s = step(&f, rx, tx, 0u);
                    assert(s == ESP8266_OK || s == ESP8266_PENDING);
                }
                assert(f.h.network.server.phase != phases[j]);
                assert(f.written == strlen(wires[j]));
            }
            esp8266_server_result_t result;
            assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.parent_id == parent && result.outcome == ESP8266_OUTCOME_SUCCEEDED);
            assert(step(&f, rx, tx, 0u) == ESP8266_OK);
            esp8266_connection_handle_t connection;
            assert(esp8266_get_connection_at(&f.h, 1u, &connection) == ESP8266_OK);
            uint8_t bytes[3];
            esp8266_buffer_t dest = {bytes, sizeof(bytes)};
            size_t n = 0u;
            assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                .connection = &connection, .destination = &dest
            }, &n) == ESP8266_OK);
            assert(n == 3u && !memcmp(bytes, "abc", n));
            const esp8266_send_request_t request = {
                .connection = &connection,
                .payload = {(const uint8_t *)"xyz", 3u}, .tx_mode = ESP8266_TX_BORROWED
            };
            socket_wire(&f, "AT+CIPSEND=1,3\r\n", "OK\r\n>");
            f.h.config.timeouts.tx_ms = 0u;
            memcpy(before, &f, sizeof(f));
            assert(esp8266_send(&f.h, &request, &id) ==
                   ESP8266_ERROR_INVALID_ARG && id == 0u);
            assert(!memcmp(before, &f, sizeof(f)));
            assert(esp8266_disconnect(&f.h, &connection, &id) ==
                   ESP8266_ERROR_INVALID_CONFIG && id == 0u);
            assert(!memcmp(before, &f, sizeof(f)));
            f.h.config.timeouts.tx_ms = tx_ms;
            assert(esp8266_send(&f.h, &request, &id) == ESP8266_PENDING);
            for (unsigned int i = 0u; i < 200u &&
                 f.h.transaction.state != ESP8266_TRANSACTION_PAYLOAD_TX; ++i) {
                const esp8266_status_t s = step(&f, rx, tx, 0u);
                assert(s == ESP8266_OK || s == ESP8266_PENDING);
            }
            assert(f.h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX);
            socket_wire(&f, "xyz", "\r\nSEND OK\r\n");
            const esp8266_transaction_result_t sent = socket_result(&f, rx, tx, id);
            assert(sent.status == ESP8266_OK && sent.bytes_confirmed_valid && sent.bytes_confirmed == 3u);
            socket_wire(&f, "AT+CIPSERVER=0,0\r\n", "OK\r\n");
            assert(esp8266_server_stop(&f.h, 500u, &parent) == ESP8266_PENDING);
            for (unsigned int i = 0u; i < 200u && f.h.network.server.executor_active; ++i) {
                const esp8266_status_t s = step(&f, rx, tx, 0u);
                assert(s == ESP8266_OK || s == ESP8266_PENDING);
            }
            assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK);
            assert(result.parent_id == parent && result.stopping && result.status == ESP8266_OK);
            assert(step(&f, rx, tx, 0u) == ESP8266_OK);
            esp8266_connection_t record;
            assert(esp8266_get_connection(&f.h, &connection, &record) == ESP8266_OK);
            assert(record.state == ESP8266_CONNECTION_OPEN);
            socket_wire(&f, "AT+CIPCLOSE=1\r\n", "1,CLOSED\r\nOK\r\n");
            assert(esp8266_disconnect(&f.h, &connection, &id) == ESP8266_PENDING);
            assert(socket_result(&f, rx, tx, id).status == ESP8266_OK);
            assert(esp8266_deinit(&f.h) == ESP8266_OK);
        }
    }
}

#if ESP8266_ENABLE_SERVER_SHARED_RX && !ESP8266_ENABLE_TCP_CLIENT
static void shared_wire(fixture_t *f, const char *wire, size_t rx)
{
    enqueue_text(f, wire);
    for (size_t i = 0u; i < 128u && (f->read_offset < f->read_length ||
            f->h.parser.chunk_offset < f->h.parser.chunk_length); ++i) {
        const esp8266_status_t s = step(f, rx, 4u, 0u);
        assert(s == ESP8266_OK || s == ESP8266_PENDING);
    }
    assert(f->read_offset == f->read_length &&
           f->h.parser.chunk_offset == f->h.parser.chunk_length);
}

static void test_server_shared_rx(void)
{
    static const char *const wires[] = {
        "AT+CIPSERVER?\r\n", "AT+CIPSERVERMAXCONN=1\r\n",
        "AT+CIPSERVER=1,8080\r\n", "AT+CIPSTO=60\r\n"
    };
    static const char *const replies[] = {"+CIPSERVER:0\r\nOK\r\n", "OK\r\n",
        "OK\r\n", "OK\r\n"};
    static const char *const frames[] = {
        "0,CONNECT\r\n+IPD,0,3:abc0,CLOSED\r\n",
        "1,CONNECT\r\n+IPD,1,3:abc1,CLOSED\r\n",
        "2,CONNECT\r\n+IPD,2,3:abc2,CLOSED\r\n",
        "3,CONNECT\r\n+IPD,3,3:abc3,CLOSED\r\n",
        "4,CONNECT\r\n+IPD,4,3:abc4,CLOSED\r\n"
    };
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t conflict = 0u; conflict < 3u; ++conflict) {
            fixture_t f;
            server_public_setup_mode(&f, 7u, 10u);
            for (size_t i = 0u; i < 5u; ++i) {
                assert(f.links[i].rx.buffer.data == f.socket_rx[0]);
            }
            esp8266_server_start_request_t start_request = {
                .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
                .timeout_s = 60u, .overall_ms = 500u
            };
            esp8266_transaction_id_t parent = 99u;
            assert(esp8266_server_start(&f.h, &start_request, &parent) ==
                   ESP8266_ERROR_INVALID_CONFIG && parent == 99u);
            start_request.config.max_connections = 1u;
            assert(esp8266_server_start(&f.h, &start_request, &parent) == ESP8266_PENDING);
            for (size_t j = 0u; j < 4u; ++j) {
                socket_wire(&f, wires[j], replies[j]);
                const esp8266_server_phase_t phase = f.h.network.server.phase;
                for (size_t i = 0u; i < 200u && f.h.network.server.phase == phase; ++i) {
                    const esp8266_status_t s = step(&f, rx, 4u, 0u);
                    assert(s == ESP8266_OK || s == ESP8266_PENDING);
                }
                assert(f.written == strlen(wires[j]));
            }
            esp8266_server_result_t result;
            assert(esp8266_server_take_result(&f.h, &result) == ESP8266_OK && result.status == ESP8266_OK);
            assert(step(&f, rx, 4u, 0u) == ESP8266_OK);
            esp8266_connection_handle_t old = {0}, first = {0};
            uint8_t bytes[3];
            esp8266_buffer_t dest = {bytes, sizeof(bytes)};
            for (size_t i = 0u; i < 6u; ++i) {
                const size_t slot = i % 5u;
                shared_wire(&f, frames[slot], rx);
                esp8266_connection_handle_t id;
                assert(esp8266_get_connection_at(&f.h, slot, &id) == ESP8266_OK);
                assert(id.generation == (i == 5u ? 2u : 1u));
                if (!i) {
                    first = id;
                } else if (i == 5u) {
                    size_t n = 99u;
                    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                        .connection = &first, .destination = &dest
                    }, &n) == ESP8266_ERROR_CONNECTION_LOST && n == 99u);
                }
                if (old.generation) {
                    size_t n = 99u;
                    assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                        .connection = &old, .destination = &dest
                    }, &n) == ESP8266_ERROR_NO_DATA && n == 99u);
                }
                assert(esp8266_configure_rx(&f.h, &id, &f.initial_rx[0]) == ESP8266_ERROR_UNSUPPORTED);
                size_t n = 0u;
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &id, .destination = &dest
                }, &n) == ESP8266_OK);
                assert(n == 3u && !memcmp(bytes, "abc", 3u));
                old = id;
            }
            /* Active lease: partial read, ring wrap (if configured), then TX. */
            shared_wire(&f, "2,CONNECT\r\n+IPD,2,12:abcdefghijkl", rx);
            esp8266_connection_handle_t live;
            assert(esp8266_get_connection_at(&f.h, 2u, &live) == ESP8266_OK);
            uint8_t burst[16];
            esp8266_buffer_t partial = {burst, 8u};
            size_t n = 0u;
            assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                .connection = &live, .destination = &partial
            }, &n) == ESP8266_OK);
            assert(n == 8u && !memcmp(burst, "abcdefgh", n));
#if ESP8266_ENABLE_RX_RING_BUFFER
            shared_wire(&f, "+IPD,2,8:mnopqrst", rx);
            const char *remaining = "ijklmnopqrst";
#else
            shared_wire(&f, "+IPD,2,4:mnop", rx);
            const char *remaining = "ijklmnop";
#endif
            partial.capacity = sizeof(burst);
            assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                .connection = &live, .destination = &partial
            }, &n) == ESP8266_OK);
            assert(n == strlen(remaining) && !memcmp(burst, remaining, n));
            const esp8266_send_request_t request = {
                .connection = &live,
                .payload = {(const uint8_t *)"tx!", 3u}, .tx_mode = ESP8266_TX_BORROWED
            };
            esp8266_transaction_id_t sent_id;
            socket_wire(&f, "AT+CIPSEND=2,3\r\n", "OK\r\n>");
            assert(esp8266_send(&f.h, &request, &sent_id) == ESP8266_PENDING);
            for (size_t j = 0u; j < 200u && f.h.transaction.state != ESP8266_TRANSACTION_PAYLOAD_TX; ++j) {
                const esp8266_status_t s = step(&f, rx, 4u, 0u);
                assert(s == ESP8266_OK || s == ESP8266_PENDING);
            }
            assert(f.h.transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX);
            socket_wire(&f, "tx!", "\r\nSEND OK\r\n");
            const esp8266_transaction_result_t sent = socket_result(&f, rx, 4u, sent_id);
            assert(sent.status == ESP8266_OK && sent.bytes_confirmed == 3u);
            shared_wire(&f, "2,CLOSED\r\n", rx);
            shared_wire(&f, "4,CONNECT\r\n+IPD,4,3:xyz", rx);
            assert(f.links[4].buffered_rx_bytes == 3u);
            if (conflict != 2u) {
                shared_wire(&f, "4,CLOSED\r\n", rx);
            }
            /* An undrained closed record or a live socket blocks any new lease. */
            unsigned char before[sizeof(f.links)];
            memcpy(before, f.links, sizeof(before));
            shared_wire(&f, conflict == 1u ? "4,CONNECT\r\n" : "1,CONNECT\r\n", rx);
            assert(!memcmp(before, f.links, sizeof(before)));
            assert(!f.h.network.table_valid && f.links[4].buffered_rx_bytes == 3u);
            assert(!memcmp(f.socket_rx[0], "xyz", 3u));
            assert(f.links[conflict == 1u ? 4u : 1u].state == ESP8266_CONNECTION_CLOSED);
            assert(f.links[4].state == (conflict == 2u ? ESP8266_CONNECTION_OPEN : ESP8266_CONNECTION_CLOSED));
            /* Requalification uses a fresh epoch, not an alias over old records. */
            const esp8266_session_id_t session = f.h.session_id;
            f.public_command = false;
            f.net_wire = NULL;
            f.net_reply = NULL;
            f.written = f.read_offset = f.read_length = 0u;
            assert(esp8266_recover(&f.h) == ESP8266_PENDING);
            lifecycle_ready(&f, 4u, 4u);
            assert(f.h.session_id == session + 1u);
            for (size_t i = 0u; i < 5u; ++i) {
                assert(f.links[i].rx.buffer.data == f.socket_rx[0] && !f.links[i].handle.generation &&
                       !f.links[i].buffered_rx_bytes);
            }
            assert(esp8266_deinit(&f.h) == ESP8266_OK);
        }
    }
    puts("PASS (shared RX: all link IDs, drained reuse, unread rejection, new epoch)");
}
#endif
#endif

#if ESP8266_ENABLE_TCP_CLIENT
static void test_socket_lifecycle(void)
{
    const esp8266_connect_request_t request = {
        .transport = ESP8266_TRANSPORT_TCP,
        .remote = {.hostname = {(const uint8_t *)"example.org", 11u},
                   .family = ESP8266_IP_V4, .port = 80u}
    };
    for (size_t rx = 1u; rx <= 4u; ++rx) {
        for (size_t tx = 1u; tx <= 4u; ++tx) {
            for (unsigned int multi = 0u; multi < 2u; ++multi) {
                fixture_t f;
                net_socket_setup(&f, multi != 0u, rx, tx, multi ? UINT32_MAX - 100u : 7u);
                const char *open = multi ? "AT+CIPSTART=0,\"TCP\",\"example.org\",80\r\n" :
                    "AT+CIPSTART=\"TCP\",\"example.org\",80\r\n";
                const char *connected = multi ? "0,CONNECT\r\nOK\r\n" : "CONNECT\r\nOK\r\n";
                const char *close = multi ? "AT+CIPCLOSE=0\r\n" : "AT+CIPCLOSE\r\n";
                const char *closed = multi ? "0,CLOSED\r\nOK\r\n" : "CLOSED\r\nOK\r\n";
                esp8266_transaction_id_t id = 0u;
                esp8266_connection_handle_t first = {0};
                assert(esp8266_get_connection_at(&f.h, 0u, &first) == ESP8266_ERROR_NO_DATA);
                socket_wire(&f, open, connected);
                assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
                assert(esp8266_get_connection_at(&f.h, 0u, &first) == ESP8266_ERROR_NO_DATA);
                esp8266_transaction_result_t r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && r.connection_valid);
                first = r.connection;
                assert(first.generation == 1u && first.link_id == 0u && first.session_id == 1u);
                assert(f.h.firmware_caps.supported & ESP8266_FW_TCP_CLIENT);
                esp8266_connection_t record;
                assert(esp8266_get_connection(&f.h, &first, &record) == ESP8266_OK);
                assert(record.state == ESP8266_CONNECTION_OPEN && !record.remote_valid);
                assert(esp8266_configure_rx(&f.h, &first, &f.initial_rx[0]) == ESP8266_OK);
                enqueue_text(&f, multi ? "+IPD,0,3:abc" : "+IPD,3:abc");
                for (size_t i = 0u; i < 32u && f.links[0].buffered_rx_bytes < 3u; ++i) {
                    assert(step(&f, rx, tx, 0u) == ESP8266_PENDING);
                }
                assert(f.links[0].buffered_rx_bytes == 3u);
                assert(esp8266_configure_rx(&f.h, &first, &f.initial_rx[0]) == ESP8266_ERROR_BUSY);
                socket_wire(&f, close, closed);
                assert(esp8266_disconnect(&f.h, &first, &id) == ESP8266_PENDING);
                r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && !r.connection_valid);
                assert(esp8266_get_connection(&f.h, &first, &record) == ESP8266_OK);
                assert(record.state == ESP8266_CONNECTION_CLOSED && record.buffered_rx_bytes == 3u);
                uint8_t out[3];
                esp8266_buffer_t dest = {out, sizeof(out)};
                size_t n = 0u;
                assert(esp8266_read(&f.h, &(const esp8266_read_request_t){
                    .connection = &first, .destination = &dest
                }, &n) == ESP8266_OK);
                assert(n == sizeof(out) && !memcmp(out, "abc", n));
                socket_wire(&f, open, connected);
                assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
                r = socket_result(&f, rx, tx, id);
                assert(r.status == ESP8266_OK && r.connection_valid && r.connection.generation == 2u);
                assert(esp8266_get_connection(&f.h, &first, &record) == ESP8266_ERROR_CONNECTION_LOST);
                assert(esp8266_disconnect(&f.h, &first, &id) == ESP8266_ERROR_CONNECTION_LOST);
            }
        }
    }
    fixture_t f;
    net_socket_setup(&f, false, 4u, 4u, 0u);
    esp8266_transaction_id_t id = 0u;
    socket_wire(&f, "AT+CIPSTART=\"TCP\",\"example.org\",80\r\n", "ERROR\r\n");
    assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
    esp8266_transaction_result_t r = socket_result(&f, 4u, 4u, id);
    assert(r.status == ESP8266_ERROR_FIRMWARE && !r.connection_valid && !f.links[0].handle.generation);
    socket_wire(&f, "AT+CIPSTART=\"TCP\",\"example.org\",80\r\n", "OK\r\n");
    assert(esp8266_connect(&f.h, &request, &id) == ESP8266_PENDING);
    r = socket_result(&f, 4u, 4u, id);
    assert(r.status == ESP8266_ERROR_PROTOCOL && !r.connection_valid && f.h.state == ESP8266_STATE_FAULT);
}
#endif

#endif
#endif

int main(void)
{
    if (ESP8266_ENABLE_PROFILE_ESP_AT_2_3) {
        test_sequences();
        test_bootstrap_echo_policy();
        test_failures();
        test_abort_policy();
        test_retry_policy();
#if ESP8266_ENABLE_WIFI
        test_wifi_mode();
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
        test_wifi_query_failures();
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        test_dhcp_pool_failures();
        test_dhcp_station_listing();
#endif
#endif
#if ESP8266_ENABLE_WIFI_STA
        test_wifi_join_failures();
#if ESP8266_ENABLE_WIFI_SCAN
        test_wifi_scan_failure_after_overflow();
#endif
#endif
#endif
#if ESP8266_ENABLE_CUSTOM_AT
        test_full_lifecycle();
#endif
#if ESP8266_ENABLE_NETWORK
        test_network_qualification();
#if ESP8266_ENABLE_UDP
        test_udp_lifecycle();
        test_udp_send_failures();
#endif
#if ESP8266_ENABLE_TCP && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
#if ESP8266_ENABLE_TCP_CLIENT
        test_socket_lifecycle();
        test_typed_modes();
#endif
#if ESP8266_ENABLE_TCP_SERVER
        test_server_recovery_result();
        test_server_public_lifecycle();
#if ESP8266_ENABLE_SERVER_SHARED_RX && !ESP8266_ENABLE_TCP_CLIENT
        test_server_shared_rx();
#endif
#if !ESP8266_ENABLE_PASSIVE_RX
        test_server_passive_disabled();
#endif
#endif
#if ESP8266_ENABLE_TCP_CLIENT && ESP8266_ENABLE_PASSIVE_RX
        test_passive_pull();
#endif
#endif
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
        test_auto_recovery();
#endif
    }
    const esp8266_budget_t invalid = {0};
    esp8266_handle_t h = {0};
    esp8266_work_t work = {.transitions = 42u};
    assert(esp8266_process(&h, &invalid, &work) == ESP8266_ERROR_INVALID_ARG);
    assert(work.transitions == 42u);
    puts("PASS T08C6A: bounded bootstrap executor and fail-closed paths");
    return 0;
}
