/**
 * @file esp8266.c
 * @brief Portable ESP8266 AT driver; APIs 01 through 16, terminal publication and URC dispatch.
 */
#include "esp8266.h"
#include "esp8266_transaction.h"
#include "esp8266_parser.h"
#include "esp8266_urc.h"
#include "esp8266_recovery.h"
#include "esp8266_gmr.h"
#include "esp8266_span.h"
#include "esp8266_profile_rules.h"
#if ESP8266_ENABLE_TCP_SERVER
#include "esp8266_server_links.h"
#include "esp8266_server_executor.h"
#include "esp8266_server_deadline.h"
#endif

#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
/* Default ESP-AT 2.3 stems; presence does not establish support. */
static const char *const esp8266_default_commands[ESP8266_CMD_COUNT] = {
    [ESP8266_CMD_AT]                  = "AT",
    [ESP8266_CMD_RST]                 = "AT+RST",
    [ESP8266_CMD_GMR]                 = "AT+GMR",
    [ESP8266_CMD_CMD]                 = "AT+CMD",
    [ESP8266_CMD_ATE]                 = "ATE",
    [ESP8266_CMD_RESTORE]             = "AT+RESTORE",
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_UART_RECONFIGURATION
    [ESP8266_CMD_UART_CUR]            = "AT+UART_CUR",
    [ESP8266_CMD_UART_DEF]            = "AT+UART_DEF",
#endif
    [ESP8266_CMD_SYSRAM]              = "AT+SYSRAM",
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI || ESP8266_ENABLE_PERSISTENT_CONFIG
    [ESP8266_CMD_SYSSTORE]            = "AT+SYSSTORE",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_SLEEP
    [ESP8266_CMD_SLEEP]               = "AT+SLEEP",
    [ESP8266_CMD_GSLP]                = "AT+GSLP",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI
    [ESP8266_CMD_CWMODE]              = "AT+CWMODE",
    [ESP8266_CMD_CWSTATE]             = "AT+CWSTATE",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_STA
    [ESP8266_CMD_CWJAP]               = "AT+CWJAP",
    [ESP8266_CMD_CWQAP]               = "AT+CWQAP",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_SCAN
    [ESP8266_CMD_CWLAP]               = "AT+CWLAP",
    [ESP8266_CMD_CWLAPOPT]            = "AT+CWLAPOPT",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_AP
    [ESP8266_CMD_CWSAP]               = "AT+CWSAP",
    [ESP8266_CMD_CWLIF]               = "AT+CWLIF",
    [ESP8266_CMD_CWQIF]               = "AT+CWQIF",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI
    [ESP8266_CMD_CWDHCP]              = "AT+CWDHCP",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_AP
    [ESP8266_CMD_CWDHCPS]             = "AT+CWDHCPS",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_STA
    [ESP8266_CMD_CWAUTOCONN]          = "AT+CWAUTOCONN",
    [ESP8266_CMD_CWRECONNCFG]         = "AT+CWRECONNCFG",
    [ESP8266_CMD_CWHOSTNAME]          = "AT+CWHOSTNAME",
    [ESP8266_CMD_CIPSTA]              = "AT+CIPSTA",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_AP
    [ESP8266_CMD_CIPAP]               = "AT+CIPAP",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_STA
    [ESP8266_CMD_CIPSTAMAC]           = "AT+CIPSTAMAC",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI_AP
    [ESP8266_CMD_CIPAPMAC]            = "AT+CIPAPMAC",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_IPV6
    [ESP8266_CMD_CIPV6]               = "AT+CIPV6",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK
    [ESP8266_CMD_CIPSTATE]            = "AT+CIPSTATE",
    [ESP8266_CMD_CIPSTATUS]           = "AT+CIPSTATUS",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    [ESP8266_CMD_CIPSTART]            = "AT+CIPSTART",
    [ESP8266_CMD_CIPSTARTEX]          = "AT+CIPSTARTEX",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK
    [ESP8266_CMD_CIPCLOSE]            = "AT+CIPCLOSE",
    [ESP8266_CMD_CIPSEND]             = "AT+CIPSEND",
    [ESP8266_CMD_CIPSENDEX]           = "AT+CIPSENDEX",
    [ESP8266_CMD_CIPMUX]              = "AT+CIPMUX",
    [ESP8266_CMD_CIPMODE]             = "AT+CIPMODE",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_TCP_SERVER
    [ESP8266_CMD_CIPSERVER]           = "AT+CIPSERVER",
    [ESP8266_CMD_CIPSERVERMAXCONN]    = "AT+CIPSERVERMAXCONN",
    [ESP8266_CMD_CIPSTO]              = "AT+CIPSTO",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
    [ESP8266_CMD_CIFSR]               = "AT+CIFSR",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK
    [ESP8266_CMD_CIPDINFO]            = "AT+CIPDINFO",
    [ESP8266_CMD_CIPRECVMODE]         = "AT+CIPRECVMODE",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_PASSIVE_RX
    [ESP8266_CMD_CIPRECVDATA]         = "AT+CIPRECVDATA",
    [ESP8266_CMD_CIPRECVLEN]          = "AT+CIPRECVLEN",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_DNS
    [ESP8266_CMD_CIPDOMAIN]           = "AT+CIPDOMAIN",
    [ESP8266_CMD_CIPDNS]              = "AT+CIPDNS",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_PING
    [ESP8266_CMD_PING]                = "AT+PING",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_TLS
    [ESP8266_CMD_CIPSSLCCONF]         = "AT+CIPSSLCCONF",
    [ESP8266_CMD_CIPSSLCCN]           = "AT+CIPSSLCCN",
    [ESP8266_CMD_CIPSSLCSNI]          = "AT+CIPSSLCSNI",
    [ESP8266_CMD_CIPSSLCALPN]         = "AT+CIPSSLCALPN",
    [ESP8266_CMD_CIPSSLCPSK]          = "AT+CIPSSLCPSK",
#endif
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_SNTP
    [ESP8266_CMD_CIPSNTPCFG]          = "AT+CIPSNTPCFG",
    [ESP8266_CMD_CIPSNTPTIME]         = "AT+CIPSNTPTIME",
#endif
};
#endif

/* Check pointer/count coherence without assuming an address-space representation. */
static bool esp8266_storage_valid(const void *data, size_t count, size_t element_size)
{
    return (data != NULL) == (count != 0u) && count <= SIZE_MAX / element_size;
}

/* Relative deadlines use the unsigned half-range contract. */
static bool esp8266_interval_valid(uint32_t value, bool required)
{
    return value <= ESP8266_INTERVAL_MAX && (!required || value != 0u);
}

/* Check hardware declarations, not the physical state of the board. */
static bool esp8266_port_valid(const esp8266_port_t *port)
{
    const uint32_t caps = port->capabilities;
    const esp8266_optional_ops_t *ops = &port->optional;
    if ((caps & (uint32_t)~ESP8266_HW_ALL) != 0u ||
        !port->required.read_rx || !port->required.write_tx || !port->required.now_ms) {
        return false;
    }
    if (((caps & ESP8266_HW_ENABLE) && !ops->set_enabled) ||
        ((caps & ESP8266_HW_RESET) && !ops->set_reset_asserted) ||
        ((caps & ESP8266_HW_POWER) && !ops->set_powered) ||
        ((caps & ESP8266_HW_ABORT) && !ops->request_abort) ||
        ((caps & ESP8266_HW_TX_QUIESCENCE) && !ops->query_tx_idle) ||
        ((caps & ESP8266_HW_RX_NOTIFICATION) && !ops->has_rx_work) ||
        ((caps & ESP8266_HW_RX_RETIREMENT) && !ops->retire_rx) ||
        ((caps & ESP8266_HW_BOOT_QUALIFICATION) && !ops->qualify_boot) ||
        ((caps & ESP8266_HW_SOFTWARE_RESET_EPOCH) && !ops->prepare_software_reset)) {
        return false;
    }
#if ESP8266_ENABLE_BOOT_MANAGEMENT
    if ((caps & ESP8266_HW_BOOT) && !ops->set_bootloader) {
#else
    if (caps & ESP8266_HW_BOOT) {
#endif
        return false;
    }
#if ESP8266_ENABLE_UART_RECONFIGURATION
    if ((caps & ESP8266_HW_RECONFIGURE) && !ops->configure_uart) {
#else
    if (caps & ESP8266_HW_RECONFIGURE) {
#endif
        return false;
    }
    return esp8266_interval_valid(port->timing.reset_hold_ms, false) &&
        esp8266_interval_valid(port->timing.enable_hold_ms, false) &&
        esp8266_interval_valid(port->timing.power_off_ms, false) &&
        esp8266_interval_valid(port->timing.power_settle_ms, false) &&
        (port->flow_available & (uint32_t)~ESP8266_FLOW_RTS_CTS) == 0u &&
        ((caps & ESP8266_HW_FLOW) != 0u) == (port->flow_available != 0u);
}

/* Check host UART settings; firmware-specific limits are qualified during probe. */
static bool esp8266_uart_valid(const esp8266_config_t *config, const esp8266_port_t *port)
{
    const esp8266_uart_config_t *uart = &config->uart;
    const uint32_t binary = ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS;
    return uart->baud_rate != 0u && (uart->data_bits == 7u || uart->data_bits == 8u) &&
        ((config->features & binary) == 0u || uart->data_bits == 8u) &&
        (uart->flow & (uint32_t)~port->flow_available) == 0u &&
        (uart->stop_bits == ESP8266_STOP_1 || uart->stop_bits == ESP8266_STOP_1_5 ||
         uart->stop_bits == ESP8266_STOP_2) &&
        (uart->parity == ESP8266_PARITY_NONE || uart->parity == ESP8266_PARITY_ODD ||
         uart->parity == ESP8266_PARITY_EVEN);
}

/* Match enabled instance features to build, parent and physical prerequisites. */
static bool esp8266_features_valid(uint32_t features, uint32_t hardware)
{
    const uint32_t wifi = ESP8266_FEATURE_WIFI_STA | ESP8266_FEATURE_WIFI_AP |
        ESP8266_FEATURE_WIFI_SCAN;
    const uint32_t network = ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS;
    const uint32_t receive = ESP8266_FEATURE_PASSIVE_RX | ESP8266_FEATURE_RX_LINEAR |
        ESP8266_FEATURE_RX_RING | ESP8266_FEATURE_RX_CALLBACK;
    return (features & (uint32_t)~ESP8266_SW_COMPILED) == 0u &&
        (!(features & wifi) || (features & ESP8266_FEATURE_WIFI)) &&
        (!(features & receive) || (features & network)) &&
        (!(features & ESP8266_FEATURE_TCP_SERVER) ||
         ((features & ESP8266_FEATURE_TCP) &&
          (features & (ESP8266_FEATURE_RX_LINEAR | ESP8266_FEATURE_RX_RING)) &&
          (hardware & ESP8266_HW_TX_QUIESCENCE))) &&
        (!(features & ESP8266_FEATURE_BOOT) || (hardware & ESP8266_HW_BOOT)) &&
        (!(features & ESP8266_FEATURE_UART_RECONFIGURATION) ||
         ((hardware & ESP8266_HW_RECONFIGURE) && (hardware & ESP8266_HW_TX_QUIESCENCE)));
}

/* Require writable scratch storage without allocating or probing user memory. */
static bool esp8266_workspace_valid(const esp8266_config_t *config)
{
    const esp8266_workspace_t *work = &config->workspace;
    if (!work->line.data || !work->line.capacity || !work->command.data ||
        work->command.capacity < 4u || !work->rx_chunk.data || !work->rx_chunk.capacity ||
        !esp8266_span_disjoint(work->line.data, work->line.capacity,
                                work->command.data, work->command.capacity) ||
        !esp8266_span_disjoint(work->line.data, work->line.capacity,
                                work->rx_chunk.data, work->rx_chunk.capacity) ||
        !esp8266_span_disjoint(work->command.data, work->command.capacity,
                                work->rx_chunk.data, work->rx_chunk.capacity)) {
        return false;
    }
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    const uint32_t tx = ESP8266_FEATURE_TX_COPY | ESP8266_FEATURE_TX_STREAM;
    if (!esp8266_storage_valid(work->tx_chunk.data, work->tx_chunk.capacity, 1u) ||
        ((config->features & tx) && !work->tx_chunk.data) ||
        !esp8266_span_disjoint(work->tx_chunk.data, work->tx_chunk.capacity,
                                work->line.data, work->line.capacity) ||
        !esp8266_span_disjoint(work->tx_chunk.data, work->tx_chunk.capacity,
                                work->command.data, work->command.capacity) ||
        !esp8266_span_disjoint(work->tx_chunk.data, work->tx_chunk.capacity,
                                work->rx_chunk.data, work->rx_chunk.capacity)) {
        return false;
    }
#endif
    return true;
}

/* Inactive deadlines may be zero; no configured deadline can exceed the half-range. */
static bool esp8266_timeouts_valid(const esp8266_config_t *config)
{
    const esp8266_timeout_config_t *t = &config->timeouts;
    const uint32_t payload = ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS |
        ESP8266_FEATURE_CUSTOM_AT;
    const bool sends = (config->features & payload) != 0u;
    const bool recovery = config->recovery.method_count != 0u;
    return esp8266_interval_valid(t->tx_ms, true) &&
        esp8266_interval_valid(t->command_ms, true) &&
        esp8266_interval_valid(t->overall_ms, true) &&
        esp8266_interval_valid(t->frame_ms, true) &&
        esp8266_interval_valid(t->prompt_ms, sends) &&
        esp8266_interval_valid(t->send_result_ms, sends) &&
        esp8266_interval_valid(t->boot_ms, recovery) &&
        esp8266_interval_valid(t->recovery_ms, recovery);
}

/* A table is sparse, but its declared extent cannot exceed the stable ID space. */
static bool esp8266_command_table_valid(const esp8266_command_table_t *table)
{
    return esp8266_storage_valid(table->entries, table->count, sizeof(*table->entries)) &&
        table->count <= (size_t)ESP8266_CMD_COUNT;
}

/* Validate rule metadata without asserting support by the connected firmware. */
static bool esp8266_rule_valid(const esp8266_command_rule_t *r)
{
    const uint32_t fw_all = (ESP8266_FW_UDP_DATAGRAM << 1) - UINT32_C(1);
    const uint32_t effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK |
        ESP8266_AT_EFFECT_PARSER | ESP8266_AT_EFFECT_UART | ESP8266_AT_EFFECT_PERSISTENT |
        ESP8266_AT_EFFECT_RESET;
    return !r->supported || ((r->required_capabilities & (uint32_t)~fw_all) == 0u &&
        (r->effects & (uint32_t)~effects) == 0u &&
        (unsigned int)r->completion <= (unsigned int)ESP8266_COMPLETION_CUSTOM &&
        (unsigned int)r->syntax <= (unsigned int)ESP8266_AT_SYNTAX_CUSTOM);
}

/* Validate both representations before any use or callback. */
static bool esp8266_profile_rules_valid(const esp8266_profile_t *profile)
{
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    if (!esp8266_storage_valid(profile->compact_rules, profile->compact_rule_count,
                               sizeof(*profile->compact_rules)) ||
        profile->compact_rule_count > (size_t)ESP8266_CMD_COUNT * ESP8266_AT_TYPE_COUNT ||
        (profile->compact_rule_count && (profile->rules || profile->rule_count))) {
        return false;
    }
    for (size_t i = 0u; i < profile->compact_rule_count; ++i) {
        const esp8266_compact_rule_t *r = &profile->compact_rules[i];
        if (r->id >= (unsigned int)ESP8266_CMD_COUNT ||
            r->form >= (unsigned int)ESP8266_AT_TYPE_COUNT ||
            !r->rule.supported || !esp8266_rule_valid(&r->rule)) {
            return false;
        }
        if (i) {
            const esp8266_compact_rule_t *prev = r - 1;
            if (prev->id > r->id || (prev->id == r->id && prev->form >= r->form)) {
                return false;
            }
        }
    }
#endif
    for (size_t i = 0u; i < profile->rule_count; ++i) {
        for (size_t j = 0u; j < (size_t)ESP8266_AT_TYPE_COUNT; ++j) {
            const esp8266_command_rule_t *r = &profile->rules[i][j];
            if (!esp8266_rule_valid(r)) {
                return false;
            }
        }
    }
    return true;
}

/* Check descriptor shape and compiled grammar without asserting firmware identity. */
static bool esp8266_profile_valid(const esp8266_profile_t *profile)
{
    if (!profile || !esp8266_command_table_valid(&profile->commands) ||
        !esp8266_storage_valid(profile->rules, profile->rule_count, sizeof(*profile->rules)) ||
        profile->rule_count > (size_t)ESP8266_CMD_COUNT ||
        !profile->identity.data || !profile->identity.length ||
        (profile->capabilities.supported & (uint32_t)~profile->capabilities.known) != 0u ||
        (profile->capabilities.known &
         (uint32_t)~((ESP8266_FW_UDP_DATAGRAM << 1) - UINT32_C(1))) != 0u ||
        !esp8266_profile_rules_valid(profile)) {
        return false;
    }
    if (profile->family == ESP8266_FIRMWARE_CUSTOM && !ESP8266_ENABLE_CUSTOM_PROFILE) {
        return false;
    }
    switch (profile->grammar) {
    case ESP8266_GRAMMAR_ESP_AT_2_3:
        return ESP8266_ENABLE_PROFILE_ESP_AT_2_3 &&
            (profile->family == ESP8266_FIRMWARE_ESP_AT ||
             profile->family == ESP8266_FIRMWARE_CUSTOM);
    case ESP8266_GRAMMAR_ESP_AT_2_2:
        return ESP8266_ENABLE_PROFILE_ESP_AT_2_2 &&
            (profile->family == ESP8266_FIRMWARE_ESP_AT ||
             profile->family == ESP8266_FIRMWARE_CUSTOM);
    case ESP8266_GRAMMAR_NONOS_AT:
        return ESP8266_ENABLE_PROFILE_NONOS_AT &&
            (profile->family == ESP8266_FIRMWARE_NONOS_AT ||
             profile->family == ESP8266_FIRMWARE_CUSTOM);
    default:
        return false;
    }
}

/* Registry matching itself belongs to start/probe, not software initialization. */
static bool esp8266_profiles_valid(const esp8266_config_t *config)
{
    const esp8266_profile_registry_t *registry = &config->profile_registry;
    if (!esp8266_command_table_valid(&config->command_table) ||
        !esp8266_storage_valid(registry->profiles, registry->count, sizeof(*registry->profiles))) {
        return false;
    }
    bool custom = false;
    for (size_t i = 0u; i < registry->count; ++i) {
        if (!esp8266_profile_valid(registry->profiles[i])) {
            return false;
        }
        custom = custom || registry->profiles[i]->family == ESP8266_FIRMWARE_CUSTOM;
    }
    switch (config->profile) {
    case ESP8266_PROFILE_AUTO:
        return true;
    case ESP8266_PROFILE_ESP_AT:
        return ESP8266_ENABLE_PROFILE_ESP_AT_2_3 || ESP8266_ENABLE_PROFILE_ESP_AT_2_2;
    case ESP8266_PROFILE_NONOS_AT:
        return ESP8266_ENABLE_PROFILE_NONOS_AT != 0;
    case ESP8266_PROFILE_CUSTOM:
        return ESP8266_ENABLE_CUSTOM_PROFILE && custom;
    default:
        return false;
    }
}

/* Selected physical methods need a usable actuator and old TX/RX retirement evidence. */
static bool esp8266_recovery_method_valid(
    esp8266_recovery_method_t method,
    const esp8266_port_t *port
)
{
    const uint32_t caps = port->capabilities;
    const esp8266_port_timing_t *timing = &port->timing;
    if (method == ESP8266_RECOVERY_SOFTWARE) {
        return ESP8266_ENABLE_SOFTWARE_RESET != 0;
    }
    if (!(caps & ESP8266_HW_TX_QUIESCENCE) || !(caps & ESP8266_HW_RX_RETIREMENT) ||
        !(caps & ESP8266_HW_BOOT_QUALIFICATION)) {
        return false;
    }
    switch (method) {
    case ESP8266_RECOVERY_RESET:
        return (caps & ESP8266_HW_RESET) && esp8266_interval_valid(timing->reset_hold_ms, true);
    case ESP8266_RECOVERY_ENABLE:
        return (caps & ESP8266_HW_ENABLE) && esp8266_interval_valid(timing->enable_hold_ms, true);
#if ESP8266_ENABLE_POWER_CYCLE
    case ESP8266_RECOVERY_POWER_CYCLE:
        return (caps & ESP8266_HW_POWER) && esp8266_interval_valid(timing->power_off_ms, true) &&
            esp8266_interval_valid(timing->power_settle_ms, true);
#endif
    default:
        return false;
    }
}

/* A reset attachment cannot rely on sending AT+RST into an untrusted stream. */
static bool esp8266_recovery_valid(const esp8266_config_t *config, const esp8266_port_t *port)
{
    const esp8266_recovery_config_t *r = &config->recovery;
    if (!esp8266_storage_valid(r->methods, r->method_count, sizeof(*r->methods)) ||
        (r->method_count != 0u) != (r->max_attempts != 0u) ||
        !esp8266_interval_valid(r->backoff_ms, false)) {
        return false;
    }
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (r->automatic != ((config->features & ESP8266_FEATURE_AUTO_RECOVERY) != 0u) ||
        (r->automatic && !r->method_count)) {
        return false;
    }
#endif
    bool physical = false;
    for (size_t i = 0u; i < r->method_count; ++i) {
        if (!esp8266_recovery_method_valid(r->methods[i], port)) {
            return false;
        }
        physical = physical || r->methods[i] != ESP8266_RECOVERY_SOFTWARE;
    }
    return config->attach_mode == ESP8266_ATTACH_NONE ||
        config->attach_mode == ESP8266_ATTACH_CLEAN_SESSION ||
        (config->attach_mode == ESP8266_ATTACH_CONTROLLED_RESET && physical);
}

#if ESP8266_ENABLE_WIFI
/* Requested mode is distinct from observed Wi-Fi state. */
static bool esp8266_wifi_valid(const esp8266_config_t *config)
{
    const uint32_t f = config->features;
    switch (config->wifi.mode) {
    case ESP8266_WIFI_MODE_UNKNOWN:
        return true;
    case ESP8266_WIFI_MODE_DISABLED:
        return (f & ESP8266_FEATURE_WIFI) != 0u;
    case ESP8266_WIFI_MODE_STATION:
        return (f & ESP8266_FEATURE_WIFI_STA) != 0u;
    case ESP8266_WIFI_MODE_SOFTAP:
        return (f & ESP8266_FEATURE_WIFI_AP) != 0u;
    case ESP8266_WIFI_MODE_STA_AP:
        return (f & ESP8266_FEATURE_WIFI_STA) && (f & ESP8266_FEATURE_WIFI_AP);
    default:
        return false;
    }
}
#endif

#if ESP8266_ENABLE_NETWORK
/* Validate per-slot storage independently of firmware and negotiated receive grammar. */
static bool esp8266_rx_storage_valid(const esp8266_rx_config_t *rx, uint32_t features)
{
    if (rx->overflow != ESP8266_RX_OVERFLOW_INVALIDATE &&
        rx->overflow != ESP8266_RX_OVERFLOW_DROP_NEW &&
        rx->overflow != ESP8266_RX_OVERFLOW_BACKPRESSURE) {
        return false;
    }
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    if (!esp8266_storage_valid(rx->buffer.data, rx->buffer.capacity, 1u)) {
        return false;
    }
#endif
#if ESP8266_ENABLE_UDP
    const esp8266_datagram_storage_t *d = &rx->datagrams;
    if (!esp8266_storage_valid(d->payload.data, d->payload.capacity, 1u) ||
        !esp8266_storage_valid(d->descriptors, d->descriptor_capacity, sizeof(*d->descriptors)) ||
        ((d->payload.data != NULL) != (d->descriptors != NULL)) ||
        (d->payload.data && !(features & ESP8266_FEATURE_UDP))) {
        return false;
    }
#endif
    (void)features;
    switch (rx->mode) {
    case ESP8266_RX_STORAGE_NONE:
        return true;
#if ESP8266_ENABLE_UDP
    case ESP8266_RX_STORAGE_DATAGRAM:
        return (features & ESP8266_FEATURE_UDP) && d->payload.data && d->descriptors;
#endif
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
    case ESP8266_RX_STORAGE_LINEAR:
        return (features & ESP8266_FEATURE_RX_LINEAR) && rx->buffer.data;
#endif
#if ESP8266_ENABLE_RX_RING_BUFFER
    case ESP8266_RX_STORAGE_RING:
        return (features & ESP8266_FEATURE_RX_RING) && rx->buffer.data;
#endif
#if ESP8266_ENABLE_RX_CALLBACK
    case ESP8266_RX_STORAGE_APPLICATION:
        return (features & ESP8266_FEATURE_RX_CALLBACK) && rx->callback;
#endif
    default:
        return false;
    }
}

/* Bounds refer to host storage; firmware capacity is not inferred here. */
static bool esp8266_network_valid(const esp8266_config_t *config)
{
    const esp8266_network_config_t *n = &config->network;
    const uint32_t transports = ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS;
#if ESP8266_ENABLE_SERVER_SHARED_RX
    const bool shared = esp8266_server_shared_rx(n);
    if (shared && (ESP8266_ENABLE_TCP_CLIENT ||
        !(config->features & ESP8266_FEATURE_TCP_SERVER) ||
        (config->features & (ESP8266_FEATURE_CUSTOM_AT | ESP8266_FEATURE_UDP |
                             ESP8266_FEATURE_TLS | ESP8266_FEATURE_PASSIVE_RX)))) {
        return false;
    }
#else
    const bool shared = false;
#endif
    if (!esp8266_storage_valid(n->connections.data, n->connections.capacity,
                               sizeof(*n->connections.data)) ||
        !esp8266_storage_valid(n->initial_rx, n->initial_rx_count, sizeof(*n->initial_rx)) ||
        (n->initial_rx_count && n->initial_rx_count != n->connections.capacity && !shared)) {
        return false;
    }
    if (!(config->features & transports)) {
        return n->connections.capacity == 0u && !n->initial_rx_count &&
            n->max_rx_chunk_size == 0u && n->max_tx_chunk_size == 0u &&
            n->connection_mode == ESP8266_CONNECTION_MODE_UNKNOWN &&
            n->rx_mode == ESP8266_RX_MODE_UNKNOWN;
    }
    if (!n->connections.capacity || !n->max_rx_chunk_size || !n->max_tx_chunk_size ||
        n->max_rx_chunk_size > config->workspace.rx_chunk.capacity ||
        (n->connection_mode != ESP8266_CONNECTION_MODE_UNKNOWN &&
         n->connection_mode != ESP8266_CONNECTION_MODE_SINGLE &&
         n->connection_mode != ESP8266_CONNECTION_MODE_MULTIPLE) ||
        (n->rx_mode != ESP8266_RX_MODE_UNKNOWN && n->rx_mode != ESP8266_RX_MODE_ACTIVE &&
         n->rx_mode != ESP8266_RX_MODE_PASSIVE) ||
        (n->rx_mode == ESP8266_RX_MODE_PASSIVE &&
         !(config->features & ESP8266_FEATURE_PASSIVE_RX))) {
        return false;
    }
#if ESP8266_ENABLE_TCP_SERVER
    if (config->features & ESP8266_FEATURE_TCP_SERVER) {
        if ((!shared && n->initial_rx_count != n->connections.capacity) ||
            n->connection_mode == ESP8266_CONNECTION_MODE_SINGLE ||
            n->rx_mode == ESP8266_RX_MODE_PASSIVE) {
            return false;
        }
        for (size_t i = 0u; i < n->initial_rx_count; ++i) {
            const esp8266_rx_config_t *rx = &n->initial_rx[i];
            if (rx->mode != ESP8266_RX_STORAGE_LINEAR &&
                rx->mode != ESP8266_RX_STORAGE_RING) {
                return false;
            }
        }
    }
#endif
    for (size_t i = 0u; i < n->initial_rx_count; ++i) {
        if (!esp8266_rx_storage_valid(&n->initial_rx[i], config->features) ||
            (n->initial_rx[i].overflow == ESP8266_RX_OVERFLOW_BACKPRESSURE &&
             n->rx_mode == ESP8266_RX_MODE_ACTIVE && !(config->uart.flow & ESP8266_FLOW_RTS))) {
            return false;
        }
    }
    return true;
}
#endif

/* Optional resources require matching instance flags and coherent descriptors. */
static bool esp8266_diagnostics_valid(const esp8266_config_t *config)
{
    (void)config;
#if ESP8266_ENABLE_STATISTICS
    if ((config->statistics != NULL) != ((config->features & ESP8266_FEATURE_STATISTICS) != 0u)) {
        return false;
    }
#endif
#if ESP8266_ENABLE_LOGGING
    const esp8266_log_config_t *log = &config->logging;
    if ((unsigned int)log->level > (unsigned int)ESP8266_LOG_TRACE ||
        ((config->features & ESP8266_FEATURE_LOGGING) != 0u) !=
        (log->callback != NULL && log->level != ESP8266_LOG_NONE) ||
        (log->level != ESP8266_LOG_NONE && !log->callback)) {
        return false;
    }
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    const esp8266_event_storage_t *e = &config->event_storage;
    if (!esp8266_storage_valid(e->data, e->capacity, sizeof(*e->data)) ||
        ((e->data != NULL) != ((config->features & ESP8266_FEATURE_EVENT_QUEUE) != 0u))) {
        return false;
    }
#endif
    return true;
}

/* Validate first: no callback or caller-storage mutation on rejected configuration. */
static bool esp8266_config_valid(const esp8266_config_t *config, const esp8266_port_t *port)
{
    return esp8266_port_valid(port) && esp8266_uart_valid(config, port) &&
        esp8266_features_valid(config->features, port->capabilities) &&
        esp8266_workspace_valid(config) && esp8266_timeouts_valid(config) &&
        esp8266_profiles_valid(config) && esp8266_recovery_valid(config, port) &&
        esp8266_diagnostics_valid(config)
#if ESP8266_ENABLE_WIFI
        && esp8266_wifi_valid(config)
#endif
#if ESP8266_ENABLE_NETWORK
        && esp8266_network_valid(config)
#endif
        ;
}

/* =========================================================================
 * API 01: esp8266_init
 * ========================================================================= */

/* Commit only after validation; initialize typed records, not raw object representations. */
#if ESP8266_ENABLE_NETWORK
static void esp8266_initialize_connections(const esp8266_network_config_t *n)
{
    for (size_t i = 0u; i < n->connections.capacity; ++i) {
        n->connections.data[i] = (esp8266_connection_t){0};
        if (n->initial_rx_count != 0u) {
#if ESP8266_ENABLE_SERVER_SHARED_RX
            const size_t slot = esp8266_server_shared_rx(n) ? 0u : i;
#else
            const size_t slot = i;
#endif
            n->connections.data[i].rx = n->initial_rx[slot];
        }
    }
}
#endif

static void esp8266_initialize_storage(esp8266_handle_t *handle)
{
    (void)handle;
#if ESP8266_ENABLE_NETWORK
    esp8266_initialize_connections(&handle->config.network);
#endif
#if ESP8266_ENABLE_STATISTICS
    if (handle->config.statistics) {
        *handle->config.statistics = (esp8266_statistics_t){0};
    }
#endif
}

esp8266_status_t esp8266_init(
    esp8266_handle_t *handle,
    const esp8266_config_t *config,
    const esp8266_port_t *port
)
{
    if (!handle || !config || !port) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state != ESP8266_STATE_UNINITIALIZED || handle->port != NULL) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!esp8266_config_valid(config, port)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }

    *handle = (esp8266_handle_t){0};
    handle->port = port;
    handle->config = *config;
    handle->next_transaction_id = 1u;
    esp8266_initialize_storage(handle);
    handle->state = ESP8266_STATE_UNSYNCHRONIZED;
    return ESP8266_OK;
}

/* =========================================================================
 * API 02: esp8266_deinit
 * ========================================================================= */

/* Reject operations that still own resources or have an unread terminal result. */
static bool esp8266_operation_busy(const esp8266_handle_t *handle)
{
#if ESP8266_ENABLE_TCP_SERVER
    if (handle->network.server.executor_active) {
        return true;
    }
#endif
    return handle->state == ESP8266_STATE_PROBING ||
           handle->state == ESP8266_STATE_RECOVERING ||
           handle->transaction.state != ESP8266_TRANSACTION_IDLE ||
           handle->terminal.state != ESP8266_MAILBOX_EMPTY ||
           handle->recovery.deadline_valid;
}

/* Observe old driver TX only when its completion has not been established. */
static esp8266_status_t esp8266_deinit_check_tx(const esp8266_handle_t *handle)
{
    const esp8266_port_t *port = handle->port;

    if (!handle->tx_quiescence_required) {
        return ESP8266_OK;
    }
    if (!(port->capabilities & ESP8266_HW_TX_QUIESCENCE)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!port->optional.query_tx_idle) {
        return ESP8266_ERROR_PORT;
    }

    switch (port->optional.query_tx_idle(port->context)) {
    case ESP8266_IO_OK:
        return ESP8266_OK;
    case ESP8266_IO_BUSY:
        return ESP8266_ERROR_BUSY;
    default:
        return ESP8266_ERROR_PORT;
    }
}

esp8266_status_t esp8266_deinit(esp8266_handle_t *handle)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (esp8266_operation_busy(handle)) {
        return ESP8266_ERROR_BUSY;
    }
#if ESP8266_ENABLE_TCP_SERVER
    /* Detaching must not silently discard a retained parent result.
     * Keep this guard local: recovery must remain possible before take.
     */
    if (handle->server_result.pending) {
        return ESP8266_ERROR_BUSY;
    }
#endif
    if (handle->state != ESP8266_STATE_UNSYNCHRONIZED &&
        handle->state != ESP8266_STATE_READY && handle->state != ESP8266_STATE_FAULT) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    const esp8266_status_t status = esp8266_deinit_check_tx(handle);
    if (status != ESP8266_OK) {
        return status;
    }

    *handle = (esp8266_handle_t){0};
    return ESP8266_OK;
}

/* =========================================================================
 * API 03: esp8266_start
 * ========================================================================= */

/* A bootstrap stem must exactly match the qualified standard execute form. */
static bool esp8266_bootstrap_stem_valid(const char *stem, const char *expected)
{
    if (!stem) {
        return false;
    }
    while (*expected != '\0') {
        if (*stem != *expected) {
            return false;
        }
        ++stem;
        ++expected;
    }
    return *stem == '\0';
}

/* The pre-profile source is explicit; never fill missing user entries from defaults. */
static esp8266_status_t esp8266_start_bootstrap(const esp8266_config_t *config)
{
    const esp8266_command_table_t *table = &config->command_table;
    if (table->entries) {
        if (table->count <= (size_t)ESP8266_CMD_GMR ||
            !esp8266_bootstrap_stem_valid(table->entries[ESP8266_CMD_AT], "AT") ||
            !esp8266_bootstrap_stem_valid(table->entries[ESP8266_CMD_GMR], "AT+GMR")) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
        return ESP8266_OK;
    }
    if (config->profile == ESP8266_PROFILE_CUSTOM || !ESP8266_ENABLE_DEFAULT_COMMAND_TABLE) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return ESP8266_OK;
}

/* A compiled candidate is not an identified firmware or proven runtime capability. */
static bool esp8266_start_profile_available(const esp8266_config_t *config)
{
    switch (config->profile) {
    case ESP8266_PROFILE_AUTO:
        return ESP8266_ENABLE_PROFILE_ESP_AT_2_3 || ESP8266_ENABLE_PROFILE_ESP_AT_2_2 ||
            ESP8266_ENABLE_PROFILE_NONOS_AT;
    case ESP8266_PROFILE_ESP_AT:
        return ESP8266_ENABLE_PROFILE_ESP_AT_2_3 || ESP8266_ENABLE_PROFILE_ESP_AT_2_2;
    case ESP8266_PROFILE_NONOS_AT:
        return ESP8266_ENABLE_PROFILE_NONOS_AT != 0;
    case ESP8266_PROFILE_CUSTOM:
        /* init has validated a custom registry entry and its built-in grammar. */
        return ESP8266_ENABLE_CUSTOM_PROFILE && config->profile_registry.count != 0u;
    default:
        return false;
    }
}

/* Skip software reset: command framing is not trusted before initial attachment. */
static bool esp8266_start_physical_method(const esp8266_config_t *config, size_t *index)
{
    const esp8266_recovery_config_t *recovery = &config->recovery;
    for (size_t i = 0u; i < recovery->method_count; ++i) {
        if (recovery->methods[i] != ESP8266_RECOVERY_SOFTWARE) {
            *index = i;
            return true;
        }
    }
    return false;
}

/* Check the initial-only admission boundary before any callback or mutation. */
static esp8266_status_t esp8266_start_validate(const esp8266_handle_t *handle)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (esp8266_operation_busy(handle)) {
        return ESP8266_ERROR_BUSY;
    }
    if (handle->state != ESP8266_STATE_UNSYNCHRONIZED ||
        handle->start_phase != ESP8266_START_NOT_REQUESTED || handle->session_id != 0u ||
        handle->synchronized || handle->tx_quiescence_required || handle->fault.latched) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (handle->config.attach_mode != ESP8266_ATTACH_CLEAN_SESSION &&
        handle->config.attach_mode != ESP8266_ATTACH_CONTROLLED_RESET) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    if (!esp8266_start_profile_available(&handle->config)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (handle->config.workspace.command.capacity < sizeof("AT+GMR\r\n") - 1u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    return esp8266_start_bootstrap(&handle->config);
}

#if ESP8266_ENABLE_EVENT_QUEUE
/* Enqueue one optional hint after its authoritative state has been committed. */
static void esp8266_event_enqueue(
    esp8266_handle_t *handle,
    const esp8266_event_t *event
)
{
    const esp8266_event_storage_t *storage = &handle->config.event_storage;
    esp8266_event_queue_context_t *queue = &handle->event_queue;
    if (!(handle->config.features & ESP8266_FEATURE_EVENT_QUEUE)) {
        return;
    }
    if (queue->count == storage->capacity ||
        (handle->process_event_budget_active && !handle->process_events_remaining)) {
        handle->event_loss = true;
        if (handle->dropped_events != UINT32_MAX) {
            ++handle->dropped_events;
        }
        return;
    }
    storage->data[queue->head] = *event;
    ++queue->head;
    if (queue->head == storage->capacity) {
        queue->head = 0u;
    }
    ++queue->count;
    if (handle->process_event_budget_active) {
        --handle->process_events_remaining;
    }
}

/* Publish one optional state event; never block or overwrite a queued event. */
static void esp8266_state_event(
    esp8266_handle_t *handle,
    esp8266_state_t previous,
    esp8266_time_t now
)
{
    const esp8266_event_t event = {
        .data.state = {previous, handle->state},
        .timestamp_ms = now,
        .session_id = handle->session_id,
        .type = ESP8266_EVENT_STATE_CHANGED
    };
    esp8266_event_enqueue(handle, &event);
}
#endif

/* Report admission after committing the lifecycle; optional callbacks cannot veto it. */
static void esp8266_state_notify_budgeted(
    esp8266_handle_t *handle,
    esp8266_state_t previous,
    esp8266_time_t now,
    bool allow_event
)
{
    (void)handle;
    (void)previous;
    (void)now;
    (void)allow_event;
#if ESP8266_ENABLE_EVENT_QUEUE
    if (allow_event) {
        esp8266_state_event(handle, previous, now);
    } else if (handle->config.features & ESP8266_FEATURE_EVENT_QUEUE) {
        handle->event_loss = true;
        if (handle->dropped_events != UINT32_MAX) {
            ++handle->dropped_events;
        }
    }
#endif
#if ESP8266_ENABLE_LOGGING
    const esp8266_log_config_t *log = &handle->config.logging;
    if ((handle->config.features & ESP8266_FEATURE_LOGGING) &&
        log->level >= ESP8266_LOG_INFO) {
        const esp8266_log_record_t record = {
            .timestamp_ms = now,
            .session_id = handle->session_id,
            .value = (uint32_t)handle->state,
            .level = ESP8266_LOG_INFO,
            .code = ESP8266_LOG_CODE_STATE_CHANGED,
            .status = ESP8266_PENDING
        };
        log->callback(log->user_context, &record);
    }
#endif
}

static void esp8266_state_notify(
    esp8266_handle_t *handle, esp8266_state_t previous, esp8266_time_t now
)
{
    esp8266_state_notify_budgeted(handle, previous, now, true);
}

esp8266_status_t esp8266_start(esp8266_handle_t *handle)
{
    const esp8266_status_t status = esp8266_start_validate(handle);
    if (status != ESP8266_OK) {
        return status;
    }

    const bool reset = handle->config.attach_mode == ESP8266_ATTACH_CONTROLLED_RESET;
    size_t method_index = 0u;
    if (reset && !esp8266_start_physical_method(&handle->config, &method_index)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }

    const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
    const uint32_t interval = reset ? handle->config.timeouts.recovery_ms :
        handle->config.timeouts.overall_ms;
    handle->start_deadline_ms = (esp8266_time_t)(now + interval);
    handle->start_phase = ESP8266_START_QUEUED;
    handle->state = reset ? ESP8266_STATE_RECOVERING : ESP8266_STATE_PROBING;
    if (reset) {
        handle->recovery.method_index = method_index;
        handle->parser.state = ESP8266_PARSER_LOST;
    }
    esp8266_state_notify(handle, ESP8266_STATE_UNSYNCHRONIZED, now);
    return ESP8266_PENDING;
}

/* =========================================================================
 * API 04: esp8266_recover
 * ========================================================================= */

#if ESP8266_ENABLE_SOFTWARE_RESET || ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI
/* Software reset needs a previously trusted command boundary, not just an idle slot. */
static bool esp8266_recovery_boundary_valid(const esp8266_handle_t *handle)
{
    const esp8266_parser_context_t *parser = &handle->parser;
    return handle->state == ESP8266_STATE_READY && handle->synchronized &&
        handle->session_id != 0u && !handle->fault.latched &&
        !handle->tx_quiescence_required && parser->state == ESP8266_PARSER_TEXT &&
        parser->line_length == 0u && !parser->cr_pending &&
        parser->chunk_offset == parser->chunk_length &&
        parser->frame_remaining == 0u && !parser->frame_deadline_valid;
}
#endif

#if ESP8266_ENABLE_SOFTWARE_RESET
/* Do not infer reset support from a command name or mix sparse command tables. */
static bool esp8266_software_port_valid(const esp8266_port_t *port)
{
    const uint32_t required = ESP8266_HW_TX_QUIESCENCE |
        ESP8266_HW_BOOT_QUALIFICATION | ESP8266_HW_SOFTWARE_RESET_EPOCH;
    return (port->capabilities & required) == required &&
        port->optional.query_tx_idle && port->optional.qualify_boot &&
        port->optional.prepare_software_reset;
}

static bool esp8266_software_profile_valid(const esp8266_handle_t *handle)
{
    const esp8266_profile_t *profile = handle->profile;
    if (!profile || profile->limits.max_command_length < sizeof("AT+RST\r\n") - 1u) {
        return false;
    }

    const esp8266_command_rule_t *rule =
        esp8266_profile_rule(profile, ESP8266_CMD_RST, ESP8266_AT_EXECUTE);
    if (!rule) {
        return false;
    }
    const uint32_t required = rule->required_capabilities | ESP8266_FW_BASE_AT |
        ESP8266_FW_NORMAL_MODE;
    if (!rule->supported || rule->syntax != ESP8266_AT_SYNTAX_STANDARD ||
        rule->completion != ESP8266_COMPLETION_OK_ERROR ||
        !(rule->effects & ESP8266_AT_EFFECT_RESET) ||
        (rule->effects & ESP8266_AT_EFFECT_PERSISTENT) ||
        (handle->firmware_caps.known & required) != required ||
        (handle->firmware_caps.supported & required) != required) {
        return false;
    }

    const esp8266_command_table_t *table = &handle->config.command_table;
    if (!table->entries) {
        table = &profile->commands;
    }
    /* Until the built-in profile supplies a qualified table, fail closed. */
    return table->entries && table->count > (size_t)ESP8266_CMD_RST &&
        esp8266_bootstrap_stem_valid(table->entries[ESP8266_CMD_RST], "AT+RST");
}

static bool esp8266_recovery_software_valid(const esp8266_handle_t *handle)
{
    return esp8266_recovery_boundary_valid(handle) &&
        esp8266_software_port_valid(handle->port) && esp8266_software_profile_valid(handle);
}

#endif

/* Select the first eligible policy entry; re-evaluate later attempts in process. */
static bool esp8266_recovery_select(const esp8266_handle_t *handle, size_t *index)
{
    const esp8266_recovery_config_t *policy = &handle->config.recovery;
    for (size_t i = 0u; i < policy->method_count; ++i) {
        const esp8266_recovery_method_t method = policy->methods[i];
#if ESP8266_ENABLE_SOFTWARE_RESET
        const bool eligible = method == ESP8266_RECOVERY_SOFTWARE ?
            esp8266_recovery_software_valid(handle) :
            esp8266_recovery_method_valid(method, handle->port);
#else
        const bool eligible = esp8266_recovery_method_valid(method, handle->port);
#endif
        if (eligible) {
            *index = i;
            return true;
        }
    }
    return false;
}

/* Held or uncertain physical controls require explicit application restoration. */
static bool esp8266_recovery_control_safe(const esp8266_handle_t *handle)
{
    switch (handle->recovery.physical_phase) {
    case ESP8266_PHYSICAL_IDLE:
    case ESP8266_PHYSICAL_ARM_SETTLE:
    case ESP8266_PHYSICAL_SETTLE:
    case ESP8266_PHYSICAL_DONE:
        return true;
    default:
        return false;
    }
}

/* Check admission without observing hardware or mutating any borrowed storage. */
static esp8266_status_t esp8266_recover_validate(const esp8266_handle_t *handle)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (esp8266_operation_busy(handle)) {
        return ESP8266_ERROR_BUSY;
    }
    if (handle->state != ESP8266_STATE_READY && handle->state != ESP8266_STATE_FAULT &&
        handle->state != ESP8266_STATE_UNSYNCHRONIZED) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (handle->session_id == UINT32_MAX) {
        return ESP8266_ERROR_ID_EXHAUSTED;
    }
    if (!esp8266_recovery_control_safe(handle)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!handle->config.recovery.method_count ||
        !esp8266_start_profile_available(&handle->config)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (handle->config.workspace.command.capacity < sizeof("AT+GMR\r\n") - 1u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    return esp8266_start_bootstrap(&handle->config);
}

static esp8266_status_t esp8266_recover_admit(esp8266_handle_t *handle, bool allow_event)
{
    const esp8266_status_t status = esp8266_recover_validate(handle);
    if (status != ESP8266_OK) {
        return status;
    }

    size_t index = 0u;
    if (!esp8266_recovery_select(handle, &index)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
    const esp8266_state_t previous = handle->state;
    handle->recovery = (esp8266_recovery_context_t){
        .method_index = index,
        .deadline_ms = (esp8266_time_t)(now + handle->config.timeouts.recovery_ms),
        .deadline_valid = true
    };
    handle->start_phase = ESP8266_START_FINISHED;
    handle->synchronized = false;
    handle->state = ESP8266_STATE_RECOVERING;
    if (handle->config.recovery.methods[index] != ESP8266_RECOVERY_SOFTWARE) {
        handle->parser.state = ESP8266_PARSER_LOST;
    }
#if ESP8266_ENABLE_NETWORK
    handle->network.table_valid = false;
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
    handle->auto_recovery_due_valid = false;
    handle->auto_recovery_wait_result = false;
#endif
    esp8266_state_notify_budgeted(handle, previous, now, allow_event);
    return ESP8266_PENDING;
}

esp8266_status_t esp8266_recover(esp8266_handle_t *handle)
{
    return esp8266_recover_admit(handle, true);
}

#if ESP8266_ENABLE_AUTO_RECOVERY
static bool esp8266_auto_status_eligible(esp8266_status_t status)
{
    switch (status) {
    case ESP8266_ERROR_TIMEOUT:
    case ESP8266_ERROR_UART:
    case ESP8266_ERROR_DATA_LOSS:
    case ESP8266_ERROR_PARSER:
    case ESP8266_ERROR_PROTOCOL:
    case ESP8266_ERROR_SYNC_LOST:
    case ESP8266_ERROR_CONNECTION_LOST:
        return true;
    default:
        return false;
    }
}

/* Called only on loss of an established READY session. No callbacks. */
static void esp8266_auto_schedule(esp8266_handle_t *h, esp8266_time_t now)
{
    const esp8266_recovery_config_t *r = &h->config.recovery;
    if (!r->automatic || !(h->config.features & ESP8266_FEATURE_AUTO_RECOVERY) ||
        !h->session_id || h->session_id == UINT32_MAX || !r->max_attempts ||
        !r->methods || !esp8266_recovery_control_safe(h) ||
        !esp8266_interval_valid(r->backoff_ms, false)) {
        return;
    }
    for (size_t i = 0u; i < r->method_count; ++i) {
        if (r->methods[i] != ESP8266_RECOVERY_SOFTWARE &&
            esp8266_recovery_method_valid(r->methods[i], h->port)) {
            if (h->terminal.state != ESP8266_MAILBOX_EMPTY) {
                h->auto_recovery_wait_result = true;
            } else {
                h->auto_recovery_due_ms = (esp8266_time_t)(now + r->backoff_ms);
                h->auto_recovery_due_valid = true;
            }
            return;
        }
    }
}
#endif

/* =========================================================================
 * API 05: esp8266_build_command
 * ========================================================================= */

/* Resolve one entire table, never individual missing entries. */
static esp8266_command_table_t esp8266_build_table(const esp8266_handle_t *handle)
{
    if (handle->config.command_table.entries) {
        return handle->config.command_table;
    }
    if (handle->profile->commands.entries) {
        return handle->profile->commands;
    }
#if ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
    if (handle->profile->family == ESP8266_FIRMWARE_ESP_AT &&
        handle->profile->grammar == ESP8266_GRAMMAR_ESP_AT_2_3) {
        return (esp8266_command_table_t){esp8266_default_commands, ESP8266_CMD_COUNT};
    }
#endif
    return (esp8266_command_table_t){0};
}

/* Require an established profile; construction alone does not authorize execution. */
static esp8266_status_t esp8266_build_validate(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    const esp8266_command_output_t *output
)
{
    if (!handle || !request || !output || !output->destination ||
        !output->written || !output->destination->data ||
        (request->parameters.length != 0u && !request->parameters.data) ||
        (unsigned int)request->id >= (unsigned int)ESP8266_CMD_COUNT ||
        (unsigned int)request->type >= (unsigned int)ESP8266_AT_TYPE_COUNT) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port || handle->state != ESP8266_STATE_READY || !handle->synchronized ||
        handle->session_id == 0u || handle->fault.latched) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!handle->profile || handle->profile->limits.max_command_length == 0u) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return ESP8266_OK;
}

/* A rule is authoritative only for a supported form with established capabilities. */
static const esp8266_command_rule_t *esp8266_build_rule(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request
)
{
    const esp8266_profile_t *profile = handle->profile;
    const esp8266_command_rule_t *rule = esp8266_profile_rule(profile, request->id, request->type);
    if (!rule) {
        return NULL;
    }
    const uint32_t required = rule->required_capabilities | ESP8266_FW_BASE_AT;
    if (!rule->supported || (handle->firmware_caps.known & required) != required ||
        (handle->firmware_caps.supported & required) != required) {
        return NULL;
    }
    return rule;
}

/* The parameter span is pre-encoded; reject literal controls and DEL, not UTF-8 bytes. */
static bool esp8266_build_parameters_valid(const esp8266_const_buffer_t *parameters)
{
    for (size_t i = 0u; i < parameters->length; ++i) {
        const uint8_t byte = parameters->data[i];
        if (byte < UINT8_C(0x20) || byte == UINT8_C(0x7f)) {
            return false;
        }
    }
    return true;
}

/* Determine the separator without writing output; ATE is a documented execute exception. */
static esp8266_status_t esp8266_build_separator(
    const esp8266_command_request_t *request,
    const esp8266_command_rule_t *rule,
    const char **separator,
    size_t *length
)
{
    *separator = "";
    *length = 0u;
    if (request->id == ESP8266_CMD_ATE) {
        if (rule->syntax != ESP8266_AT_SYNTAX_SUFFIX || request->type != ESP8266_AT_EXECUTE) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
        if (request->parameters.length != 1u ||
            (request->parameters.data[0] != '0' && request->parameters.data[0] != '1')) {
            return ESP8266_ERROR_INVALID_ARG;
        }
        return ESP8266_OK;
    }
    if (rule->syntax == ESP8266_AT_SYNTAX_SUFFIX) {
        return (request->type == ESP8266_AT_EXECUTE || request->type == ESP8266_AT_SET) &&
            request->parameters.length != 0u ? ESP8266_OK : ESP8266_ERROR_INVALID_ARG;
    }
    if (rule->syntax != ESP8266_AT_SYNTAX_STANDARD) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if ((request->type == ESP8266_AT_SET) != (request->parameters.length != 0u)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    switch (request->type) {
    case ESP8266_AT_QUERY:
        *separator = "?";
        *length = 1u;
        break;
    case ESP8266_AT_SET:
        *separator = "=";
        *length = 1u;
        break;
    case ESP8266_AT_TEST:
        *separator = "=?";
        *length = 2u;
        break;
    default:
        break;
    }
    return ESP8266_OK;
}

/* Bound NUL search and reject command delimiters in a stem. */
static esp8266_status_t esp8266_build_stem_length(
    const char *stem,
    size_t limit,
    size_t *length
)
{
    size_t i = 0u;
    while (i < limit) {
        const char byte = stem[i];
        if (byte == '\0') {
            break;
        }
        if (!((byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
            byte == '_' || (i == 2u && byte == '+'))) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
        ++i;
    }
    if (i == limit && stem[i] != '\0') {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    if (i < 2u || stem[0] != 'A' || stem[1] != 'T' ||
        (i > 2u && stem[2] == '+' && i == 3u)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    *length = i;
    return ESP8266_OK;
}

/* Copy a validated byte span without requiring a hosted C library. */
static void esp8266_build_copy(uint8_t *destination, const uint8_t *source, size_t length)
{
    for (size_t i = 0u; i < length; ++i) {
        destination[i] = source[i];
    }
}

/* Preflight all arithmetic; only then write the complete text and result length. */
static esp8266_status_t esp8266_build_text(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    const esp8266_command_output_t *output
)
{
    const esp8266_buffer_t *destination = output->destination;
    const esp8266_command_rule_t *rule = esp8266_build_rule(handle, request);
    const esp8266_command_table_t table = esp8266_build_table(handle);
    if (!rule || !table.entries || (size_t)request->id >= table.count ||
        !table.entries[request->id]) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const char *separator;
    size_t separator_length;
    esp8266_status_t status = esp8266_build_separator(request, rule, &separator, &separator_length);
    if (status != ESP8266_OK) {
        return status;
    }
    const uint32_t wire_limit = handle->profile->limits.max_command_length;
    if (wire_limit < 2u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    size_t limit = destination->capacity;
    if (limit > wire_limit - 2u) {
        limit = (size_t)(wire_limit - 2u);
    }
    if (separator_length > limit || request->parameters.length > limit - separator_length) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    const char *stem = table.entries[request->id];
    size_t stem_length;
    status = esp8266_build_stem_length(stem, limit - separator_length - request->parameters.length,
                                      &stem_length);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!esp8266_build_parameters_valid(&request->parameters)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (request->id == ESP8266_CMD_ATE && !esp8266_bootstrap_stem_valid(stem, "ATE")) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    esp8266_build_copy(destination->data, (const uint8_t *)stem, stem_length);
    esp8266_build_copy(destination->data + stem_length, (const uint8_t *)separator,
                       separator_length);
    esp8266_build_copy(destination->data + stem_length + separator_length,
                       request->parameters.data, request->parameters.length);
    *output->written = stem_length + separator_length + request->parameters.length;
    return ESP8266_OK;
}

esp8266_status_t esp8266_build_command(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    const esp8266_command_output_t *output
)
{
    const esp8266_status_t status = esp8266_build_validate(handle, request, output);
    if (status != ESP8266_OK) {
        return status;
    }
    return esp8266_build_text(handle, request, output);
}

/* =========================================================================
 * API 06: esp8266_submit
 * ========================================================================= */
#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK || ESP8266_ENABLE_WIFI

typedef enum {
    ESP8266_SUBMIT_TYPED = 0,
    ESP8266_SUBMIT_RAW,
    ESP8266_SUBMIT_ACCEPTED_SOCKET
} esp8266_submit_policy_t;

/* Admission is separate from processing; no UART observation occurs here. */
static esp8266_status_t esp8266_submit_validate(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command,
    const esp8266_transaction_id_t *id,
    esp8266_submit_policy_t policy
)
{
    if (!handle || !command || !id || !command->command.data || !command->command.length ||
        !esp8266_storage_valid(command->payload.data, command->payload.length, 1u) ||
        !esp8266_storage_valid(command->response.data, command->response.capacity, 1u)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
#if ESP8266_ENABLE_TCP_SERVER
    /* Only typed send/close after identity and listener proof can bypass
     * server exclusivity. Raw AT and other commands never receive this permit. */
    if (handle->network.server.inbound_owned && policy != ESP8266_SUBMIT_ACCEPTED_SOCKET) {
        return ESP8266_ERROR_BUSY;
    }
#endif
    if (policy == ESP8266_SUBMIT_RAW && !(handle->config.features & ESP8266_FEATURE_CUSTOM_AT)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (esp8266_operation_busy(handle)) {
        return ESP8266_ERROR_BUSY;
    }
    if (!handle->port || !esp8266_recovery_boundary_valid(handle)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!handle->next_transaction_id) {
        return ESP8266_ERROR_ID_EXHAUSTED;
    }
    if (!handle->profile || !esp8266_profile_has_rules(handle->profile) ||
        handle->profile->grammar == ESP8266_GRAMMAR_UNKNOWN ||
        handle->profile->grammar == ESP8266_GRAMMAR_CUSTOM ||
        !handle->profile->limits.max_command_length) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return ESP8266_OK;
}

/* Bound command length before reading any byte; reserve room for the wire terminator. */
static esp8266_status_t esp8266_submit_text_valid(
    const esp8266_handle_t *handle,
    const esp8266_const_buffer_t *text
)
{
    const esp8266_buffer_t *work = &handle->config.workspace.command;
    const uint32_t limit = handle->profile->limits.max_command_length;
    if (!work->data || work->capacity < 2u || limit < 2u ||
        text->length > work->capacity - 2u || text->length > limit - 2u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    return esp8266_build_parameters_valid(text) ? ESP8266_OK : ESP8266_ERROR_INVALID_ARG;
}

/* Resolve a canonical stem and verify the exact per-form rule and established capabilities. */
static bool esp8266_submit_rule_valid(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command,
    const esp8266_command_request_t *request,
    const char *canonical
)
{
    const esp8266_command_table_t table = esp8266_build_table(handle);
    const esp8266_command_rule_t *rule = esp8266_build_rule(handle, request);
    const uint32_t required = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE;
    return rule && table.entries && (size_t)request->id < table.count &&
        esp8266_bootstrap_stem_valid(table.entries[request->id], canonical) &&
        rule->syntax == ESP8266_AT_SYNTAX_STANDARD && rule->effects == command->effects &&
        rule->completion == command->completion &&
        (handle->firmware_caps.known & required) == required &&
        (handle->firmware_caps.supported & required) == required;
}

/* Exact ASCII text matching; never infer execution authority from a prefix alone. */
static bool esp8266_submit_equals(const esp8266_const_buffer_t *text, const char *literal)
{
    size_t i = 0u;
    while (i < text->length && literal[i] && text->data[i] == (uint8_t)literal[i]) {
        ++i;
    }
    return i == text->length && literal[i] == '\0';
}


#if ESP8266_ENABLE_NETWORK
/* Network qualification uses exact approved forms, never arbitrary state effects. */
enum {
    ESP8266_NET_OBS_NONE = 0,
    ESP8266_NET_OBS_MUX,
    ESP8266_NET_OBS_RX_MODE,
    ESP8266_NET_OBS_CENSUS,
    ESP8266_NET_OBS_DINFO,
    ESP8266_NET_OBS_CONNECT,
    ESP8266_NET_OBS_CLOSE,
    ESP8266_NET_OBS_MUX_SET,
    ESP8266_NET_OBS_RX_SET,
    ESP8266_NET_OBS_PULL,
    ESP8266_NET_OBS_DINFO_ON
};

static bool esp8266_net_pristine(const esp8266_handle_t *h)
{
#if ESP8266_ENABLE_TCP_SERVER
    if (h->network.server.inbound_owned) {
        return false;
    }
#endif
    const esp8266_connection_storage_t *s = &h->config.network.connections;
    if (!s->data || !s->capacity) {
        return false;
    }
    for (size_t i = 0u; i < s->capacity; ++i) {
        const esp8266_connection_t *c = &s->data[i];
        if (c->handle.session_id || c->handle.generation || c->buffered_rx_bytes ||
            c->state != ESP8266_CONNECTION_UNKNOWN) {
            return false;
        }
    }
    return true;
}

static uint8_t esp8266_net_form(const esp8266_handle_t *h, const esp8266_command_t *cmd)
{
    static const struct {
        const char *text, *stem;
        esp8266_command_id_t id;
        esp8266_at_command_type_t form;
        uint32_t effects;
        uint8_t observation;
    } forms[] = {
        {"AT+CIPMUX?", "AT+CIPMUX", ESP8266_CMD_CIPMUX, ESP8266_AT_QUERY,
            ESP8266_AT_EFFECT_NONE, ESP8266_NET_OBS_MUX},
        {"AT+CIPRECVMODE?", "AT+CIPRECVMODE", ESP8266_CMD_CIPRECVMODE, ESP8266_AT_QUERY,
            ESP8266_AT_EFFECT_NONE, ESP8266_NET_OBS_RX_MODE},
        {"AT+CIPSTATE?", "AT+CIPSTATE", ESP8266_CMD_CIPSTATE, ESP8266_AT_QUERY,
            ESP8266_AT_EFFECT_NONE, ESP8266_NET_OBS_CENSUS},
        {"AT+CIPDINFO=0", "AT+CIPDINFO", ESP8266_CMD_CIPDINFO, ESP8266_AT_SET,
            ESP8266_AT_EFFECT_PARSER, ESP8266_NET_OBS_DINFO},
#if ESP8266_ENABLE_UDP
        {"AT+CIPDINFO=1", "AT+CIPDINFO", ESP8266_CMD_CIPDINFO, ESP8266_AT_SET,
            ESP8266_AT_EFFECT_PARSER, ESP8266_NET_OBS_DINFO_ON}
#endif
    };
    if (!(h->config.features & (ESP8266_FEATURE_TCP | ESP8266_FEATURE_TLS |
                                ESP8266_FEATURE_UDP)) ||
        (h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) ||
        cmd->completion != ESP8266_COMPLETION_OK_ERROR) {
        return ESP8266_NET_OBS_NONE;
    }
    for (size_t i = 0u; i < sizeof(forms) / sizeof(forms[0]); ++i) {
        if (esp8266_submit_equals(&cmd->command, forms[i].text)) {
            const esp8266_command_request_t request = {.id = forms[i].id, .type = forms[i].form};
            if (cmd->effects != forms[i].effects ||
                !esp8266_submit_rule_valid(h, cmd, &request, forms[i].stem)) {
                return ESP8266_NET_OBS_NONE;
            }
            if (forms[i].observation == ESP8266_NET_OBS_DINFO_ON &&
                (!(h->config.features & ESP8266_FEATURE_UDP) ||
                 h->network.rx_mode != ESP8266_RX_MODE_ACTIVE)) {
                return ESP8266_NET_OBS_NONE;
            }
            if ((forms[i].observation == ESP8266_NET_OBS_DINFO ||
                 forms[i].observation == ESP8266_NET_OBS_DINFO_ON) &&
                (!h->network.table_valid || !esp8266_net_pristine(h))) {
                return ESP8266_NET_OBS_NONE;
            }
            return forms[i].observation;
        }
    }
    return ESP8266_NET_OBS_NONE;
}
#endif

#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK
/* Deliberately small read-only allowlist; state-changing forms need dedicated validators. */
static bool esp8266_submit_read_valid(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command
)
{
    static const struct {
        const char *text;
        const char *stem;
        esp8266_command_id_t id;
        esp8266_at_command_type_t form;
    } forms[] = {
        {"AT", "AT", ESP8266_CMD_AT, ESP8266_AT_EXECUTE},
        {"AT+GMR", "AT+GMR", ESP8266_CMD_GMR, ESP8266_AT_EXECUTE},
        {"AT+SYSRAM", "AT+SYSRAM", ESP8266_CMD_SYSRAM, ESP8266_AT_EXECUTE},
        {"AT+CWMODE?", "AT+CWMODE", ESP8266_CMD_CWMODE, ESP8266_AT_QUERY},
        {"AT+CWSTATE?", "AT+CWSTATE", ESP8266_CMD_CWSTATE, ESP8266_AT_QUERY},
        {"AT+CIPSTATUS", "AT+CIPSTATUS", ESP8266_CMD_CIPSTATUS, ESP8266_AT_EXECUTE}
    };
    if (command->effects != ESP8266_AT_EFFECT_NONE ||
        command->completion != ESP8266_COMPLETION_OK_ERROR) {
        return false;
    }
    for (size_t i = 0u; i < sizeof(forms) / sizeof(forms[0]); ++i) {
        if (esp8266_submit_equals(&command->command, forms[i].text)) {
            const esp8266_command_request_t request = {.id = forms[i].id, .type = forms[i].form};
            return esp8266_submit_rule_valid(handle, command, &request, forms[i].stem);
        }
    }
    return false;
}

#endif

/* Resolve payload ownership and exact length; do not invoke a streaming provider. */
static esp8266_status_t esp8266_submit_ownership(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command,
    uint32_t *length
)
{
    (void)handle;
#if SIZE_MAX > UINT32_MAX
    if (command->payload.length > UINT32_MAX) {
        return ESP8266_ERROR_INVALID_ARG;
    }
#endif
    *length = (uint32_t)command->payload.length;
#if ESP8266_ENABLE_TX_STREAM
    if (command->tx_mode != ESP8266_TX_STREAM &&
        (command->provider || command->provider_context || command->stream_length)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
#endif
    switch (command->tx_mode) {
    case ESP8266_TX_BORROWED:
        break;
#if ESP8266_ENABLE_TX_COPY
    case ESP8266_TX_COPY:
        if (!(handle->config.features & ESP8266_FEATURE_TX_COPY)) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
        if (!handle->config.workspace.tx_chunk.data ||
            command->payload.length > handle->config.workspace.tx_chunk.capacity) {
            return ESP8266_ERROR_BUFFER_OVERFLOW;
        }
        break;
#endif
#if ESP8266_ENABLE_TX_STREAM
    case ESP8266_TX_STREAM:
        if (!(handle->config.features & ESP8266_FEATURE_TX_STREAM)) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
        if (!command->provider || *length || !command->stream_length ||
            !handle->config.workspace.tx_chunk.data ||
            !handle->config.workspace.tx_chunk.capacity) {
            return ESP8266_ERROR_INVALID_ARG;
        }
        *length = command->stream_length;
        break;
#endif
    default:
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return ESP8266_OK;
}

/* Match ownership and payload length to the selected completion contract. */
static esp8266_status_t esp8266_submit_payload(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command,
    uint32_t *length
)
{
    const esp8266_status_t status = esp8266_submit_ownership(handle, command, length);
    if (status != ESP8266_OK) {
        return status;
    }
    if (command->completion == ESP8266_COMPLETION_OK_ERROR) {
        return *length || command->tx_mode != ESP8266_TX_BORROWED ?
            ESP8266_ERROR_INVALID_ARG : ESP8266_OK;
    }
    if (command->completion != ESP8266_COMPLETION_PROMPT_SEND) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!*length) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (!handle->profile->limits.max_send_length) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return *length <= handle->profile->limits.max_send_length ?
        ESP8266_OK : ESP8266_ERROR_BUFFER_OVERFLOW;
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/* Parse one unsigned decimal field, without wrap or implicit signed conversion. */
static bool esp8266_submit_decimal(
    const esp8266_const_buffer_t *text,
    size_t *offset,
    uint32_t *number
)
{
    const size_t start = *offset;
    *number = 0u;
    while (*offset < text->length) {
        const uint8_t c = text->data[*offset];
        if (c < '0' || c > '9') {
            break;
        }
        const uint32_t digit = (uint32_t)(c - '0');
        if (*number > (UINT32_MAX - digit) / 10u) {
            return false;
        }
        *number = *number * 10u + digit;
        ++*offset;
    }
    return *offset != start;
}

/* Accept only documented normal-mode fixed-length CIPSEND, no UDP endpoint suffix. */
static bool esp8266_submit_send_fields(
    const esp8266_handle_t *handle,
    const esp8266_const_buffer_t *text,
    uint32_t length,
    uint32_t *link
)
{
    static const char prefix[] = "AT+CIPSEND=";
    size_t offset = sizeof(prefix) - 1u;
    if (text->length <= offset) {
        return false;
    }
    const esp8266_const_buffer_t head = {text->data, offset};
    if (!esp8266_submit_equals(&head, prefix)) {
        return false;
    }
    *link = 0u;
    if (handle->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE) {
        if (!esp8266_submit_decimal(text, &offset, link) || offset == text->length ||
            text->data[offset++] != ',') {
            return false;
        }
    } else if (handle->network.mode != ESP8266_CONNECTION_MODE_SINGLE) {
        return false;
    }
    uint32_t requested = 0u;
    return esp8266_submit_decimal(text, &offset, &requested) && offset == text->length &&
        requested == length && *link <= UINT16_MAX &&
        *link < handle->profile->limits.max_connections;
}

/* Admission additionally distinguishes stream and datagram API contracts. */
static bool esp8266_submit_send_target(
    const esp8266_handle_t *handle,
    uint32_t link,
    bool datagram,
    esp8266_connection_handle_t *target
)
{
    const esp8266_connection_t *c = esp8266_transaction_send_target(handle, link);
    if (!c || datagram != (c->transport == ESP8266_TRANSPORT_UDP)) {
        return false;
    }
    *target = c->handle;
    return true;
}

/* Match the send rule, grammar, fixed length and live connection identity. */
typedef struct {
    uint32_t length;
    bool datagram;
} esp8266_send_geometry_t;

static bool esp8266_submit_send_valid(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command,
    const esp8266_send_geometry_t *geometry,
    esp8266_connection_handle_t *target
)
{
    const esp8266_command_request_t request = {.id = ESP8266_CMD_CIPSEND, .type = ESP8266_AT_SET};
    uint32_t link;
    const uint32_t multi = ESP8266_FW_MULTI_CONNECTION;
    return command->effects == ESP8266_AT_EFFECT_NETWORK &&
        handle->profile->family == ESP8266_FIRMWARE_ESP_AT &&
        (handle->profile->grammar == ESP8266_GRAMMAR_ESP_AT_2_3 ||
         handle->profile->grammar == ESP8266_GRAMMAR_ESP_AT_2_2) &&
        (handle->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE ||
         ((handle->firmware_caps.known & multi) && (handle->firmware_caps.supported & multi))) &&
        esp8266_submit_rule_valid(handle, command, &request, "AT+CIPSEND") &&
        esp8266_submit_send_fields(handle, &command->command, geometry->length, &link) &&
        esp8266_submit_send_target(handle, link, geometry->datagram, target);
}
#endif

/* Resolve zero overrides without extending any active transaction deadline. */
static bool esp8266_submit_options(
    const esp8266_handle_t *handle,
    esp8266_transaction_options_t *o,
    bool send
)
{
    const esp8266_timeout_config_t *d = &handle->config.timeouts;
    o->tx_timeout_ms = o->tx_timeout_ms ? o->tx_timeout_ms : d->tx_ms;
    o->response_timeout_ms = o->response_timeout_ms ? o->response_timeout_ms : d->command_ms;
    o->prompt_timeout_ms = o->prompt_timeout_ms ? o->prompt_timeout_ms : d->prompt_ms;
    o->send_timeout_ms = o->send_timeout_ms ? o->send_timeout_ms : d->send_result_ms;
    o->overall_timeout_ms = o->overall_timeout_ms ? o->overall_timeout_ms : d->overall_ms;
    return esp8266_interval_valid(o->tx_timeout_ms, true) &&
        esp8266_interval_valid(o->response_timeout_ms, true) &&
        esp8266_interval_valid(o->prompt_timeout_ms, send) &&
        esp8266_interval_valid(o->send_timeout_ms, send) &&
        esp8266_interval_valid(o->overall_timeout_ms, true);
}

static bool esp8266_submit_timeouts(
    const esp8266_handle_t *handle,
    esp8266_command_t *command
)
{
    return esp8266_submit_options(handle, &command->options,
        command->completion == ESP8266_COMPLETION_PROMPT_SEND);
}

/* Reject declared overlapping spans before staging; object validity is a precondition. */
static bool esp8266_submit_storage_valid(
    const esp8266_handle_t *handle,
    const esp8266_command_t *command
)
{
    const esp8266_workspace_t *w = &handle->config.workspace;
    const esp8266_const_buffer_t text = command->command;
    const esp8266_const_buffer_t payload = command->payload;
    const esp8266_buffer_t response = command->response;
    /* Borrow descriptors instead of staging copies of all workspace spans. */
    const esp8266_buffer_t *const work[] = {&w->command, &w->line, &w->rx_chunk
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
        , &w->tx_chunk
#endif
    };
    if (!esp8266_span_disjoint(payload.data, payload.length, response.data, response.capacity) ||
        !esp8266_span_disjoint(payload.data, payload.length, text.data, text.length) ||
        !esp8266_span_disjoint(response.data, response.capacity, text.data, text.length)) {
        return false;
    }
    for (size_t j = 0u; j < sizeof(work) / sizeof(work[0]); ++j) {
        const esp8266_buffer_t *span = work[j];
        if (!esp8266_span_disjoint(payload.data, payload.length, span->data, span->capacity) ||
            !esp8266_span_disjoint(response.data, response.capacity, span->data, span->capacity) ||
            /* Exact command-workspace base is the sole supported in-place form. */
            (!(j == 0u && text.data == span->data) &&
             !esp8266_span_disjoint(text.data, text.length, span->data, span->capacity))) {
            return false;
        }
    }
    return true;
}

#if ESP8266_ENABLE_WIFI
enum {
    ESP8266_WIFI_OBS_NONE = 0,
    ESP8266_WIFI_OBS_VOLATILE,
    ESP8266_WIFI_OBS_MODE,
    ESP8266_WIFI_OBS_JOIN,
    ESP8266_WIFI_OBS_LEAVE,
    ESP8266_WIFI_OBS_DHCP,
    ESP8266_WIFI_OBS_STATIC_IP,
    ESP8266_WIFI_OBS_SCAN_PREPARE,
    ESP8266_WIFI_OBS_SCAN,
    ESP8266_WIFI_OBS_AP,
    ESP8266_WIFI_OBS_AP_DHCP_ON,
    ESP8266_WIFI_OBS_AP_DHCP_OFF,
    ESP8266_WIFI_OBS_AP_IPV4,
    ESP8266_WIFI_OBS_AP_LEASE,
    ESP8266_WIFI_OBS_AP_DHCP_QUERY,
    ESP8266_WIFI_OBS_AP_POOL_QUERY,
    ESP8266_WIFI_OBS_AP_STATIONS,
    ESP8266_WIFI_OBS_STA_IPV4,
    ESP8266_WIFI_OBS_STA_MAC,
    ESP8266_WIFI_OBS_AP_MAC,
    ESP8266_WIFI_OBS_HOSTNAME_SET,
    ESP8266_WIFI_OBS_HOSTNAME_QUERY,
    ESP8266_WIFI_OBS_DNS_SET,
    ESP8266_WIFI_OBS_DNS_QUERY
};
#endif

/* Only admission metadata is staged on the stack. Progress and response
 * evidence are initialized in the instance after every fallible check.
 */
typedef struct {
    esp8266_command_t command;
#if ESP8266_ENABLE_NETWORK
    esp8266_connection_handle_t target;
    uint8_t network_observation;
    uint8_t network_value;
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    size_t network_slot;
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    uint32_t pull_requested;
#endif
#endif
#endif
#if ESP8266_ENABLE_WIFI
    uint8_t wifi_observation;
    esp8266_wifi_mode_t wifi_mode;
#endif
#if ESP8266_ENABLE_TCP_SERVER
    bool server_child;
#endif
} esp8266_admission_t;

/* Shared text, ownership and storage validation; no mutation before admission. */
static esp8266_status_t esp8266_submit_prepare_common(
    const esp8266_handle_t *handle, const esp8266_command_t *command,
    uint32_t *length
)
{
    esp8266_status_t status = esp8266_submit_text_valid(handle, &command->command);
    if (status != ESP8266_OK) {
        return status;
    }
    status = esp8266_submit_payload(handle, command, length);
    if (status != ESP8266_OK) {
        return status;
    }
    return esp8266_submit_storage_valid(handle, command) ?
        ESP8266_OK : ESP8266_ERROR_INVALID_ARG;
}

#if ESP8266_ENABLE_WIFI
/* Called only after typed Wi-Fi rule validation. No raw or network dispatch. */
static esp8266_status_t esp8266_submit_prepare_wifi(
    const esp8266_handle_t *handle, const esp8266_command_t *command,
    esp8266_admission_t *next
)
{
    uint32_t length;
    const esp8266_status_t status = esp8266_submit_prepare_common(handle, command, &length);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!next->wifi_observation || command->completion != ESP8266_COMPLETION_OK_ERROR) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    next->command = *command;
    return esp8266_submit_timeouts(handle, &next->command) ?
        ESP8266_OK : ESP8266_ERROR_INVALID_ARG;
}
#endif

#if ESP8266_ENABLE_CUSTOM_AT || ESP8266_ENABLE_NETWORK
/* Prepare raw or network admission metadata without changing instance state. */
static esp8266_status_t esp8266_submit_prepare(
    const esp8266_handle_t *handle, const esp8266_command_t *command,
    esp8266_admission_t *next, bool datagram
)
{
    (void)datagram;
    uint32_t length;
    const esp8266_status_t status = esp8266_submit_prepare_common(handle, command, &length);
    if (status != ESP8266_OK) {
        return status;
    }
    if (command->completion == ESP8266_COMPLETION_OK_ERROR) {
#if ESP8266_ENABLE_NETWORK
        next->network_observation = esp8266_net_form(handle, command);
        if (!next->network_observation && !esp8266_submit_read_valid(handle, command)) {
#else
        if (!esp8266_submit_read_valid(handle, command)) {
#endif
            return ESP8266_ERROR_UNSUPPORTED;
        }
    } else {
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
        if (!esp8266_submit_send_valid(handle, command,
                &(const esp8266_send_geometry_t){length, datagram}, &next->target)) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
#else
        return ESP8266_ERROR_UNSUPPORTED;
#endif
    }
    next->command = *command;
    return esp8266_submit_timeouts(handle, &next->command) ?
        ESP8266_OK : ESP8266_ERROR_INVALID_ARG;
}

#endif

/* Copy command text and optional payload only after all fallible validation completes. */
static void esp8266_submit_stage(
    esp8266_handle_t *handle,
    esp8266_transaction_context_t *next
)
{
    uint8_t *destination = handle->config.workspace.command.data;
    const size_t length = next->command.command.length;
    esp8266_build_copy(destination, next->command.command.data, length);
    destination[length] = '\r';
    destination[length + 1u] = '\n';
    next->command.command.data = destination;
    next->command_length = length + 2u;
#if ESP8266_ENABLE_TX_COPY
    if (next->command.tx_mode == ESP8266_TX_COPY) {
        uint8_t *payload = handle->config.workspace.tx_chunk.data;
        esp8266_build_copy(payload, next->command.payload.data, next->command.payload.length);
        next->command.payload.data = payload;
    }
#endif
}

#if ESP8266_ENABLE_STATISTICS
/* Saturating optional counters; rejected BUSY calls are diagnostic-only mutations. */
static void esp8266_submit_count(esp8266_handle_t *handle, bool accepted)
{
    if (!(handle->config.features & ESP8266_FEATURE_STATISTICS)) {
        return;
    }
    esp8266_statistics_t *stats = handle->config.statistics;
    uint32_t *counter = accepted ? &stats->transaction.accepted :
        &stats->transaction.busy_rejections;
    if (*counter != UINT32_MAX) {
        ++*counter;
    }
    if (*counter == UINT32_MAX) {
        stats->saturated = true;
    }
}
#endif

/* Publish only structured acceptance metadata; never log raw command or payload. */
static void esp8266_submit_notify(esp8266_handle_t *handle)
{
    (void)handle;
#if ESP8266_ENABLE_STATISTICS
    esp8266_submit_count(handle, true);
#endif
#if ESP8266_ENABLE_LOGGING
    const esp8266_log_config_t *log = &handle->config.logging;
    if ((handle->config.features & ESP8266_FEATURE_LOGGING) && log->level >= ESP8266_LOG_INFO) {
        const esp8266_log_record_t record = {
            .timestamp_ms = handle->transaction.started_ms,
            .session_id = handle->transaction.session_id,
            .transaction_id = handle->transaction.id,
            .level = ESP8266_LOG_INFO, .code = ESP8266_LOG_CODE_COMMAND_ACCEPTED,
            .status = ESP8266_PENDING
        };
        log->callback(log->user_context, &record);
    }
#endif
}

/* Commit after the last fallible check and clock callback. All retained
 * spans are disjoint by contract; no callbacks run until publication.
 */
static esp8266_status_t esp8266_submit_admit_at(
    esp8266_handle_t *handle, const esp8266_admission_t *next,
    esp8266_transaction_id_t *transaction_id, esp8266_time_t now
)
{
    esp8266_transaction_context_t *t = &handle->transaction;
    *t = (esp8266_transaction_context_t){0};
    t->command = next->command;
#if ESP8266_ENABLE_NETWORK
    t->target = next->target;
    t->network_observation = next->network_observation;
    t->network_value = next->network_value;
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    t->network_slot = next->network_slot;
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    t->pull_requested = next->pull_requested;
#endif
#endif
#endif
#if ESP8266_ENABLE_WIFI
    t->wifi_observation = next->wifi_observation;
    t->wifi_mode = next->wifi_mode;
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS || ESP8266_ENABLE_WIFI_STA
    /* Do not read an inactive union member to detect the first response.
     * MAC and DNS parsers assign their complete candidate before publication;
     * IPv4 was initialized by the aggregate above. */
    switch (t->wifi_observation) {
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    case ESP8266_WIFI_OBS_AP_DHCP_QUERY:
        t->dhcp_candidate = 0u;
        break;
    case ESP8266_WIFI_OBS_AP_POOL_QUERY:
        t->dhcp_pool_candidate = (esp8266_dhcp_server_config_t){0};
        break;
#endif
#if ESP8266_ENABLE_WIFI_STA
    case ESP8266_WIFI_OBS_HOSTNAME_QUERY:
        t->hostname_candidate = (esp8266_hostname_t){0};
        break;
#endif
    default:
        break;
    }
#endif
#endif
#if ESP8266_ENABLE_TCP_SERVER
    t->server_child = next->server_child;
#endif
    esp8266_submit_stage(handle, t);
    t->id = handle->next_transaction_id;
    t->session_id = handle->session_id;
    t->started_ms = now;
    t->phase_deadline_ms = (esp8266_time_t)(now + t->command.options.tx_timeout_ms);
    t->overall_deadline_ms = (esp8266_time_t)(now + t->command.options.overall_timeout_ms);
    t->phase_deadline_valid = true;
    t->overall_deadline_valid = true;
    t->state = ESP8266_TRANSACTION_COMMAND_TX;
    handle->terminal = (esp8266_terminal_mailbox_t){.state = ESP8266_MAILBOX_RESERVED};
    handle->next_transaction_id = t->id == UINT32_MAX ? 0u : t->id + 1u;
    *transaction_id = t->id;
    esp8266_submit_notify(handle);
    return ESP8266_PENDING;
}

static esp8266_status_t esp8266_submit_admit(
    esp8266_handle_t *handle, const esp8266_admission_t *next,
    esp8266_transaction_id_t *transaction_id)
{
    return esp8266_submit_admit_at(handle, next, transaction_id,
        handle->port->required.now_ms(handle->port->context));
}

#if ESP8266_ENABLE_TCP_SERVER
/* Parent result is write-once per admission, independent of child publication. */
static void esp8266_server_result_begin(
    esp8266_handle_t *h, bool stopping, esp8266_transaction_id_t first_child)
{
    h->server_result = (esp8266_server_result_t){
        .session_id = h->session_id, .parent_id = h->next_transaction_id,
        .first_child_id = first_child, .status = ESP8266_PENDING, .stopping = stopping
    };
    h->next_transaction_id = first_child;
}

static void esp8266_server_result_publish(
    esp8266_handle_t *h, esp8266_status_t status, esp8266_outcome_t outcome)
{
    esp8266_server_result_t *r = &h->server_result;
    if (r->session_id && r->session_id == h->session_id &&
        r->status == ESP8266_PENDING && !r->pending) {
        r->status = status;
        r->outcome = outcome;
        r->pending = true;
    }
}

/* Capture the original failure before resetting any network observations. */
static void esp8266_server_session_lost(esp8266_handle_t *h, esp8266_status_t status)
{
    esp8266_server_state_t *s = &h->network.server;
    esp8266_server_result_publish(h, status, ESP8266_OUTCOME_UNKNOWN);
    if (s->session_id) {
        const bool active = s->executor_active;
        esp8266_server_invalidate(s);
        if (active) {
            s->executor_status = status;
        }
    }
}

esp8266_status_t esp8266_server_execute_start(
    esp8266_handle_t *h,
    const esp8266_server_start_request_t *request
)
{
    if (!h || !request || !esp8266_server_interval_valid(request->overall_ms)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->server_result.pending || h->network.server.executor_active) {
        return ESP8266_ERROR_BUSY;
    }
    esp8266_server_plan_t plan = {0};
    const esp8266_status_t status = esp8266_server_plan_stage(h, request, &plan);
    if (status != ESP8266_OK) {
        return status;
    }
    if (h->network.server.session_id || h->network.server.executor_active ||
        !esp8266_net_pristine(h) || h->profile->limits.max_connections > 5u ||
        !h->profile->limits.max_frame_length || !h->config.network.max_rx_chunk_size ||
        !h->port->required.now_ms || !(h->port->capabilities & ESP8266_HW_TX_QUIESCENCE) ||
        !h->port->optional.query_tx_idle) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_transaction_id_t first_child =
        esp8266_server_parent_first_child(h->next_transaction_id, 4u);
    if (!first_child) {
        return ESP8266_ERROR_ID_EXHAUSTED;
    }
    esp8266_transaction_options_t options = {0};
    if (!esp8266_submit_options(h, &options, false)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    /* No state or workspace writes until preflight and the clock read
     * have completed. Only the plan needs full private staging. */
    const esp8266_session_id_t session = h->session_id;
    const uint16_t port = request->config.port;
    const uint16_t maximum = request->config.max_connections;
    const esp8266_time_t started = h->port->required.now_ms(h->port->context);
    const uint32_t interval = request->overall_ms;

    /* Serialized, non-failing commit: initialize every state member,
     * including stale inactive metadata, without a second full state object. */
    esp8266_server_state_t *s = &h->network.server;
    s->session_id = session;
    s->last_id = 0u;
    s->active_id = 0u;
    s->phase = ESP8266_SERVER_QUERY;
    s->listener = ESP8266_LISTENER_UNKNOWN;
    s->evidence = ESP8266_SERVER_EVIDENCE_NONE;
    s->port = port;
    s->max_connections = maximum;
    s->plan = plan;
    s->started_ms = started;
    s->interval_ms = interval;
    s->executor_status = ESP8266_PENDING;
    s->inbound_owned = false;
    s->limit_confirmed = false;
    s->timeout_confirmed = false;
    s->executor_active = true;
    esp8266_server_result_begin(h, false, first_child);
    return ESP8266_PENDING;
}

esp8266_status_t esp8266_server_execute_stop(
    esp8266_handle_t *h, uint32_t overall_ms)
{
    if (!h || !esp8266_server_interval_valid(overall_ms)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (esp8266_operation_busy(h) || h->server_result.pending) {
        return ESP8266_ERROR_BUSY;
    }
    esp8266_server_state_t *s = &h->network.server;
    if (!h->port || !h->port->required.now_ms ||
        !esp8266_recovery_boundary_valid(h) || !h->network.table_valid ||
        s->session_id != h->session_id || !s->limit_confirmed ||
        !s->timeout_confirmed || !s->plan.stop.length) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_transaction_id_t first_child =
        esp8266_server_parent_first_child(h->next_transaction_id, 1u);
    if (!first_child) {
        return ESP8266_ERROR_ID_EXHAUSTED;
    }
    const esp8266_status_t status = esp8266_server_request_stop(s);
    if (status != ESP8266_OK) {
        return status;
    }
    s->started_ms = h->port->required.now_ms(h->port->context);
    s->interval_ms = overall_ms;
    s->executor_status = ESP8266_PENDING;
    s->executor_active = true;
    esp8266_server_result_begin(h, true, first_child);
    return ESP8266_PENDING;
}

static void esp8266_server_abort_setup(esp8266_handle_t *h, esp8266_status_t status)
{
    esp8266_server_state_t *s = &h->network.server;
    const bool not_started = !s->last_id && !s->active_id;
    bool stop_not_admitted = false;
    if (s->phase == ESP8266_SERVER_STOP && !s->active_id &&
        h->network.table_valid && s->listener == ESP8266_LISTENER_ACTIVE) {
        /* No STOP child admitted: listener remains proven active. */
        stop_not_admitted = true;
        s->phase = ESP8266_SERVER_LISTENING;
        s->executor_active = false;
    } else if (s->inbound_owned) {
        h->network.table_valid = false;
        esp8266_server_invalidate(s);
    } else {
        s->phase = ESP8266_SERVER_BLOCKED;
        s->listener = ESP8266_LISTENER_UNKNOWN;
        s->executor_active = false;
    }
    s->executor_status = status;
    esp8266_server_result_publish(h, status, not_started || stop_not_admitted ?
        ESP8266_OUTCOME_NOT_EXECUTED : ESP8266_OUTCOME_UNKNOWN);
}

esp8266_status_t esp8266_server_execute_cancel(
    esp8266_handle_t *h, esp8266_transaction_id_t parent_id)
{
    if (!h || !parent_id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    esp8266_server_state_t *s = &h->network.server;
    if (!s->executor_active || h->server_result.parent_id != parent_id ||
        h->server_result.pending || h->server_result.status != ESP8266_PENDING) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (!h->port || !h->port->required.now_ms ||
        h->state != ESP8266_STATE_READY || !h->synchronized || h->fault.latched ||
        !h->session_id || s->session_id != h->session_id ||
        h->server_result.session_id != h->session_id) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (s->active_id) {
        esp8266_transaction_context_t *t = &h->transaction;
        if (h->terminal.state != ESP8266_MAILBOX_RESERVED || !t->server_child ||
            t->id != s->active_id || t->session_id != s->session_id ||
            t->state < ESP8266_TRANSACTION_COMMAND_TX ||
            t->state > ESP8266_TRANSACTION_CANCELING) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        /* The normal stop step resolves timeout before cancellation and
         * decides NOT_EXECUTED versus UNKNOWN. Never expose a child result. */
        t->cancel_requested = true;
        return ESP8266_PENDING;
    }
    if (h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_time_t now = h->port->required.now_ms(h->port->context);
    esp8266_server_abort_setup(h,
        esp8266_server_remaining_ms(s->started_ms, s->interval_ms, now) ?
        ESP8266_ERROR_CANCELED : ESP8266_ERROR_TIMEOUT);
    return ESP8266_OK;
}

/* Public wrappers preserve the internal executor's single owner. Runtime
 * admission is intentionally gated separately from compile-time inclusion.
 */
static esp8266_status_t esp8266_server_public_access(const esp8266_handle_t *h)
{
    if (!h) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return (h->config.features & ESP8266_FEATURE_TCP_SERVER) ?
        ESP8266_OK : ESP8266_ERROR_UNSUPPORTED;
}

esp8266_status_t esp8266_server_start(
    esp8266_handle_t *h,
    const esp8266_server_start_request_t *request,
    esp8266_transaction_id_t *id
)
{
    if (!request || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_server_public_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    const esp8266_status_t status = esp8266_server_execute_start(h, request);
    if (status == ESP8266_PENDING) {
        *id = h->server_result.parent_id;
    }
    return status;
}

esp8266_status_t esp8266_server_stop(
    esp8266_handle_t *h, uint32_t overall_ms, esp8266_transaction_id_t *id)
{
    if (!id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_server_public_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    const esp8266_status_t status = esp8266_server_execute_stop(h, overall_ms);
    if (status == ESP8266_PENDING) {
        *id = h->server_result.parent_id;
    }
    return status;
}

esp8266_status_t esp8266_server_cancel(esp8266_handle_t *h, esp8266_transaction_id_t id)
{
    if (!id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_server_public_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    const esp8266_status_t status = esp8266_server_execute_cancel(h, id);
    return status == ESP8266_OK ? ESP8266_PENDING : status;
}

esp8266_status_t esp8266_server_take_result(
    esp8266_handle_t *h, esp8266_server_result_t *result)
{
    if (!result) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_server_public_access(h);
    return access == ESP8266_OK ? esp8266_server_take_parent_result(h, result) : access;
}

esp8266_status_t esp8266_server_get_state(
    const esp8266_handle_t *h, esp8266_server_phase_t *phase)
{
    if (!phase) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_server_public_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    const esp8266_server_state_t *s = &h->network.server;
    if (h->state != ESP8266_STATE_READY || !h->synchronized || h->fault.latched ||
        !h->session_id || (s->session_id &&
        (s->session_id != h->session_id || !h->network.table_valid))) {
        *phase = ESP8266_SERVER_UNKNOWN;
    } else {
        *phase = s->session_id ? s->phase : ESP8266_SERVER_IDLE;
    }
    return ESP8266_OK;
}

/* Called only after an empty RX read and successful old-TX retirement. */
static esp8266_status_t esp8266_server_schedule_child(esp8266_handle_t *h)
{
    esp8266_server_state_t *s = &h->network.server;
    const esp8266_server_text_t *text = esp8266_server_next(s, &s->plan);
    if (!text || s->session_id != h->session_id || !h->network.table_valid ||
        !esp8266_recovery_boundary_valid(h) || !h->next_transaction_id ||
        h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE) {
        esp8266_server_abort_setup(h, ESP8266_ERROR_INVALID_STATE);
        return ESP8266_OK;
    }
    esp8266_admission_t next = {
        .command.command = {text->data, text->length}, .server_child = true
    };
    esp8266_status_t status = esp8266_submit_text_valid(h, &next.command.command);
    if (status != ESP8266_OK || !esp8266_submit_timeouts(h, &next.command)) {
        esp8266_server_abort_setup(h, status == ESP8266_OK ? ESP8266_ERROR_INVALID_CONFIG : status);
        return ESP8266_OK;
    }
    const esp8266_time_t now = h->port->required.now_ms(h->port->context);
    const uint32_t remaining = esp8266_server_child_budget_ms(s->started_ms,
        s->interval_ms, now, next.command.options.overall_timeout_ms);
    if (!remaining) {
        esp8266_server_abort_setup(h, ESP8266_ERROR_TIMEOUT);
        return ESP8266_OK;
    }
    next.command.options.overall_timeout_ms = remaining;
    status = esp8266_server_bind(s, h->session_id, h->next_transaction_id);
    if (status != ESP8266_OK) {
        esp8266_server_abort_setup(h, status);
        return ESP8266_OK;
    }
    esp8266_transaction_id_t id;
    return esp8266_submit_admit_at(h, &next, &id, now);
}
#endif

#if ESP8266_ENABLE_CUSTOM_AT
esp8266_status_t esp8266_submit(
    esp8266_handle_t *handle,
    const esp8266_command_t *command,
    esp8266_transaction_id_t *transaction_id
)
{
    esp8266_status_t status = esp8266_submit_validate(handle, command, transaction_id,
        ESP8266_SUBMIT_RAW);
    if (status != ESP8266_OK) {
#if ESP8266_ENABLE_STATISTICS
        if (status == ESP8266_ERROR_BUSY) {
            esp8266_submit_count(handle, false);
        }
#endif
        return status;
    }
    esp8266_admission_t next = {0};
    status = esp8266_submit_prepare(handle, command, &next, false);
    if (status != ESP8266_OK) {
        return status;
    }
    return esp8266_submit_admit(handle, &next, transaction_id);
}
#endif

#if ESP8266_ENABLE_WIFI
typedef struct {
    esp8266_command_id_t command;
    uint32_t effects;
    uint8_t observation;
    esp8266_wifi_mode_t mode;
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    esp8266_buffer_t response;
#endif
} esp8266_wifi_admission_t;

/* Wi-Fi mutations share the single mailbox and never bypass profile rules. */
static esp8266_status_t esp8266_wifi_admit(
    esp8266_handle_t *h,
    const char *text,
    const esp8266_wifi_admission_t *request,
    esp8266_transaction_id_t *id
)
{
    const esp8266_command_id_t command = request->command;
    const uint32_t effects = request->effects;
    const uint8_t observation = request->observation;
    const esp8266_wifi_mode_t mode = request->mode;
    size_t n = 0u;
    while (text[n]) {
        ++n;
    }
    esp8266_admission_t next = {
        .command = {.command = {(const uint8_t *)text, n}, .effects = effects},
        .wifi_observation = observation, .wifi_mode = mode
    };
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    next.command.response = request->response;
#endif
    esp8266_status_t status = esp8266_submit_validate(h, &next.command, id,
        ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!(h->config.features & ESP8266_FEATURE_WIFI) ||
        h->profile->family != ESP8266_FIRMWARE_ESP_AT ||
        (h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const uint32_t profile = h->profile->capabilities.known & h->profile->capabilities.supported;
    if (observation == ESP8266_WIFI_OBS_VOLATILE) {
        if (!(profile & ESP8266_FW_PERSISTENCE)) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
    } else {
        if (!h->wifi.volatile_config) {
            return ESP8266_ERROR_INVALID_STATE;
        }
#if ESP8266_ENABLE_NETWORK
        /* Do not invalidate an application-owned identity or unread buffer implicitly. */
        if (h->config.network.connections.capacity && !esp8266_net_pristine(h)) {
            return ESP8266_ERROR_BUSY;
        }
#endif
        if (observation == ESP8266_WIFI_OBS_JOIN || observation == ESP8266_WIFI_OBS_LEAVE ||
            observation == ESP8266_WIFI_OBS_DHCP || observation == ESP8266_WIFI_OBS_STATIC_IP ||
            observation == ESP8266_WIFI_OBS_STA_IPV4 || observation == ESP8266_WIFI_OBS_STA_MAC ||
            observation == ESP8266_WIFI_OBS_HOSTNAME_SET || observation == ESP8266_WIFI_OBS_HOSTNAME_QUERY ||
            observation == ESP8266_WIFI_OBS_DNS_SET || observation == ESP8266_WIFI_OBS_DNS_QUERY) {
            if (!(h->config.features & ESP8266_FEATURE_WIFI_STA)) {
                return ESP8266_ERROR_UNSUPPORTED;
            }
            if (h->wifi.mode != ESP8266_WIFI_MODE_STATION &&
                h->wifi.mode != ESP8266_WIFI_MODE_STA_AP) {
                return ESP8266_ERROR_INVALID_STATE;
            }
        }
        if ((observation >= ESP8266_WIFI_OBS_AP && observation <= ESP8266_WIFI_OBS_AP_STATIONS) ||
            observation == ESP8266_WIFI_OBS_AP_MAC) {
            if (!(h->config.features & ESP8266_FEATURE_WIFI_AP)) {
                return ESP8266_ERROR_UNSUPPORTED;
            }
            if (h->wifi.mode != ESP8266_WIFI_MODE_SOFTAP &&
                h->wifi.mode != ESP8266_WIFI_MODE_STA_AP) {
                return ESP8266_ERROR_INVALID_STATE;
            }
        }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        if (observation == ESP8266_WIFI_OBS_AP_STATIONS &&
            (!h->wifi.ap_dhcp_known || !h->wifi.ap_dhcp_enabled)) {
            return ESP8266_ERROR_INVALID_STATE;
        }
#endif
        if ((observation == ESP8266_WIFI_OBS_DNS_SET || observation == ESP8266_WIFI_OBS_DNS_QUERY) &&
            (!(h->config.features & ESP8266_FEATURE_DNS) || !(profile & ESP8266_FW_DNS))) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
        const uint32_t capability = mode == ESP8266_WIFI_MODE_STATION ? ESP8266_FW_WIFI_STA :
            mode == ESP8266_WIFI_MODE_SOFTAP ? ESP8266_FW_WIFI_AP :
            mode == ESP8266_WIFI_MODE_STA_AP ? ESP8266_FW_WIFI_STA | ESP8266_FW_WIFI_AP |
            ESP8266_FW_WIFI_STA_AP : 0u;
        if ((profile & capability) != capability) {
            return ESP8266_ERROR_UNSUPPORTED;
        }
    }
    const esp8266_command_request_t rule = {
        .id = command, .type = (command == ESP8266_CMD_CWQAP ||
            command == ESP8266_CMD_CWLIF) ? ESP8266_AT_EXECUTE :
            effects == ESP8266_AT_EFFECT_NONE ? ESP8266_AT_QUERY : ESP8266_AT_SET
    };
    const char *stem = command == ESP8266_CMD_SYSSTORE ? "AT+SYSSTORE" :
#if ESP8266_ENABLE_WIFI_STA
        command == ESP8266_CMD_CWJAP ? "AT+CWJAP" :
        command == ESP8266_CMD_CWQAP ? "AT+CWQAP" :
        command == ESP8266_CMD_CIPSTA ? "AT+CIPSTA" :
        command == ESP8266_CMD_CIPSTAMAC ? "AT+CIPSTAMAC" :
        command == ESP8266_CMD_CWHOSTNAME ? "AT+CWHOSTNAME" :
#if ESP8266_ENABLE_DNS
        command == ESP8266_CMD_CIPDNS ? "AT+CIPDNS" :
#endif
#endif
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
        command == ESP8266_CMD_CWDHCP ? "AT+CWDHCP" :
#endif
#if ESP8266_ENABLE_WIFI_AP
        command == ESP8266_CMD_CWSAP ? "AT+CWSAP" :
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        command == ESP8266_CMD_CWLIF ? "AT+CWLIF" :
#endif
        command == ESP8266_CMD_CIPAP ? "AT+CIPAP" :
        command == ESP8266_CMD_CWDHCPS ? "AT+CWDHCPS" :
        command == ESP8266_CMD_CIPAPMAC ? "AT+CIPAPMAC" :
#endif
        command == ESP8266_CMD_CWMODE ? "AT+CWMODE" : NULL;
    if (!stem || !esp8266_submit_rule_valid(h, &next.command, &rule, stem)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    status = esp8266_submit_prepare_wifi(h, &next.command, &next);
    return status == ESP8266_OK ? esp8266_submit_admit(h, &next, id) : status;
}

esp8266_status_t esp8266_wifi_prepare_volatile(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+SYSSTORE=0",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_SYSSTORE, .effects = ESP8266_AT_EFFECT_PERSISTENT,
            .observation = ESP8266_WIFI_OBS_VOLATILE, .mode = ESP8266_WIFI_MODE_UNKNOWN
        }, id);
}

esp8266_status_t esp8266_wifi_set_mode(
    esp8266_handle_t *h, esp8266_wifi_mode_t mode, esp8266_transaction_id_t *id)
{
    if (!h || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const char *text;
    uint32_t required = ESP8266_FEATURE_WIFI;
    switch (mode) {
    case ESP8266_WIFI_MODE_DISABLED: text = "AT+CWMODE=0"; break;
    case ESP8266_WIFI_MODE_STATION:
        text = "AT+CWMODE=1,0";
        required |= ESP8266_FEATURE_WIFI_STA;
        break;
    case ESP8266_WIFI_MODE_SOFTAP:
        text = "AT+CWMODE=2";
        required |= ESP8266_FEATURE_WIFI_AP;
        break;
    case ESP8266_WIFI_MODE_STA_AP:
        text = "AT+CWMODE=3,0";
        required |= ESP8266_FEATURE_WIFI_STA | ESP8266_FEATURE_WIFI_AP;
        break;
    default: return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if ((h->config.features & required) != required) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return esp8266_wifi_admit(h, text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWMODE, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
            .observation = ESP8266_WIFI_OBS_MODE, .mode = mode
        }, id);
}

#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
/* Volatile byte stores keep credential erasure observable to the C implementation. */
static void esp8266_wifi_erase(uint8_t *data, size_t length)
{
    volatile uint8_t *p = data;
    for (size_t i = 0u; i < length; ++i) {
        p[i] = 0u;
    }
}

static bool esp8266_wifi_credential(const esp8266_const_buffer_t *s, size_t maximum,
                                    bool ascii, bool empty)
{
    if ((!s->length && !empty) || s->length > maximum || (s->length && !s->data)) {
        return false;
    }
    for (size_t i = 0u; i < s->length; ++i) {
        const uint8_t b = s->data[i];
        if (b < 0x20u || b == 0x7fu || (ascii && b > 0x7eu)) {
            return false;
        }
    }
    return true;
}

/* Caller proves the worst-case doubled length before encoding. */
static size_t esp8266_wifi_quote(uint8_t *text, const esp8266_const_buffer_t *s)
{
    size_t n = 0u;
    text[n++] = '"';
    for (size_t i = 0u; i < s->length; ++i) {
        const uint8_t b = s->data[i];
        if (b == '"' || b == ',' || b == '\\') {
            text[n++] = '\\';
        }
        text[n++] = b;
    }
    text[n++] = '"';
    return n;
}
#endif

#if ESP8266_ENABLE_WIFI_STA
esp8266_status_t esp8266_wifi_join(
    esp8266_handle_t *h, const esp8266_station_config_t *config,
    esp8266_transaction_id_t *id)
{
    if (!h || !config || !id ||
        !esp8266_wifi_credential(&config->ssid, 32u, false, false) ||
        !esp8266_wifi_credential(&config->password, 64u, true, true)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    /* Maximum 192 escaped bytes + quotes, separators, MAC and NUL. */
    uint8_t text[228];
    size_t n = sizeof("AT+CWJAP=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CWJAP=", n);
    n += esp8266_wifi_quote(text + n, &config->ssid);
    text[n++] = ',';
    n += esp8266_wifi_quote(text + n, &config->password);
    if (config->use_bssid) {
        static const char hex[] = "0123456789abcdef";
        text[n++] = ',';
        text[n++] = '"';
        for (size_t i = 0u; i < sizeof(config->bssid.bytes); ++i) {
            const uint8_t b = config->bssid.bytes[i];
            if (i) {
                text[n++] = ':';
            }
            text[n++] = (uint8_t)hex[b >> 4];
            text[n++] = (uint8_t)hex[b & 0x0fu];
        }
        text[n++] = '"';
    }
    text[n] = 0u;
    const esp8266_status_t status = esp8266_wifi_admit(h, (const char *)text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWJAP, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
            .observation = ESP8266_WIFI_OBS_JOIN, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
    esp8266_wifi_erase(text, sizeof(text));
    return status;
}

esp8266_status_t esp8266_wifi_leave(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CWQAP",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWQAP, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
            .observation = ESP8266_WIFI_OBS_LEAVE, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

#endif

#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
/* Interpret octets in network order independently of host endian and int width. */
static uint32_t esp8266_wifi_ipv4_word(const esp8266_ipv4_t *address)
{
    uint32_t value = 0u;
    for (size_t i = 0u; i < sizeof(address->bytes); ++i) {
        value = (value << 8) | (uint32_t)address->bytes[i];
    }
    return value;
}

static bool esp8266_wifi_ipv4_unicast(const esp8266_ipv4_t *address)
{
    return address->bytes[0] != 0u && address->bytes[0] != 127u &&
        address->bytes[0] < 224u;
}

#if ESP8266_ENABLE_WIFI_STA
/* Conventional station LAN: contiguous /1..30 and two distinct on-link hosts. */
static bool esp8266_wifi_ipv4_valid(const esp8266_static_ipv4_config_t *ip)
{
    const uint32_t address = esp8266_wifi_ipv4_word(&ip->address);
    const uint32_t gateway = esp8266_wifi_ipv4_word(&ip->gateway);
    const uint32_t mask = esp8266_wifi_ipv4_word(&ip->netmask);
    const uint32_t host = UINT32_MAX ^ mask;
    if (!mask || host < UINT32_C(3) || (host & (host + UINT32_C(1))) ||
        !esp8266_wifi_ipv4_unicast(&ip->address) ||
        !esp8266_wifi_ipv4_unicast(&ip->gateway) ||
        address == gateway || (address & mask) != (gateway & mask)) {
        return false;
    }
    const uint32_t a = address & host;
    const uint32_t g = gateway & host;
    return a && a != host && g && g != host;
}

#endif

/* Each quoted IPv4 address occupies at most 17 bytes. No libc formatting. */
static size_t esp8266_wifi_ipv4_text(uint8_t *text, const esp8266_ipv4_t *address)
{
    size_t n = 0u;
    text[n++] = '"';
    for (size_t i = 0u; i < sizeof(address->bytes); ++i) {
        const unsigned int value = address->bytes[i];
        if (i) {
            text[n++] = '.';
        }
        if (value >= 100u) {
            text[n++] = (uint8_t)('0' + value / 100u);
        }
        if (value >= 10u) {
            text[n++] = (uint8_t)('0' + (value / 10u) % 10u);
        }
        text[n++] = (uint8_t)('0' + value % 10u);
    }
    text[n++] = '"';
    return n;
}

#endif

#if ESP8266_ENABLE_WIFI_STA
esp8266_status_t esp8266_wifi_configure_ipv4(
    esp8266_handle_t *h, const esp8266_station_ipv4_config_t *config,
    esp8266_transaction_id_t *id)
{
    if (!h || !config || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const uint32_t effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK;
    if (config->mode == ESP8266_IP_MODE_DHCP) {
        /* Bit 0 selects only station DHCP; SoftAP DHCP is untouched. */
        return esp8266_wifi_admit(h, "AT+CWDHCP=1,1",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWDHCP, .effects = effects,
            .observation = ESP8266_WIFI_OBS_DHCP, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
    }
    if (config->mode != ESP8266_IP_MODE_STATIC ||
        !esp8266_wifi_ipv4_valid(&config->static_ip)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    /* CIPSTA itself disables DHCP on the qualified ESP-AT grammar. */
    uint8_t text[sizeof("AT+CIPSTA=") + 3u * 17u + 2u];
    size_t n = sizeof("AT+CIPSTA=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPSTA=", n);
    n += esp8266_wifi_ipv4_text(text + n, &config->static_ip.address);
    text[n++] = ',';
    n += esp8266_wifi_ipv4_text(text + n, &config->static_ip.gateway);
    text[n++] = ',';
    n += esp8266_wifi_ipv4_text(text + n, &config->static_ip.netmask);
    text[n] = 0u;
    return esp8266_wifi_admit(h, (const char *)text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPSTA, .effects = effects,
            .observation = ESP8266_WIFI_OBS_STATIC_IP, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

esp8266_status_t esp8266_wifi_qualify_sta_ipv4(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CIPSTA?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPSTA, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_STA_IPV4, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

esp8266_status_t esp8266_wifi_query_sta_mac(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CIPSTAMAC?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPSTAMAC, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_STA_MAC, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

/* Conservative single DNS-label hostname; never accept AT delimiters. */
static bool esp8266_wifi_hostname_valid(const esp8266_const_buffer_t *name)
{
    if (!name || !name->data || !name->length || name->length > 32u ||
        name->data[0] == '-' || name->data[name->length - 1u] == '-') {
        return false;
    }
    for (size_t i = 0u; i < name->length; ++i) {
        const uint8_t b = name->data[i];
        if (!((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
              (b >= '0' && b <= '9') || b == '-')) {
            return false;
        }
    }
    return true;
}

esp8266_status_t esp8266_wifi_set_hostname(
    esp8266_handle_t *h, const esp8266_const_buffer_t *name,
    esp8266_transaction_id_t *id)
{
    if (!h || !id || !esp8266_wifi_hostname_valid(name)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    uint8_t text[sizeof("AT+CWHOSTNAME=") + 34u];
    size_t n = sizeof("AT+CWHOSTNAME=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CWHOSTNAME=", n);
    n += esp8266_wifi_quote(text + n, name);
    text[n] = 0u;
    return esp8266_wifi_admit(h, (const char *)text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWHOSTNAME, .effects = ESP8266_AT_EFFECT_WIFI,
            .observation = ESP8266_WIFI_OBS_HOSTNAME_SET, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

esp8266_status_t esp8266_wifi_query_hostname(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CWHOSTNAME?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWHOSTNAME, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_HOSTNAME_QUERY, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

#if ESP8266_ENABLE_DNS
esp8266_status_t esp8266_wifi_configure_dns(
    esp8266_handle_t *h, const esp8266_dns_config_t *config,
    esp8266_transaction_id_t *id)
{
    if (!h || !config || !id || config->server_count > 3u ||
        (config->manual ? !config->server_count : config->server_count != 0u)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    for (size_t i = 0u; i < config->server_count; ++i) {
        if (!esp8266_wifi_ipv4_unicast(&config->servers[i])) {
            return ESP8266_ERROR_INVALID_ARG;
        }
        for (size_t j = 0u; j < i; ++j) {
            if (esp8266_wifi_ipv4_word(&config->servers[i]) ==
                esp8266_wifi_ipv4_word(&config->servers[j])) {
                return ESP8266_ERROR_INVALID_ARG;
            }
        }
    }
    uint8_t text[sizeof("AT+CIPDNS=1") + 3u * 18u];
    size_t n = sizeof("AT+CIPDNS=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPDNS=", n);
    text[n++] = config->manual ? '1' : '0';
    for (size_t i = 0u; i < config->server_count; ++i) {
        text[n++] = ',';
        n += esp8266_wifi_ipv4_text(text + n, &config->servers[i]);
    }
    text[n] = 0u;
    return esp8266_wifi_admit(h, (const char *)text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPDNS, .effects = ESP8266_AT_EFFECT_NETWORK,
            .observation = ESP8266_WIFI_OBS_DNS_SET, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}

esp8266_status_t esp8266_wifi_query_dns(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CIPDNS?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPDNS, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_DNS_QUERY, .mode = ESP8266_WIFI_MODE_STATION
        }, id);
}
#endif
#endif

#if ESP8266_ENABLE_WIFI_AP
esp8266_status_t esp8266_wifi_configure_ap(
    esp8266_handle_t *h, const esp8266_softap_config_t *config,
    esp8266_transaction_id_t *id)
{
    if (!h || !config || !id ||
        !esp8266_wifi_credential(&config->ssid, 32u, false, false) ||
        !esp8266_wifi_credential(&config->password, 64u, true, true) ||
        !config->channel || config->channel > 11u ||
        !config->max_stations || config->max_stations > 10u) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    uint8_t auth;
    switch (config->auth_mode) {
    case ESP8266_AUTH_OPEN: auth = 0u; break;
    case ESP8266_AUTH_WPA_PSK: auth = 2u; break;
    case ESP8266_AUTH_WPA2_PSK: auth = 3u; break;
    case ESP8266_AUTH_WPA_WPA2_PSK: auth = 4u; break;
    default: return ESP8266_ERROR_UNSUPPORTED;
    }
    if ((!auth && config->password.length) ||
        (auth && config->password.length < 8u)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (config->password.length == 64u) {
        /* A full-length PSK must be hexadecimal, not a 64-byte passphrase. */
        for (size_t i = 0u; i < config->password.length; ++i) {
            const uint8_t b = config->password.data[i];
            if (!((b >= '0' && b <= '9') || (b >= 'a' && b <= 'f') ||
                  (b >= 'A' && b <= 'F'))) {
                return ESP8266_ERROR_INVALID_ARG;
            }
        }
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    /* A 64-byte PSK is hexadecimal, so at most 63 password bytes
     * need escaping. Include four quotes, five commas, six digits and NUL. */
    uint8_t text[sizeof("AT+CWSAP=") + 2u * 32u + 2u * 63u + 4u + 5u + 6u];
    size_t n = sizeof("AT+CWSAP=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CWSAP=", n);
    n += esp8266_wifi_quote(text + n, &config->ssid);
    text[n++] = ',';
    n += esp8266_wifi_quote(text + n, &config->password);
    text[n++] = ',';
    if (config->channel >= 10u) {
        text[n++] = '1';
    }
    text[n++] = (uint8_t)('0' + config->channel % 10u);
    text[n++] = ',';
    text[n++] = (uint8_t)('0' + auth);
    text[n++] = ',';
    if (config->max_stations == 10u) {
        text[n++] = '1';
    }
    text[n++] = (uint8_t)('0' + config->max_stations % 10u);
    text[n++] = ',';
    text[n++] = config->hidden ? '1' : '0';
    text[n] = 0u;
    static const esp8266_wifi_admission_t request = {
        .command = ESP8266_CMD_CWSAP, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
        .observation = ESP8266_WIFI_OBS_AP, .mode = ESP8266_WIFI_MODE_SOFTAP
    };
    const esp8266_status_t status = esp8266_wifi_admit(h, (const char *)text, &request, id);
    esp8266_wifi_erase(text, sizeof(text));
    return status;
}

esp8266_status_t esp8266_wifi_set_dhcp_server_enabled(
    esp8266_handle_t *h, bool enabled, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, enabled ? "AT+CWDHCP=1,2" : "AT+CWDHCP=0,2",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWDHCP, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
            .observation = enabled ? ESP8266_WIFI_OBS_AP_DHCP_ON : ESP8266_WIFI_OBS_AP_DHCP_OFF, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
esp8266_status_t esp8266_wifi_query_dhcp_server(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CWDHCP?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWDHCP, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_AP_DHCP_QUERY, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}

#endif

esp8266_status_t esp8266_wifi_qualify_ap_ipv4(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CIPAP?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPAP, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_AP_IPV4, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}

esp8266_status_t esp8266_wifi_query_ap_mac(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    return esp8266_wifi_admit(h, "AT+CIPAPMAC?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CIPAPMAC, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_AP_MAC, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}

/* Both endpoints must be usable on-link hosts; neither AP nor gateway may be leased. */
static bool esp8266_wifi_lease_valid(const esp8266_static_ipv4_config_t *ip,
                                     const esp8266_dhcp_server_config_t *config)
{
    const uint32_t mask = esp8266_wifi_ipv4_word(&ip->netmask);
    const uint32_t host = UINT32_MAX ^ mask;
    const uint32_t ap = esp8266_wifi_ipv4_word(&ip->address);
    const uint32_t gw = esp8266_wifi_ipv4_word(&ip->gateway);
    const uint32_t first = esp8266_wifi_ipv4_word(&config->start_address);
    const uint32_t last = esp8266_wifi_ipv4_word(&config->end_address);
    const uint32_t network = ap & mask;
    return mask && host >= UINT32_C(3) && !(host & (host + UINT32_C(1))) &&
        esp8266_wifi_ipv4_unicast(&config->start_address) &&
        esp8266_wifi_ipv4_unicast(&config->end_address) &&
        first <= last && (first & mask) == network && (last & mask) == network &&
        first > network && last < (network | host) &&
        (ap < first || ap > last) && (gw < first || gw > last);
}

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
esp8266_status_t esp8266_wifi_list_dhcp_stations(
    esp8266_handle_t *h, esp8266_buffer_t *response, esp8266_transaction_id_t *id)
{
    if (!response || !response->data || !response->capacity) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    return esp8266_wifi_admit(h, "AT+CWLIF",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWLIF, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_AP_STATIONS, .mode = ESP8266_WIFI_MODE_SOFTAP,
            .response = *response
        }, id);
}

esp8266_status_t esp8266_wifi_query_dhcp_pool(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    if (!h || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (esp8266_operation_busy(h)) {
        return ESP8266_ERROR_BUSY;
    }
    if (!h->wifi.ap_ipv4_known || !h->wifi.ap_dhcp_known || !h->wifi.ap_dhcp_enabled) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return esp8266_wifi_admit(h, "AT+CWDHCPS?",
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWDHCPS, .effects = ESP8266_AT_EFFECT_NONE,
            .observation = ESP8266_WIFI_OBS_AP_POOL_QUERY, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}

#endif

esp8266_status_t esp8266_wifi_configure_dhcp_server(
    esp8266_handle_t *h, const esp8266_dhcp_server_config_t *config,
    esp8266_transaction_id_t *id)
{
    if (!h || !config || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (!config->enabled) {
        return esp8266_wifi_set_dhcp_server_enabled(h, false, id);
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (esp8266_operation_busy(h)) {
        return ESP8266_ERROR_BUSY;
    }
    if (config->lease_time_s < 60u || config->lease_time_s > UINT32_C(172800) ||
        config->lease_time_s % 60u) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (!h->wifi.ap_ipv4_known || !h->wifi.ap_dhcp_known || !h->wifi.ap_dhcp_enabled) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!esp8266_wifi_lease_valid(&h->wifi.ap_ipv4, config)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    uint8_t text[56];
    size_t n = sizeof("AT+CWDHCPS=1,") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CWDHCPS=1,", n);
    uint32_t minutes = config->lease_time_s / 60u;
    uint8_t digits[4];
    size_t count = 0u;
    do {
        digits[count++] = (uint8_t)('0' + minutes % 10u);
        minutes /= 10u;
    } while (minutes);
    while (count) {
        text[n++] = digits[--count];
    }
    text[n++] = ',';
    n += esp8266_wifi_ipv4_text(text + n, &config->start_address);
    text[n++] = ',';
    n += esp8266_wifi_ipv4_text(text + n, &config->end_address);
    text[n] = 0u;
    return esp8266_wifi_admit(h, (const char *)text,
        &(const esp8266_wifi_admission_t){
            .command = ESP8266_CMD_CWDHCPS, .effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK,
            .observation = ESP8266_WIFI_OBS_AP_LEASE, .mode = ESP8266_WIFI_MODE_SOFTAP
        }, id);
}
#endif

#if ESP8266_ENABLE_WIFI_SCAN
/* Scan grammar is explicitly established, never inferred from an arbitrary row. */
static esp8266_status_t esp8266_scan_admit(
    esp8266_handle_t *h, const esp8266_command_t *cmd, bool prepare,
    esp8266_transaction_id_t *id)
{
    esp8266_status_t status = esp8266_submit_validate(h, cmd, id,
        ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    const uint32_t features = ESP8266_FEATURE_WIFI_SCAN | ESP8266_FEATURE_WIFI_STA;
    const uint32_t profile = h->profile->capabilities.known & h->profile->capabilities.supported;
    if ((h->config.features & features) != features || !(profile & ESP8266_FW_WIFI_SCAN) ||
        h->profile->family != ESP8266_FIRMWARE_ESP_AT ||
        (h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!h->wifi.volatile_config || (!prepare && !h->wifi.scan_prepared) ||
        (h->wifi.mode != ESP8266_WIFI_MODE_STATION &&
         h->wifi.mode != ESP8266_WIFI_MODE_STA_AP)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
#if ESP8266_ENABLE_NETWORK
    if (h->config.network.connections.capacity && !esp8266_net_pristine(h)) {
        return ESP8266_ERROR_BUSY;
    }
#endif
    const esp8266_command_request_t rule = {
        .id = prepare ? ESP8266_CMD_CWLAPOPT : ESP8266_CMD_CWLAP,
        .type = prepare ? ESP8266_AT_SET : ESP8266_AT_EXECUTE
    };
    if (!esp8266_submit_rule_valid(h, cmd, &rule, prepare ? "AT+CWLAPOPT" : "AT+CWLAP")) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    esp8266_admission_t next = {
        .wifi_observation = prepare ? ESP8266_WIFI_OBS_SCAN_PREPARE : ESP8266_WIFI_OBS_SCAN
    };
    status = esp8266_submit_prepare_wifi(h, cmd, &next);
    return status == ESP8266_OK ? esp8266_submit_admit(h, &next, id) : status;
}

esp8266_status_t esp8266_wifi_prepare_scan(
    esp8266_handle_t *h, esp8266_transaction_id_t *id)
{
    static const uint8_t text[] = "AT+CWLAPOPT=1,31,-100,65535";
    const esp8266_command_t cmd = {
        .command = {text, sizeof(text) - 1u}, .effects = ESP8266_AT_EFFECT_PARSER
    };
    return esp8266_scan_admit(h, &cmd, true, id);
}

esp8266_status_t esp8266_wifi_scan(
    esp8266_handle_t *h, esp8266_buffer_t *response, esp8266_transaction_id_t *id)
{
    if (!response || !response->data || !response->capacity) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    static const uint8_t text[] = "AT+CWLAP";
    const esp8266_command_t cmd = {
        .command = {text, sizeof(text) - 1u}, .response = *response
    };
    return esp8266_scan_admit(h, &cmd, false, id);
}
#endif
#endif
#endif


#if ESP8266_ENABLE_NETWORK
/* Snapshot APIs never sample the UART and preserve outputs on rejection. */
static esp8266_status_t esp8266_net_access(const esp8266_handle_t *h)
{
    if (!h) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port || h->state != ESP8266_STATE_READY || !h->synchronized ||
        h->fault.latched || !h->session_id || !h->network.table_valid ||
        !h->config.network.connections.data) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return ESP8266_OK;
}

static bool esp8266_net_current(const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    return c->handle.session_id == h->session_id && c->handle.generation &&
        (c->state == ESP8266_CONNECTION_OPEN || c->state == ESP8266_CONNECTION_CLOSED);
}

static esp8266_connection_t *esp8266_net_lookup(const esp8266_handle_t *h,
                                                const esp8266_connection_handle_t *id)
{
    const esp8266_connection_storage_t *s = &h->config.network.connections;
    esp8266_connection_t *found = NULL;
    for (size_t i = 0u; i < s->capacity; ++i) {
        esp8266_connection_t *c = &s->data[i];
        if (esp8266_net_current(h, c) && c->handle.link_id == id->link_id &&
            c->handle.session_id == id->session_id && c->handle.generation == id->generation) {
            if (found) {
                return NULL;
            }
            found = c;
        }
    }
    return found;
}

esp8266_status_t esp8266_get_connection_at(
    const esp8266_handle_t *h, size_t slot, esp8266_connection_handle_t *id)
{
    if (!id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t status = esp8266_net_access(h);
    if (status != ESP8266_OK) {
        return status;
    }
    if (slot >= h->config.network.connections.capacity) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_connection_t *c = &h->config.network.connections.data[slot];
    if (!esp8266_net_current(h, c)) {
        return ESP8266_ERROR_NO_DATA;
    }
    *id = c->handle;
    return ESP8266_OK;
}

esp8266_status_t esp8266_get_connection(
    const esp8266_handle_t *h, const esp8266_connection_handle_t *id, esp8266_connection_t *record)
{
    if (!id || !record) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t status = esp8266_net_access(h);
    if (status != ESP8266_OK) {
        return status;
    }
    const esp8266_connection_t *c = esp8266_net_lookup(h, id);
    if (!c) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    *record = *c;
    return ESP8266_OK;
}

esp8266_status_t esp8266_configure_rx(
    esp8266_handle_t *h, const esp8266_connection_handle_t *id, const esp8266_rx_config_t *config)
{
    if (!id || !config) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t status = esp8266_net_access(h);
    if (status != ESP8266_OK) {
        return status;
    }
#if ESP8266_ENABLE_SERVER_SHARED_RX
    if (esp8266_server_shared_rx(&h->config.network)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
#endif
    esp8266_connection_t *c = esp8266_net_lookup(h, id);
    if (!c || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    if (esp8266_operation_busy(h) || !esp8266_recovery_boundary_valid(h) ||
        c->buffered_rx_bytes || c->firmware_pending_rx_bytes) {
        return ESP8266_ERROR_BUSY;
    }
    if (c->transport != ESP8266_TRANSPORT_TCP && c->transport != ESP8266_TRANSPORT_TLS) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!esp8266_rx_storage_valid(config, h->config.features)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    c->rx = *config;
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER || ESP8266_ENABLE_UDP
    c->rx_read_offset = c->rx_write_offset = 0u;
#endif
    return ESP8266_OK;
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/* Build bounded ASCII command text in a temporary span. No stdio or allocation. */
static size_t esp8266_net_decimal(uint8_t *dst, uint32_t value)
{
    uint8_t reverse[10];
    size_t n = 0u;
    do {
        reverse[n++] = (uint8_t)('0' + value % 10u);
        value /= 10u;
    } while (value);
    for (size_t i = 0u; i < n; ++i) {
        dst[i] = reverse[n - 1u - i];
    }
    return n;
}

#endif

#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP
static bool esp8266_net_host(const esp8266_remote_host_t *r)
{
    if (!r->hostname.data || !r->hostname.length || r->hostname.length > 253u ||
        !r->port || (r->family != ESP8266_IP_NONE && r->family != ESP8266_IP_V4)) {
        return false;
    }
    /* Deliberately allow only DNS/IPv4 ASCII, not AT separators or escapes. */
    for (size_t i = 0u; i < r->hostname.length; ++i) {
        const uint8_t b = r->hostname.data[i];
        if (!((b >= 'a' && b <= 'z') || (b >= 'A' && b <= 'Z') ||
              (b >= '0' && b <= '9') || b == '-' || b == '.')) {
            return false;
        }
    }
    return true;
}

#endif

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
typedef struct {
    size_t slot;
    esp8266_transport_t transport;
    bool opening;
} esp8266_net_admission_t;

static esp8266_status_t esp8266_net_admit(
    esp8266_handle_t *h,
    const esp8266_command_t *cmd,
    const esp8266_net_admission_t *request,
    esp8266_transaction_id_t *id
)
{
    const size_t slot = request->slot;
    const bool opening = request->opening;
    const esp8266_transport_t transport = request->transport;
#if !(ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP)
    if (opening) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
#endif
    bool accepted_socket = false;
#if ESP8266_ENABLE_TCP_SERVER
    if (!opening) {
        const esp8266_connection_t *c = &h->config.network.connections.data[slot];
        if (c->role == ESP8266_ROLE_SERVER_ACCEPTED) {
            accepted_socket = esp8266_server_socket_ready(h, c);
            if (!accepted_socket) {
                return ESP8266_ERROR_INVALID_STATE;
            }
        }
    }
#endif
    esp8266_status_t status = esp8266_submit_validate(h, cmd, id,
        accepted_socket ? ESP8266_SUBMIT_ACCEPTED_SOCKET : ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    const esp8266_command_request_t rule = {
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP
        .id = opening ? ESP8266_CMD_CIPSTART : ESP8266_CMD_CIPCLOSE,
#else
        .id = ESP8266_CMD_CIPCLOSE,
#endif
        .type = opening || h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE ?
            ESP8266_AT_SET : ESP8266_AT_EXECUTE
    };
    if ((h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) ||
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP
        !esp8266_submit_rule_valid(h, cmd, &rule, opening ? "AT+CIPSTART" : "AT+CIPCLOSE")) {
#else
        !esp8266_submit_rule_valid(h, cmd, &rule, "AT+CIPCLOSE")) {
#endif
        return ESP8266_ERROR_UNSUPPORTED;
    }
    status = esp8266_submit_text_valid(h, &cmd->command);
    if (status != ESP8266_OK) {
        return status;
    }
    esp8266_admission_t next = {
        .command = *cmd, .network_slot = slot, .network_value = (uint8_t)transport,
        .network_observation = opening ? ESP8266_NET_OBS_CONNECT : ESP8266_NET_OBS_CLOSE
    };
    if (!opening) {
        next.target = h->config.network.connections.data[slot].handle;
    }
    if (!esp8266_submit_timeouts(h, &next.command)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    return esp8266_submit_admit(h, &next, id);
}
#endif

#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
esp8266_status_t esp8266_connect(
    esp8266_handle_t *h, const esp8266_connect_request_t *request, esp8266_transaction_id_t *id)
{
    if (!h || !request || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP
    const esp8266_status_t status = esp8266_net_access(h);
    if (status != ESP8266_OK) {
        return status;
    }
    if (esp8266_operation_busy(h)) {
        return ESP8266_ERROR_BUSY;
    }
#if ESP8266_ENABLE_TCP_SERVER
    if (h->network.server.inbound_owned) {
        return ESP8266_ERROR_BUSY;
    }
#endif
    const bool tcp = ESP8266_ENABLE_TCP_CLIENT && request->transport == ESP8266_TRANSPORT_TCP;
    const bool udp = ESP8266_ENABLE_UDP && request->transport == ESP8266_TRANSPORT_UDP;
    if ((!tcp && !udp) || !h->profile || !h->network.remote_info_known ||
        (h->network.mode != ESP8266_CONNECTION_MODE_SINGLE &&
         h->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const uint32_t caps = h->firmware_caps.known & h->firmware_caps.supported;
    const uint32_t profile = h->profile->capabilities.known & h->profile->capabilities.supported;
    if (tcp && (request->local_port || !(h->config.features & ESP8266_FEATURE_TCP) ||
        !(profile & ESP8266_FW_TCP_CLIENT) || h->network.remote_info ||
        !((h->network.rx_mode == ESP8266_RX_MODE_ACTIVE && (caps & ESP8266_FW_ACTIVE_RX))
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
          || (h->network.rx_mode == ESP8266_RX_MODE_PASSIVE &&
              (h->config.features & ESP8266_FEATURE_PASSIVE_RX) &&
              (caps & ESP8266_FW_PASSIVE_RX_TCP) && h->profile->limits.max_receive_length)
#endif
        ))) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    /* Packet preservation is a profile attestation, not inferred from CONNECT. */
    const uint32_t udp_caps = ESP8266_FW_UDP | ESP8266_FW_UDP_DATAGRAM | ESP8266_FW_ACTIVE_RX;
    if (udp && (!(h->config.features & ESP8266_FEATURE_UDP) ||
        (profile & udp_caps) != udp_caps || !(caps & ESP8266_FW_ACTIVE_RX) ||
        h->network.rx_mode != ESP8266_RX_MODE_ACTIVE || !h->profile->limits.max_frame_length)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!esp8266_net_host(&request->remote)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const bool multiple = h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE;
    if (multiple && !(h->firmware_caps.known & h->firmware_caps.supported & ESP8266_FW_MULTI_CONNECTION)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    size_t count = h->config.network.connections.capacity;
    if (count > h->profile->limits.max_connections) {
        count = h->profile->limits.max_connections;
    }
    if (!multiple && count > 1u) {
        count = 1u;
    }
    size_t slot = 0u;
    for (; slot < count; ++slot) {
        const esp8266_connection_t *c = &h->config.network.connections.data[slot];
        if ((c->state == ESP8266_CONNECTION_UNKNOWN || c->state == ESP8266_CONNECTION_CLOSED) &&
            !c->buffered_rx_bytes && !c->firmware_pending_rx_bytes && !c->rx_data_lost &&
            c->handle.generation != UINT32_MAX &&
            (!c->handle.generation || c->handle.link_id == slot) &&
#if ESP8266_ENABLE_UDP
            !c->datagram_count &&
#endif
            ((tcp && (c->rx.mode == ESP8266_RX_STORAGE_LINEAR || c->rx.mode == ESP8266_RX_STORAGE_RING)) ||
             (udp && c->rx.mode == ESP8266_RX_STORAGE_DATAGRAM)) &&
            esp8266_rx_storage_valid(&c->rx, h->config.features)) {
            break;
        }
    }
    if (slot == count) {
        return ESP8266_ERROR_BUSY;
    }
    /* 253-byte host + fixed punctuation/decimal fields fits this bound. */
    uint8_t text[296];
    size_t n = sizeof("AT+CIPSTART=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPSTART=", n);
    if (multiple) {
        n += esp8266_net_decimal(text + n, (uint32_t)slot);
        text[n++] = ',';
    }
    esp8266_build_copy(text + n, (const uint8_t *)(udp ? "\"UDP\",\"" : "\"TCP\",\""), 7u);
    n += 7u;
    esp8266_build_copy(text + n, request->remote.hostname.data, request->remote.hostname.length);
    n += request->remote.hostname.length;
    text[n++] = '"';
    text[n++] = ',';
    n += esp8266_net_decimal(text + n, request->remote.port);
    if (udp && request->local_port) {
        text[n++] = ',';
        n += esp8266_net_decimal(text + n, request->local_port);
        text[n++] = ',';
        text[n++] = '0';
    }
    /* Omitted UDP mode is documented as fixed peer (mode 0). */
    const esp8266_command_t cmd = {.command = {text, n}, .effects = ESP8266_AT_EFFECT_NETWORK};
    return esp8266_net_admit(h, &cmd,
        &(const esp8266_net_admission_t){
            .slot = slot, .transport = request->transport, .opening = true
        }, id);
#else
    return ESP8266_ERROR_UNSUPPORTED;
#endif
}

#endif

esp8266_status_t esp8266_disconnect(
    esp8266_handle_t *h, const esp8266_connection_handle_t *connection, esp8266_transaction_id_t *id)
{
    if (!h || !connection || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    const esp8266_status_t status = esp8266_net_access(h);
    if (status != ESP8266_OK) {
        return status;
    }
    const esp8266_connection_t *c = esp8266_net_lookup(h, connection);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    if (h->network.rx_mode == ESP8266_RX_MODE_PASSIVE && c->firmware_pending_rx_bytes) {
        return ESP8266_ERROR_BUSY;
    }
    if (!((ESP8266_ENABLE_TCP && c->transport == ESP8266_TRANSPORT_TCP) ||
          (ESP8266_ENABLE_UDP && c->transport == ESP8266_TRANSPORT_UDP &&
           c->role == ESP8266_ROLE_DATAGRAM)) ||
        (h->network.mode != ESP8266_CONNECTION_MODE_SINGLE &&
         h->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    uint8_t text[24];
    size_t n = sizeof("AT+CIPCLOSE") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPCLOSE", n);
    if (h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE) {
        text[n++] = '=';
        n += esp8266_net_decimal(text + n, connection->link_id);
    }
    const esp8266_command_t cmd = {.command = {text, n}, .effects = ESP8266_AT_EFFECT_NETWORK};
    return esp8266_net_admit(h, &cmd,
        &(const esp8266_net_admission_t){
            .slot = (size_t)(c - h->config.network.connections.data), .transport = c->transport, .opening = false
        }, id);
#else
    return ESP8266_ERROR_UNSUPPORTED;
#endif
}

/* Typed wire qualification uses the same strict response ownership as raw AT.
 * It remains available when the raw public API is compiled out. */
esp8266_status_t esp8266_qualify_network(
    esp8266_handle_t *h, esp8266_network_probe_t probe, esp8266_transaction_id_t *id)
{
    if (!h || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const char *text;
    uint32_t effects = ESP8266_AT_EFFECT_NONE;
    switch (probe) {
    case ESP8266_NETWORK_PROBE_MUX: text = "AT+CIPMUX?"; break;
    case ESP8266_NETWORK_PROBE_RX_MODE: text = "AT+CIPRECVMODE?"; break;
    case ESP8266_NETWORK_PROBE_EMPTY_TABLE: text = "AT+CIPSTATE?"; break;
    case ESP8266_NETWORK_PROBE_DINFO_OFF:
        text = "AT+CIPDINFO=0";
        effects = ESP8266_AT_EFFECT_PARSER;
        break;
    case ESP8266_NETWORK_PROBE_DINFO_ON:
        text = "AT+CIPDINFO=1";
        effects = ESP8266_AT_EFFECT_PARSER;
        break;
    default: return ESP8266_ERROR_INVALID_ARG;
    }
    size_t n = 0u;
    while (text[n]) {
        ++n;
    }
    const esp8266_command_t cmd = {
        .command = {(const uint8_t *)text, n}, .effects = effects
    };
    esp8266_status_t status = esp8266_submit_validate(h, &cmd, id,
        ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!esp8266_net_form(h, &cmd)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    esp8266_admission_t next = {0};
    status = esp8266_submit_prepare(h, &cmd, &next, false);
    return status == ESP8266_OK ? esp8266_submit_admit(h, &next, id) : status;
}

/* Mode mutation is only permitted in a proven empty, never-used table.
 * No change of grammar while any old link identity or buffered data exists. */
static esp8266_status_t esp8266_net_set_mode(
    esp8266_handle_t *h, bool mux, bool one, esp8266_transaction_id_t *id)
{
    if (!h || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const char *text = mux ? (one ? "AT+CIPMUX=1" : "AT+CIPMUX=0") :
        (one ? "AT+CIPRECVMODE=1" : "AT+CIPRECVMODE=0");
    const esp8266_command_t cmd = {
        .command = {(const uint8_t *)text,
            mux ? sizeof("AT+CIPMUX=0") - 1u : sizeof("AT+CIPRECVMODE=0") - 1u},
        .effects = ESP8266_AT_EFFECT_PARSER | ESP8266_AT_EFFECT_NETWORK
    };
    esp8266_status_t status = esp8266_submit_validate(h, &cmd, id,
        ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!h->network.table_valid || !esp8266_net_pristine(h)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!(h->config.features & (ESP8266_FEATURE_TCP | ESP8266_FEATURE_TLS |
                                ESP8266_FEATURE_UDP)) ||
        (h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!mux && one && !(h->config.features & ESP8266_FEATURE_PASSIVE_RX)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const uint32_t cap = mux ? (one ? ESP8266_FW_MULTI_CONNECTION : 0u) :
        (one ? ESP8266_FW_PASSIVE_RX_TCP : ESP8266_FW_ACTIVE_RX);
    if ((h->profile->capabilities.known & h->profile->capabilities.supported & cap) != cap) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const esp8266_command_request_t rule = {
        .id = mux ? ESP8266_CMD_CIPMUX : ESP8266_CMD_CIPRECVMODE, .type = ESP8266_AT_SET
    };
    if (!esp8266_submit_rule_valid(h, &cmd, &rule, mux ? "AT+CIPMUX" : "AT+CIPRECVMODE")) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    status = esp8266_submit_text_valid(h, &cmd.command);
    if (status != ESP8266_OK) {
        return status;
    }
    esp8266_admission_t next = {
        .command = cmd, .network_value = one ? 1u : 0u,
        .network_observation = mux ? ESP8266_NET_OBS_MUX_SET : ESP8266_NET_OBS_RX_SET
    };
    if (!esp8266_submit_timeouts(h, &next.command)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    return esp8266_submit_admit(h, &next, id);
}

esp8266_status_t esp8266_set_connection_mode(
    esp8266_handle_t *h, esp8266_connection_mode_t mode, esp8266_transaction_id_t *id)
{
    if (mode != ESP8266_CONNECTION_MODE_SINGLE && mode != ESP8266_CONNECTION_MODE_MULTIPLE) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    return esp8266_net_set_mode(h, true, mode == ESP8266_CONNECTION_MODE_MULTIPLE, id);
}

esp8266_status_t esp8266_set_receive_mode(
    esp8266_handle_t *h, esp8266_rx_mode_t mode, esp8266_transaction_id_t *id)
{
    if (mode != ESP8266_RX_MODE_ACTIVE && mode != ESP8266_RX_MODE_PASSIVE) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    return esp8266_net_set_mode(h, false, mode == ESP8266_RX_MODE_PASSIVE, id);
}

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/* Typed stream and datagram paths share admission, never destination override syntax. */
/* Typed send has already qualified the live session and socket. Distinguish
 * a drainable boundary from lost framing or an unretirable TX epoch.
 * Do not change the stricter admission predicate used by other operations. */
static bool esp8266_send_boundary_busy(const esp8266_handle_t *h)
{
    const esp8266_parser_context_t *p = &h->parser;
    if (p->chunk_offset > p->chunk_length ||
        p->chunk_length > h->config.workspace.rx_chunk.capacity ||
        p->line_length > h->config.workspace.line.capacity ||
        (h->tx_quiescence_required &&
         (!(h->port->capabilities & ESP8266_HW_TX_QUIESCENCE) ||
          !h->port->optional.query_tx_idle))) {
        return false;
    }
    switch (p->state) {
    case ESP8266_PARSER_TEXT:
        return !p->frame_remaining && !p->frame_deadline_valid && !p->header_quoted &&
            (p->line_length || p->cr_pending || p->chunk_offset != p->chunk_length ||
             h->tx_quiescence_required);
    case ESP8266_PARSER_HEADER:
        return p->frame_deadline_valid && !p->frame_remaining && !p->cr_pending;
    case ESP8266_PARSER_BINARY:
    case ESP8266_PARSER_DISCARD_BINARY:
        return p->frame_deadline_valid && p->frame_remaining &&
            p->frame_remaining <= p->frame_length && !p->cr_pending && !p->header_quoted;
    default:
        return false;
    }
}

typedef struct {
    const esp8266_send_request_t *request;
    bool datagram;
} esp8266_net_send_t;

static esp8266_status_t esp8266_net_send(
    esp8266_handle_t *h,
    const esp8266_net_send_t *send,
    esp8266_transaction_id_t *id
)
{
    const esp8266_send_request_t *request = send->request;
    const bool datagram = send->datagram;
    if (!h || !request || !request->connection || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_connection_handle_t *connection = request->connection;
    const esp8266_status_t access = esp8266_net_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    if (esp8266_operation_busy(h)) {
        return ESP8266_ERROR_BUSY;
    }
    const esp8266_connection_t *c = esp8266_net_lookup(h, connection);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    uint8_t text[32];
    size_t n = sizeof("AT+CIPSEND=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPSEND=", n);
    esp8266_command_t cmd = {
        .command = {text, n}, .payload = request->payload, .options = request->options,
        .completion = ESP8266_COMPLETION_PROMPT_SEND, .effects = ESP8266_AT_EFFECT_NETWORK,
        .tx_mode = request->tx_mode
#if ESP8266_ENABLE_TX_STREAM
        , .provider = request->provider, .provider_context = request->provider_context,
        .stream_length = request->stream_length
#endif
    };
    bool accepted_socket = false;
#if ESP8266_ENABLE_TCP_SERVER
    accepted_socket = !datagram && esp8266_server_socket_ready(h, c);
#endif
    esp8266_status_t status = esp8266_submit_validate(h, &cmd, id,
        accepted_socket ? ESP8266_SUBMIT_ACCEPTED_SOCKET : ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status == ESP8266_ERROR_INVALID_STATE && esp8266_send_boundary_busy(h) ?
            ESP8266_ERROR_BUSY : status;
    }
    uint32_t length;
    status = esp8266_submit_payload(h, &cmd, &length);
    if (status != ESP8266_OK) {
        return status;
    }
    if (h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE) {
        n += esp8266_net_decimal(text + n, connection->link_id);
        text[n++] = ',';
    } else if (h->network.mode != ESP8266_CONNECTION_MODE_SINGLE || connection->link_id) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    n += esp8266_net_decimal(text + n, length);
    cmd.command.length = n;
    esp8266_admission_t next = {0};
    status = esp8266_submit_prepare(h, &cmd, &next, datagram);
    if (status != ESP8266_OK) {
        return status;
    }
    if (next.target.session_id != connection->session_id ||
        next.target.generation != connection->generation || next.target.link_id != connection->link_id) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    return esp8266_submit_admit(h, &next, id);
}
#endif

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
esp8266_status_t esp8266_send(
    esp8266_handle_t *h,
    const esp8266_send_request_t *request,
    esp8266_transaction_id_t *id
)
{
    return esp8266_net_send(h, &(const esp8266_net_send_t){
        .request = request, .datagram = false
    }, id);
}
#endif

#if ESP8266_ENABLE_UDP
esp8266_status_t esp8266_send_datagram(
    esp8266_handle_t *h,
    const esp8266_datagram_send_t *request,
    esp8266_transaction_id_t *id
)
{
    if (!h || !request || !request->send.connection || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (request->remote_valid) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    return esp8266_net_send(h, &(const esp8266_net_send_t){
        .request = &request->send, .datagram = true
    }, id);
}
#endif

#endif

/* =========================================================================
 * API 07: esp8266_cancel
 * ========================================================================= */

/* Validate active ownership without consulting the hardware or changing the mailbox. */
static esp8266_status_t esp8266_cancel_validate(
    const esp8266_handle_t *handle,
    esp8266_transaction_id_t id
)
{
    if (!handle || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port || !handle->port->required.now_ms) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (handle->terminal.state != ESP8266_MAILBOX_RESERVED) {
        return handle->terminal.state == ESP8266_MAILBOX_EMPTY ||
            handle->terminal.state == ESP8266_MAILBOX_PENDING ?
            ESP8266_ERROR_NO_DATA : ESP8266_ERROR_INVALID_STATE;
    }
    if (handle->transaction.id != id) {
        return ESP8266_ERROR_NO_DATA;
    }
    switch (handle->transaction.state) {
    case ESP8266_TRANSACTION_COMMAND_TX:
    case ESP8266_TRANSACTION_WAIT_RESPONSE:
    case ESP8266_TRANSACTION_WAIT_PROMPT:
    case ESP8266_TRANSACTION_PAYLOAD_TX:
    case ESP8266_TRANSACTION_WAIT_SEND_RESULT:
    case ESP8266_TRANSACTION_CANCELING:
        return ESP8266_OK;
    default:
        return ESP8266_ERROR_INVALID_STATE;
    }
}

/* Only a provably unexposed initial command can terminate synchronously. */
static bool esp8266_terminal_unexposed(const esp8266_handle_t *handle)
{
    const esp8266_transaction_context_t *transaction = &handle->transaction;
    return transaction->state == ESP8266_TRANSACTION_COMMAND_TX &&
        transaction->command_offset == 0u && transaction->payload_offset == 0u &&
        transaction->response_length == 0u && !transaction->wire_exposed &&
        !handle->tx_quiescence_required;
}

#if ESP8266_ENABLE_STATISTICS
/* Increment a diagnostic count without modulo wrap. */
static void esp8266_terminal_increment(uint32_t *counter, bool *saturated)
{
    if (*counter != UINT32_MAX) {
        ++*counter;
    }
    if (*counter == UINT32_MAX) {
        *saturated = true;
    }
}

/* Count certainty and error categories independently; canceled is not failed. */
static void esp8266_terminal_count(esp8266_handle_t *handle, uint32_t duration)
{
    if (!(handle->config.features & ESP8266_FEATURE_STATISTICS)) {
        return;
    }
    esp8266_statistics_t *stats = handle->config.statistics;
    esp8266_terminal_increment(&stats->transaction.completed, &stats->saturated);
    const esp8266_transaction_result_t *r = &handle->terminal.result;
    switch (r->outcome) {
    case ESP8266_OUTCOME_SUCCEEDED:
        esp8266_terminal_increment(&stats->transaction.succeeded, &stats->saturated);
        break;
    case ESP8266_OUTCOME_FAILED:
        esp8266_terminal_increment(&stats->transaction.failed, &stats->saturated);
        break;
    case ESP8266_OUTCOME_UNKNOWN:
        esp8266_terminal_increment(&stats->transaction.unknown_outcomes, &stats->saturated);
        break;
    default:
        break;
    }
    if (r->status == ESP8266_ERROR_CANCELED) {
        esp8266_terminal_increment(&stats->transaction.canceled, &stats->saturated);
    }
    if (r->status == ESP8266_ERROR_TIMEOUT) {
        esp8266_terminal_increment(&stats->transaction.timeouts, &stats->saturated);
    }
    if (r->status == ESP8266_ERROR_FIRMWARE || r->status == ESP8266_ERROR_SEND_FAILED) {
        esp8266_terminal_increment(&stats->transaction.firmware_errors, &stats->saturated);
    }
    if (duration > stats->transaction.max_duration_ms) {
        stats->transaction.max_duration_ms = duration;
    }
}
#endif

#if ESP8266_ENABLE_EVENT_QUEUE
/* Publish an optional completion hint; a full queue cannot suppress the result. */
static void esp8266_terminal_event(esp8266_handle_t *handle)
{
    const esp8266_transaction_result_t *result = &handle->terminal.result;
    const esp8266_event_t event = {
        .data.transaction_id = result->transaction_id,
        .timestamp_ms = result->timestamp_ms,
        .session_id = result->session_id,
        .type = ESP8266_EVENT_COMMAND_COMPLETED
    };
    esp8266_event_enqueue(handle, &event);
}
#endif

/* Publish diagnostics only after the terminal slot and descriptor release are committed. */
static void esp8266_terminal_notify(esp8266_handle_t *handle, uint32_t duration, bool private_child)
{
    (void)handle;
    (void)duration;
    (void)private_child;
#if ESP8266_ENABLE_STATISTICS
    esp8266_terminal_count(handle, duration);
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    if (!private_child) {
        esp8266_terminal_event(handle);
    }
#endif
#if ESP8266_ENABLE_LOGGING
    const esp8266_log_config_t *log = &handle->config.logging;
    const esp8266_transaction_result_t *result = &handle->terminal.result;
    if ((handle->config.features & ESP8266_FEATURE_LOGGING) && log->level >= ESP8266_LOG_INFO) {
        const esp8266_log_record_t record = {
            .timestamp_ms = result->timestamp_ms,
            .session_id = result->session_id,
            .transaction_id = result->transaction_id,
            .level = ESP8266_LOG_INFO,
            .code = ESP8266_LOG_CODE_COMMAND_COMPLETED,
            .status = result->status
        };
        log->callback(log->user_context, &record);
    }
#endif
}

/* Check evidence of complete command/payload admission before known wire outcomes. */
static bool esp8266_terminal_wire_complete(const esp8266_transaction_context_t *t)
{
    return t->wire_exposed && t->command_length >= 3u &&
        t->command_offset == t->command_length;
}

/* A qualified SEND OK confirms the exact normal-mode send length, not peer delivery. */
static bool esp8266_terminal_send_complete(const esp8266_transaction_context_t *t)
{
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    if (t->command.completion != ESP8266_COMPLETION_PROMPT_SEND ||
        t->state != ESP8266_TRANSACTION_WAIT_SEND_RESULT || !t->payload_offset) {
        return false;
    }
#if ESP8266_ENABLE_TX_STREAM
    if (t->command.tx_mode == ESP8266_TX_STREAM) {
        return t->payload_offset == t->command.stream_length &&
            t->tx_chunk_offset == t->tx_chunk_length;
    }
#endif
    return t->payload_offset == t->command.payload.length;
#else
    (void)t;
    return false;
#endif
}

/* Match the same half-range deadline rule used by transaction execution. */
static bool esp8266_terminal_expired(const esp8266_transaction_context_t *t, esp8266_time_t now)
{
    return (t->phase_deadline_valid &&
            (uint32_t)(now - t->phase_deadline_ms) <= ESP8266_INTERVAL_MAX) ||
        (t->overall_deadline_valid &&
         (uint32_t)(now - t->overall_deadline_ms) <= ESP8266_INTERVAL_MAX);
}

/* Only a live, qualified final response can carry a known wire outcome. */
static bool esp8266_terminal_known_valid(
    const esp8266_handle_t *handle,
    const esp8266_transaction_decision_t *decision,
    esp8266_time_t now
)
{
    const esp8266_transaction_context_t *t = &handle->transaction;
    if (handle->state != ESP8266_STATE_READY || !handle->synchronized ||
        handle->fault.latched || t->session_id != handle->session_id ||
        t->cancel_requested || !esp8266_terminal_wire_complete(t) ||
        !handle->profile || (handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
        handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) ||
        !t->phase_deadline_valid || !t->overall_deadline_valid ||
        esp8266_terminal_expired(t, now) ||
        handle->parser.state != ESP8266_PARSER_TEXT || handle->parser.cr_pending ||
        handle->parser.line_length || handle->parser.header_quoted ||
        handle->parser.frame_remaining || handle->parser.frame_deadline_valid) {
        return false;
    }
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED) {
        return decision->status == ESP8266_OK &&
            ((t->command.completion == ESP8266_COMPLETION_OK_ERROR &&
              t->state == ESP8266_TRANSACTION_WAIT_RESPONSE && !t->payload_offset) ||
             esp8266_terminal_send_complete(t));
    }
    if (decision->status == ESP8266_ERROR_FIRMWARE) {
        return t->state == ESP8266_TRANSACTION_WAIT_RESPONSE && !t->payload_offset &&
            (t->command.completion == ESP8266_COMPLETION_OK_ERROR ||
             t->command.completion == ESP8266_COMPLETION_PROMPT_SEND);
    }
    return decision->status == ESP8266_ERROR_SEND_FAILED &&
        esp8266_terminal_send_complete(t);
}

/* Validate publication without touching the reserved slot on rejection. */
static bool esp8266_terminal_decision_valid(
    const esp8266_handle_t *handle,
    const esp8266_transaction_decision_t *decision,
    esp8266_time_t now
)
{
    if (decision->status == ESP8266_PENDING || decision->status == ESP8266_ERROR_BUSY ||
        decision->status == ESP8266_ERROR_NO_DATA ||
        (unsigned int)decision->status > (unsigned int)ESP8266_ERROR_ID_EXHAUSTED) {
        return false;
    }
    switch (decision->outcome) {
    case ESP8266_OUTCOME_UNKNOWN:
        return decision->status != ESP8266_OK;
    case ESP8266_OUTCOME_NOT_EXECUTED:
        return esp8266_terminal_unexposed(handle) &&
            (decision->status == ESP8266_ERROR_CANCELED ||
             (decision->status == ESP8266_ERROR_TIMEOUT &&
              esp8266_terminal_expired(&handle->transaction, now)));
    case ESP8266_OUTCOME_SUCCEEDED:
    case ESP8266_OUTCOME_FAILED:
        return esp8266_terminal_known_valid(handle, decision, now);
    default:
        return false;
    }
}

/* An uncertain stream must not admit another command merely because its result was taken. */
static void esp8266_terminal_invalidate(esp8266_handle_t *handle, esp8266_time_t now)
{
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_server_session_lost(handle, ESP8266_ERROR_SYNC_LOST);
#endif
    handle->synchronized = false;
#if ESP8266_ENABLE_WIFI
    /* All Wi-Fi observations belong to the lost synchronization boundary. */
    handle->wifi = (esp8266_wifi_context_t){0};
#endif
    if (handle->state == ESP8266_STATE_READY) {
        handle->state = ESP8266_STATE_UNSYNCHRONIZED;
    }
    (void)esp8266_parser_guard(&handle->parser, now, true);
#if ESP8266_ENABLE_NETWORK
    handle->network.table_valid = false;
#endif
}

/* =========================================================================
 * Internal T06: unsolicited report dispatch
 * ========================================================================= */

/* Only a complete LINE at a live qualified boundary can mutate observed state. */
static esp8266_status_t esp8266_urc_check(
    const esp8266_handle_t *handle,
    const esp8266_response_result_t *response
)
{
    if (!handle || !response || response->status != ESP8266_OK ||
        (unsigned int)response->kind > (unsigned int)ESP8266_RESPONSE_MALFORMED) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port || handle->state != ESP8266_STATE_READY) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!handle->synchronized || !handle->session_id || handle->fault.latched ||
        handle->parser.state == ESP8266_PARSER_LOST) {
        return ESP8266_ERROR_SYNC_LOST;
    }
    if (!handle->profile || (handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
        handle->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const esp8266_parser_context_t *p = &handle->parser;
    if (p->state != ESP8266_PARSER_TEXT || p->line_length || p->cr_pending ||
        p->header_quoted || p->frame_remaining || p->frame_deadline_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return ESP8266_OK;
}

#if ESP8266_ENABLE_NETWORK
/* An enabled transport may be affected even if station observation is disabled. */
static bool esp8266_urc_network_enabled(const esp8266_handle_t *handle)
{
    return (handle->config.features &
        (ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS)) != 0u;
}

/* The executor owns resolution of any affected public send. */
static bool esp8266_urc_send_active(const esp8266_handle_t *handle)
{
    return handle->terminal.state == ESP8266_MAILBOX_RESERVED &&
        handle->transaction.command.completion == ESP8266_COMPLETION_PROMPT_SEND;
}

/* Do not invent closed sockets or discard buffered host bytes on uncertainty. */
static esp8266_status_t esp8266_urc_table_unknown(esp8266_handle_t *handle)
{
    handle->network.table_valid = false;
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_server_session_lost(handle, ESP8266_ERROR_CONNECTION_LOST);
#endif
    return esp8266_urc_send_active(handle) ? ESP8266_ERROR_CONNECTION_LOST : ESP8266_OK;
}

/* Resolve exactly one current-session identity, including already-closed records. */
static esp8266_connection_t *esp8266_urc_find_link(
    esp8266_handle_t *handle,
    esp8266_link_id_t id
)
{
    const esp8266_connection_storage_t *storage = &handle->config.network.connections;
    esp8266_connection_t *found = NULL;
    if (!handle->network.table_valid || !storage->data) {
        return NULL;
    }
    for (size_t i = 0u; i < storage->capacity; ++i) {
        esp8266_connection_t *c = &storage->data[i];
        if (c->handle.session_id != handle->session_id || !c->handle.generation ||
            c->handle.link_id != id) {
            continue;
        }
        if (found) {
            return NULL;
        }
        found = c;
    }
    return found;
}

/* Close an identified record without freeing its identity, RX storage or data. */
static void esp8266_urc_close(
    esp8266_handle_t *handle,
    esp8266_connection_t *connection,
    esp8266_time_t now
)
{
    const bool changed = connection->state != ESP8266_CONNECTION_CLOSED;
    connection->state = ESP8266_CONNECTION_CLOSED;
    connection->pending_rx_valid = false;
#if ESP8266_ENABLE_EVENT_QUEUE
    if (changed) {
        const esp8266_event_t event = {
            .data.connection = {connection->handle, ESP8266_CONNECTION_CLOSED},
            .timestamp_ms = now,
            .session_id = handle->session_id,
            .type = ESP8266_EVENT_CONNECTION_CLOSED
        };
        esp8266_event_enqueue(handle, &event);
    }
#else
    (void)changed;
    (void)handle;
    (void)now;
#endif
}

/* Allocate CONNECT only inside an exclusive qualified server ownership window. */
static esp8266_status_t esp8266_urc_link(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
)
{
    if (!esp8266_urc_network_enabled(handle)) {
        return ESP8266_OK;
    }
    if (!response->link_id_valid ||
        response->link_id >= handle->profile->limits.max_connections ||
        (handle->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE &&
         (handle->network.mode != ESP8266_CONNECTION_MODE_SINGLE || response->link_id))) {
        return esp8266_urc_table_unknown(handle);
    }
#if ESP8266_ENABLE_TCP_SERVER
    if (response->kind == ESP8266_RESPONSE_CONNECT && handle->network.server.inbound_owned) {
        if (esp8266_server_accept(handle, response->link_id) != ESP8266_OK) {
            return esp8266_urc_table_unknown(handle);
        }
#if ESP8266_ENABLE_EVENT_QUEUE
        const esp8266_connection_t *accepted =
            &handle->config.network.connections.data[response->link_id];
        const esp8266_event_t event = {
            .data.connection = {accepted->handle, ESP8266_CONNECTION_OPEN},
            .timestamp_ms = now, .session_id = handle->session_id,
            .type = ESP8266_EVENT_CONNECTION_OPENED
        };
        esp8266_event_enqueue(handle, &event);
#endif
        return ESP8266_OK;
    }
#endif
    esp8266_connection_t *c = esp8266_urc_find_link(handle, response->link_id);
    if (response->kind == ESP8266_RESPONSE_CONNECT || !c ||
        c->state == ESP8266_CONNECTION_UNKNOWN ||
        (unsigned int)c->state > (unsigned int)ESP8266_CONNECTION_FAULT) {
        return esp8266_urc_table_unknown(handle);
    }
    esp8266_urc_close(handle, c, now);
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    if (esp8266_urc_send_active(handle) &&
        handle->transaction.target.link_id == response->link_id) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#endif
    return ESP8266_OK;
}
#endif

/* Record only the station observation; do not infer operating mode or IP metadata. */
static esp8266_status_t esp8266_urc_wifi(
    esp8266_handle_t *handle,
    esp8266_response_kind_t kind,
    esp8266_time_t now
)
{
    (void)handle;
    (void)now;
    if (kind == ESP8266_RESPONSE_WIFI_GOT_IPV6_LL ||
        kind == ESP8266_RESPONSE_WIFI_GOT_IPV6_GL) {
        return ESP8266_OK;
    }
    bool invalidate = kind == ESP8266_RESPONSE_WIFI_DISCONNECT;
#if ESP8266_ENABLE_WIFI_STA
    if (handle->config.features & ESP8266_FEATURE_WIFI_STA) {
        const esp8266_wifi_state_t previous = handle->wifi.station;
        const esp8266_wifi_state_t next = kind == ESP8266_RESPONSE_WIFI_DISCONNECT ?
            ESP8266_WIFI_STATE_DISCONNECTED : kind == ESP8266_RESPONSE_WIFI_GOT_IP ?
            ESP8266_WIFI_STATE_GOT_IP : ESP8266_WIFI_STATE_CONNECTED;
        invalidate = invalidate || (previous == ESP8266_WIFI_STATE_GOT_IP &&
            next == ESP8266_WIFI_STATE_CONNECTED);
        handle->wifi.station = next;
        if (handle->wifi.mode == ESP8266_WIFI_MODE_DISABLED ||
            handle->wifi.mode == ESP8266_WIFI_MODE_SOFTAP) {
            handle->wifi.mode = ESP8266_WIFI_MODE_UNKNOWN;
            invalidate = true;
        }
#if ESP8266_ENABLE_EVENT_QUEUE
        if (previous != next) {
            const esp8266_event_t event = {
                .data.wifi = {next}, .timestamp_ms = now, .session_id = handle->session_id,
                .type = kind == ESP8266_RESPONSE_WIFI_DISCONNECT ? ESP8266_EVENT_WIFI_DISCONNECTED :
                    kind == ESP8266_RESPONSE_WIFI_GOT_IP ? ESP8266_EVENT_WIFI_GOT_IP :
                    ESP8266_EVENT_WIFI_CONNECTED
            };
            esp8266_event_enqueue(handle, &event);
        }
#endif
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if (invalidate && esp8266_urc_network_enabled(handle)) {
        return esp8266_urc_table_unknown(handle);
    }
#else
    (void)invalidate;
#endif
    return ESP8266_OK;
}

/* Unexpected readiness/restart is not a successful recovery or new session. */
static esp8266_status_t esp8266_urc_restart(
    esp8266_handle_t *handle,
    esp8266_response_kind_t kind,
    esp8266_time_t now
)
{
    const esp8266_state_t previous = handle->state;
    esp8266_terminal_invalidate(handle, now);
#if ESP8266_ENABLE_WIFI
    handle->wifi = (esp8266_wifi_context_t){0};
#endif
#if ESP8266_ENABLE_NETWORK
    handle->network = (esp8266_network_context_t){0};
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    if (kind == ESP8266_RESPONSE_READY) {
        const esp8266_event_t event = {
            .timestamp_ms = now, .session_id = handle->session_id,
            .type = ESP8266_EVENT_MODULE_READY
        };
        esp8266_event_enqueue(handle, &event);
    }
#else
    (void)kind;
#endif
    esp8266_state_notify(handle, previous, now);
    return ESP8266_ERROR_SYNC_LOST;
}

esp8266_status_t esp8266_urc_dispatch(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
)
{
    const esp8266_status_t status = esp8266_urc_check(handle, response);
    if (status != ESP8266_OK) {
        return status;
    }
    switch (response->kind) {
    case ESP8266_RESPONSE_READY:
    case ESP8266_RESPONSE_RESTART:
        return esp8266_urc_restart(handle, response->kind, now);
    case ESP8266_RESPONSE_WIFI_CONNECTED:
    case ESP8266_RESPONSE_WIFI_DISCONNECT:
    case ESP8266_RESPONSE_WIFI_GOT_IP:
    case ESP8266_RESPONSE_WIFI_GOT_IPV6_LL:
    case ESP8266_RESPONSE_WIFI_GOT_IPV6_GL:
        return esp8266_urc_wifi(handle, response->kind, now);
    case ESP8266_RESPONSE_CONNECT:
    case ESP8266_RESPONSE_CLOSED:
#if ESP8266_ENABLE_NETWORK
        return esp8266_urc_link(handle, response, now);
#else
        return ESP8266_OK;
#endif
#if ESP8266_ENABLE_WIFI_AP
    case ESP8266_RESPONSE_AP_STATION:
        /* Peer association/DHCP is not a local STA or socket transition. */
        return ESP8266_OK;
#endif
#if ESP8266_ENABLE_TCP_SERVER
    case ESP8266_RESPONSE_SERVER_FULL: {
        const esp8266_server_state_t *s = &handle->network.server;
        /* The report does not name a link and cannot prove a socket census. */
        return s->inbound_owned && s->session_id == handle->session_id &&
            handle->network.table_valid &&
            (s->listener == ESP8266_LISTENER_POSSIBLE || s->listener == ESP8266_LISTENER_ACTIVE) ?
            ESP8266_OK : ESP8266_ERROR_PROTOCOL;
    }
#endif
    case ESP8266_RESPONSE_MALFORMED:
        return ESP8266_ERROR_PROTOCOL;
    default:
        return ESP8266_ERROR_NO_DATA;
    }
}

/* =========================================================================
 * Internal T05: esp8266_transaction_publish
 * ========================================================================= */

#if ESP8266_ENABLE_NETWORK
/* Promote only a profile-authorized capability that this command demonstrated. */
static void esp8266_net_cap(esp8266_handle_t *h, uint32_t cap)
{
    if ((h->profile->capabilities.known & h->profile->capabilities.supported & cap) == cap) {
        h->firmware_caps.known |= cap;
        h->firmware_caps.supported |= cap;
    }
}

#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
static bool esp8266_pull_terminal_valid(const esp8266_handle_t *h, bool succeeded);
static void esp8266_pull_publish(esp8266_handle_t *h);
#endif

static void esp8266_net_publish(esp8266_handle_t *h, const esp8266_transaction_context_t *t)
{
    if (t->network_conflict) {
        h->network.table_valid = false;
        return;
    }
    switch (t->network_observation) {
    case ESP8266_NET_OBS_MUX: {
        if (!t->network_seen) {
            return;
        }
        const esp8266_connection_mode_t mode = t->network_value ?
            ESP8266_CONNECTION_MODE_MULTIPLE : ESP8266_CONNECTION_MODE_SINGLE;
        if (h->network.mode != ESP8266_CONNECTION_MODE_UNKNOWN && h->network.mode != mode) {
            h->network.table_valid = false;
        }
        h->network.mode = mode;
        if (t->network_value) {
            esp8266_net_cap(h, ESP8266_FW_MULTI_CONNECTION);
        }
        break;
    }
    case ESP8266_NET_OBS_RX_MODE: {
        if (!t->network_seen) {
            return;
        }
        const esp8266_rx_mode_t mode = t->network_value ?
            ESP8266_RX_MODE_PASSIVE : ESP8266_RX_MODE_ACTIVE;
        if (h->network.rx_mode != ESP8266_RX_MODE_UNKNOWN && h->network.rx_mode != mode) {
            h->network.table_valid = false;
        }
        h->network.rx_mode = mode;
        esp8266_net_cap(h, t->network_value ? ESP8266_FW_PASSIVE_RX_TCP : ESP8266_FW_ACTIVE_RX);
        break;
    }
    case ESP8266_NET_OBS_CENSUS:
        if (esp8266_net_pristine(h)) {
            h->network.table_valid = true;
        }
        break;
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP
    case ESP8266_NET_OBS_CONNECT: {
        esp8266_connection_t *c = &h->config.network.connections.data[t->network_slot];
        const esp8266_generation_t generation = c->handle.generation + 1u;
        const esp8266_rx_config_t rx = c->rx;
        const esp8266_transport_t transport = (esp8266_transport_t)t->network_value;
        const bool udp = transport == ESP8266_TRANSPORT_UDP;
        *c = (esp8266_connection_t){
            .handle = {h->session_id, generation, (esp8266_link_id_t)t->network_slot},
            .rx = rx, .state = ESP8266_CONNECTION_OPEN,
            .transport = transport, .role = udp ? ESP8266_ROLE_DATAGRAM : ESP8266_ROLE_CLIENT
        };
        /* UDP_DATAGRAM was explicitly authorized by the exact matched profile at admission. */
        esp8266_net_cap(h, udp ? ESP8266_FW_UDP | ESP8266_FW_UDP_DATAGRAM : ESP8266_FW_TCP_CLIENT);
        h->terminal.result.connection = c->handle;
        h->terminal.result.connection_valid = true;
#if ESP8266_ENABLE_EVENT_QUEUE
        const esp8266_event_t event = {
            .data.connection = {c->handle, ESP8266_CONNECTION_OPEN},
            .timestamp_ms = h->terminal.result.timestamp_ms,
            .session_id = h->session_id, .type = ESP8266_EVENT_CONNECTION_OPENED
        };
        esp8266_event_enqueue(h, &event);
#endif
        break;
    }
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    case ESP8266_NET_OBS_CLOSE:
        esp8266_urc_close(h, &h->config.network.connections.data[t->network_slot],
                          h->terminal.result.timestamp_ms);
        break;
#endif
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    case ESP8266_NET_OBS_PULL:
        esp8266_pull_publish(h);
        break;
#endif
    case ESP8266_NET_OBS_MUX_SET:
        h->network.mode = t->network_value ? ESP8266_CONNECTION_MODE_MULTIPLE :
            ESP8266_CONNECTION_MODE_SINGLE;
        if (t->network_value) {
            esp8266_net_cap(h, ESP8266_FW_MULTI_CONNECTION);
        }
        break;
    case ESP8266_NET_OBS_RX_SET:
        h->network.rx_mode = t->network_value ? ESP8266_RX_MODE_PASSIVE : ESP8266_RX_MODE_ACTIVE;
        esp8266_net_cap(h, t->network_value ? ESP8266_FW_PASSIVE_RX_TCP : ESP8266_FW_ACTIVE_RX);
        break;
    case ESP8266_NET_OBS_DINFO:
    case ESP8266_NET_OBS_DINFO_ON:
        h->network.remote_info_known = true;
        h->network.remote_info = t->network_observation == ESP8266_NET_OBS_DINFO_ON;
        break;
    default:
        break;
    }
}
#endif

#if ESP8266_ENABLE_WIFI
/* Terminal success is the only authority for mode and volatile policy. */
static void esp8266_wifi_publish(esp8266_handle_t *h, const esp8266_transaction_context_t *t,
                                 esp8266_outcome_t outcome)
{
    if (outcome == ESP8266_OUTCOME_NOT_EXECUTED) {
        return;
    }
    if (t->wifi_observation == ESP8266_WIFI_OBS_VOLATILE) {
        h->wifi.volatile_config = outcome == ESP8266_OUTCOME_SUCCEEDED;
        if (h->wifi.volatile_config) {
            h->firmware_caps.known |= ESP8266_FW_PERSISTENCE;
            h->firmware_caps.supported |= ESP8266_FW_PERSISTENCE;
        }
    } else if (t->wifi_observation == ESP8266_WIFI_OBS_MODE) {
#if ESP8266_ENABLE_WIFI_SCAN
        h->wifi.scan_prepared = false;
#endif
#if ESP8266_ENABLE_WIFI_STA
        h->wifi.ip_mode = ESP8266_IP_MODE_UNKNOWN;
#endif
        if (outcome != ESP8266_OUTCOME_SUCCEEDED) {
            h->wifi.mode = ESP8266_WIFI_MODE_UNKNOWN;
            h->wifi.station = ESP8266_WIFI_STATE_UNKNOWN;
            h->wifi.ap = ESP8266_AP_STATE_UNKNOWN;
        } else {
            const esp8266_wifi_mode_t mode = t->wifi_mode;
            h->wifi.mode = mode;
            const bool sta = mode == ESP8266_WIFI_MODE_STATION || mode == ESP8266_WIFI_MODE_STA_AP;
            const bool ap = mode == ESP8266_WIFI_MODE_SOFTAP || mode == ESP8266_WIFI_MODE_STA_AP;
            h->wifi.station = sta ? ESP8266_WIFI_STATE_UNKNOWN : ESP8266_WIFI_STATE_DISABLED;
            h->wifi.ap = ap ? ESP8266_AP_STATE_UNKNOWN : ESP8266_AP_STATE_DISABLED;
            uint32_t cap = sta ? ESP8266_FW_WIFI_STA : 0u;
            if (ap) {
                cap |= ESP8266_FW_WIFI_AP;
            }
            if (sta && ap) {
                cap |= ESP8266_FW_WIFI_STA_AP;
            }
            h->firmware_caps.known |= cap;
            h->firmware_caps.supported |= cap;
        }
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
    if (t->wifi_observation == ESP8266_WIFI_OBS_JOIN ||
        t->wifi_observation == ESP8266_WIFI_OBS_LEAVE) {
        h->wifi.station = outcome != ESP8266_OUTCOME_SUCCEEDED ? ESP8266_WIFI_STATE_UNKNOWN :
            t->wifi_observation == ESP8266_WIFI_OBS_JOIN ? ESP8266_WIFI_STATE_GOT_IP :
            ESP8266_WIFI_STATE_DISCONNECTED;
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
#if ESP8266_ENABLE_WIFI_STA
    if (t->wifi_observation == ESP8266_WIFI_OBS_DHCP ||
        t->wifi_observation == ESP8266_WIFI_OBS_STATIC_IP) {
        h->wifi.ip_mode = outcome != ESP8266_OUTCOME_SUCCEEDED ? ESP8266_IP_MODE_UNKNOWN :
            t->wifi_observation == ESP8266_WIFI_OBS_DHCP ? ESP8266_IP_MODE_DHCP :
            ESP8266_IP_MODE_STATIC;
        /* A set-command ACK does not prove a usable IPv4 address or lease. */
        h->wifi.station = ESP8266_WIFI_STATE_UNKNOWN;
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
#endif
#if ESP8266_ENABLE_WIFI_AP
    if (t->wifi_observation == ESP8266_WIFI_OBS_MODE ||
        t->wifi_observation == ESP8266_WIFI_OBS_AP) {
        h->wifi.ap_ipv4_known = false;
        h->wifi.ap_dhcp_known = false;
        h->wifi.ap_lease_known = false;
    }
    if (t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_ON ||
        t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_OFF) {
        h->wifi.ap_dhcp_known = outcome == ESP8266_OUTCOME_SUCCEEDED;
        h->wifi.ap_dhcp_enabled = h->wifi.ap_dhcp_known &&
            t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_ON;
        h->wifi.ap_ipv4_known = false;
        h->wifi.ap_lease_known = false;
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    else if (t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_QUERY &&
               outcome == ESP8266_OUTCOME_SUCCEEDED) {
        const bool enabled = ((t->dhcp_candidate - 1u) & 2u) != 0u;
        if (!h->wifi.ap_dhcp_known || h->wifi.ap_dhcp_enabled != enabled) {
            h->wifi.ap_ipv4_known = false;
            h->wifi.ap_lease_known = false;
        }
        h->wifi.ap_dhcp_known = true;
        h->wifi.ap_dhcp_enabled = enabled;
    }
#endif
    else if (t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4) {
        h->wifi.ap_ipv4_known = outcome == ESP8266_OUTCOME_SUCCEEDED;
        h->wifi.ap_lease_known = false;
        if (h->wifi.ap_ipv4_known) {
            h->wifi.ap_ipv4 = t->ipv4_candidate;
        }
    }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    else if (t->wifi_observation == ESP8266_WIFI_OBS_AP_POOL_QUERY) {
        h->wifi.ap_lease_known = outcome == ESP8266_OUTCOME_SUCCEEDED;
    }
#endif
    else if (t->wifi_observation == ESP8266_WIFI_OBS_AP_LEASE) {
        h->wifi.ap_lease_known = outcome == ESP8266_OUTCOME_SUCCEEDED;
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
    if (t->wifi_observation == ESP8266_WIFI_OBS_AP) {
        h->wifi.ap = outcome == ESP8266_OUTCOME_SUCCEEDED ?
            ESP8266_AP_STATE_ACTIVE : ESP8266_AP_STATE_UNKNOWN;
        /* Channel/radio reconfiguration may affect the concurrent station. */
        if (h->wifi.mode == ESP8266_WIFI_MODE_STA_AP) {
            h->wifi.station = ESP8266_WIFI_STATE_UNKNOWN;
        }
#if ESP8266_ENABLE_NETWORK
        h->network.table_valid = false;
#endif
    }
#endif
#if ESP8266_ENABLE_WIFI_SCAN
    if (t->wifi_observation == ESP8266_WIFI_OBS_SCAN_PREPARE) {
        h->wifi.scan_prepared = outcome == ESP8266_OUTCOME_SUCCEEDED;
    } else if (t->wifi_observation == ESP8266_WIFI_OBS_SCAN &&
               outcome == ESP8266_OUTCOME_SUCCEEDED) {
        h->firmware_caps.known |= ESP8266_FW_WIFI_SCAN;
        h->firmware_caps.supported |= ESP8266_FW_WIFI_SCAN;
    }
#endif
#if ESP8266_ENABLE_WIFI_STA && ESP8266_ENABLE_DNS
    if (outcome == ESP8266_OUTCOME_SUCCEEDED &&
        (t->wifi_observation == ESP8266_WIFI_OBS_DNS_SET ||
         t->wifi_observation == ESP8266_WIFI_OBS_DNS_QUERY)) {
        h->firmware_caps.known |= ESP8266_FW_DNS;
        h->firmware_caps.supported |= ESP8266_FW_DNS;
    }
#endif
    if (outcome == ESP8266_OUTCOME_UNKNOWN) {
        h->wifi.volatile_config = false;
    }
}
#endif

esp8266_status_t esp8266_transaction_publish(
    esp8266_handle_t *handle,
    const esp8266_transaction_decision_t *decision,
    esp8266_time_t now
)
{
    if (!handle || !decision) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    const esp8266_transaction_context_t *t = &handle->transaction;
    if (!handle->port || handle->terminal.state != ESP8266_MAILBOX_RESERVED ||
        !t->id || !t->session_id || t->state < ESP8266_TRANSACTION_COMMAND_TX ||
        t->state > ESP8266_TRANSACTION_CANCELING ||
        t->response_length > t->command.response.capacity ||
        !esp8266_terminal_decision_valid(handle, decision, now)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    if (t->network_observation == ESP8266_NET_OBS_PULL &&
        (decision->outcome == ESP8266_OUTCOME_SUCCEEDED || decision->outcome == ESP8266_OUTCOME_FAILED) &&
        !esp8266_pull_terminal_valid(handle, decision->outcome == ESP8266_OUTCOME_SUCCEEDED)) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
    bool private_child = false;
#if ESP8266_ENABLE_TCP_SERVER
    private_child = t->server_child;
#endif
    const uint32_t duration = (uint32_t)(now - t->started_ms);
    const bool confirmed = decision->outcome == ESP8266_OUTCOME_SUCCEEDED &&
        esp8266_terminal_send_complete(t);
    const esp8266_state_t previous = handle->state;
    handle->terminal.result = (esp8266_transaction_result_t){
        .transaction_id = t->id, .session_id = t->session_id, .timestamp_ms = now,
        .status = decision->status, .outcome = decision->outcome, .phase = t->state,
        .bytes_accepted = t->payload_offset, .response_length = t->response_length,
        .bytes_confirmed = confirmed ? t->payload_offset : 0u,
        .bytes_confirmed_valid = confirmed,
        .firmware_error_code = decision->status == ESP8266_ERROR_FIRMWARE ?
            t->firmware_error_code : 0u,
        .firmware_error_valid = decision->status == ESP8266_ERROR_FIRMWARE &&
            decision->outcome == ESP8266_OUTCOME_FAILED && t->firmware_error_code != 0u
    };
#if ESP8266_ENABLE_WIFI_SCAN || ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    handle->terminal.result.response_truncated = t->scan_truncated;
#endif
#if ESP8266_ENABLE_NETWORK
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED && t->network_observation) {
        esp8266_net_publish(handle, t);
    }
#endif
#if ESP8266_ENABLE_WIFI
    if (t->wifi_observation) {
        esp8266_wifi_publish(handle, t, decision->outcome);
    }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED &&
        t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_QUERY) {
        handle->terminal.result.dhcp_state = (uint8_t)(t->dhcp_candidate - 1u);
        handle->terminal.result.dhcp_state_valid = true;
    } else if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED &&
        t->wifi_observation == ESP8266_WIFI_OBS_AP_POOL_QUERY) {
        handle->terminal.result.dhcp_pool = t->dhcp_pool_candidate;
        handle->terminal.result.dhcp_pool_valid = true;
    }
#endif
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED) {
        if (t->wifi_observation == ESP8266_WIFI_OBS_STA_IPV4 ||
            t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4) {
            handle->terminal.result.interface_ipv4 = t->ipv4_candidate;
            handle->terminal.result.interface_mode = t->wifi_mode;
            handle->terminal.result.interface_ipv4_valid = true;
        } else if (t->wifi_observation == ESP8266_WIFI_OBS_STA_MAC ||
                   t->wifi_observation == ESP8266_WIFI_OBS_AP_MAC) {
            handle->terminal.result.interface_mac = t->mac_candidate;
            handle->terminal.result.interface_mode = t->wifi_mode;
            handle->terminal.result.interface_mac_valid = true;
        }
    }

#if ESP8266_ENABLE_WIFI_STA
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED &&
        t->wifi_observation == ESP8266_WIFI_OBS_HOSTNAME_QUERY) {
        handle->terminal.result.hostname = t->hostname_candidate;
        handle->terminal.result.hostname_valid = true;
    }
#if ESP8266_ENABLE_DNS
    if (decision->outcome == ESP8266_OUTCOME_SUCCEEDED &&
        t->wifi_observation == ESP8266_WIFI_OBS_DNS_QUERY) {
        handle->terminal.result.dns = t->dns_candidate;
        handle->terminal.result.dns_valid = true;
    }
#endif
#endif
    if (t->wifi_observation == ESP8266_WIFI_OBS_JOIN ||
        t->wifi_observation == ESP8266_WIFI_OBS_AP) {
        const esp8266_workspace_t *w = &handle->config.workspace;
        /* Port write_tx copy-accepts; it must not retain this source pointer. */
        esp8266_wifi_erase(w->command.data, w->command.capacity);
        esp8266_wifi_erase(w->line.data, w->line.capacity);
        /* Preserve unread bytes on a live session; erase discarded/consumed storage. */
        if (decision->outcome == ESP8266_OUTCOME_UNKNOWN ||
            handle->parser.chunk_offset > handle->parser.chunk_length ||
            handle->parser.chunk_length > w->rx_chunk.capacity) {
            esp8266_wifi_erase(w->rx_chunk.data, w->rx_chunk.capacity);
        } else {
            esp8266_wifi_erase(w->rx_chunk.data, handle->parser.chunk_offset);
            esp8266_wifi_erase(w->rx_chunk.data + handle->parser.chunk_length,
                w->rx_chunk.capacity - handle->parser.chunk_length);
        }
    }
#endif
#endif
#if ESP8266_ENABLE_TCP_SERVER
    if (private_child) {
        esp8266_server_state_t *s = &handle->network.server;
        if (s->executor_active && s->active_id == t->id &&
            s->session_id == t->session_id &&
            handle->server_result.first_child_id == t->id &&
            decision->outcome == ESP8266_OUTCOME_NOT_EXECUTED) {
            esp8266_server_result_publish(handle, decision->status, ESP8266_OUTCOME_NOT_EXECUTED);
        }
        if (s->executor_active && s->phase == ESP8266_SERVER_STOP &&
            s->active_id == t->id && s->session_id == t->session_id &&
            decision->outcome == ESP8266_OUTCOME_NOT_EXECUTED) {
            s->active_id = 0u;
            s->phase = ESP8266_SERVER_LISTENING;
            s->executor_status = decision->status;
            s->executor_active = false;
        } else if (s->executor_active && esp8266_server_finish(s, &handle->terminal.result) == ESP8266_OK) {
            if (s->phase == ESP8266_SERVER_LISTENING || s->phase == ESP8266_SERVER_STOPPED) {
                s->executor_status = ESP8266_OK;
                s->executor_active = false;
                esp8266_server_result_publish(handle, ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED);
            } else if (s->phase == ESP8266_SERVER_BLOCKED || s->phase == ESP8266_SERVER_UNKNOWN) {
                esp8266_server_abort_setup(handle, decision->status == ESP8266_OK ?
                    ESP8266_ERROR_PROTOCOL : decision->status);
            }
        } else if (s->executor_active) {
            esp8266_server_abort_setup(handle, ESP8266_ERROR_PROTOCOL);
        }
    }
#endif
    if (decision->outcome == ESP8266_OUTCOME_UNKNOWN ||
        decision->status == ESP8266_ERROR_SEND_FAILED) {
        esp8266_terminal_invalidate(handle, now);
    }
    handle->transaction = (esp8266_transaction_context_t){
        .state = ESP8266_TRANSACTION_TERMINAL
    };
    handle->terminal.state = ESP8266_MAILBOX_PENDING;
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (previous == ESP8266_STATE_READY && handle->state == ESP8266_STATE_UNSYNCHRONIZED) {
        esp8266_auto_schedule(handle, now);
    }
#endif
    esp8266_terminal_notify(handle, duration, private_child);
    if (private_child) {
        handle->transaction = (esp8266_transaction_context_t){0};
        handle->terminal = (esp8266_terminal_mailbox_t){0};
    }
    if (previous != handle->state) {
        esp8266_state_notify(handle, previous, now);
    }
    return ESP8266_OK;
}

/* =========================================================================
 * Internal T07: deferred cancellation and timeout resolution
 * ========================================================================= */

/* Resolve only an owned stop request or expired deadline, never a response. */
esp8266_status_t esp8266_transaction_stop_step(
    esp8266_handle_t *handle,
    esp8266_time_t now
)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    const esp8266_transaction_context_t *t = &handle->transaction;
    if (!handle->port || handle->terminal.state != ESP8266_MAILBOX_RESERVED ||
        !t->id || !t->session_id || t->state < ESP8266_TRANSACTION_COMMAND_TX ||
        t->state > ESP8266_TRANSACTION_CANCELING || !t->phase_deadline_valid ||
        !t->overall_deadline_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const bool expired = esp8266_terminal_expired(t, now);
    if (!expired && !t->cancel_requested && t->state != ESP8266_TRANSACTION_CANCELING) {
        return ESP8266_PENDING;
    }
    const esp8266_transaction_decision_t decision = {
        .status = expired ? ESP8266_ERROR_TIMEOUT : ESP8266_ERROR_CANCELED,
        .outcome = esp8266_terminal_unexposed(handle) ?
            ESP8266_OUTCOME_NOT_EXECUTED : ESP8266_OUTCOME_UNKNOWN
    };
    const esp8266_status_t status = esp8266_transaction_publish(handle, &decision, now);
    if (status == ESP8266_OK && decision.outcome == ESP8266_OUTCOME_UNKNOWN) {
        handle->parser.chunk_offset = 0u;
        handle->parser.chunk_length = 0u;
    }
    return status;
}

/* Reject an unclaimed line at a clean token boundary without altering any result. */
esp8266_status_t esp8266_transaction_unclaimed_line(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
)
{
    const esp8266_status_t status = esp8266_urc_check(handle, response);
    if (status != ESP8266_OK) {
        return status;
    }
    if (!((handle->terminal.state == ESP8266_MAILBOX_EMPTY &&
           handle->transaction.state == ESP8266_TRANSACTION_IDLE) ||
          (handle->terminal.state == ESP8266_MAILBOX_PENDING &&
           handle->transaction.state == ESP8266_TRANSACTION_TERMINAL))) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (response->kind == ESP8266_RESPONSE_READY || response->kind == ESP8266_RESPONSE_RESTART ||
        response->kind == ESP8266_RESPONSE_AP_STATION ||
        response->kind == ESP8266_RESPONSE_SERVER_FULL ||
        (response->kind >= ESP8266_RESPONSE_WIFI_CONNECTED &&
         response->kind <= ESP8266_RESPONSE_CLOSED)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_state_t previous = handle->state;
    esp8266_terminal_invalidate(handle, now);
    handle->parser.chunk_offset = 0u;
    handle->parser.chunk_length = 0u;
    esp8266_state_notify(handle, previous, now);
    return ESP8266_ERROR_PROTOCOL;
}

/* =========================================================================
 * API 07: esp8266_cancel (continued)
 * ========================================================================= */

esp8266_status_t esp8266_cancel(
    esp8266_handle_t *handle,
    esp8266_transaction_id_t transaction_id
)
{
    const esp8266_status_t status = esp8266_cancel_validate(handle, transaction_id);
    if (status != ESP8266_OK) {
        return status;
    }
#if ESP8266_ENABLE_TCP_SERVER
    if (handle->transaction.server_child) {
        return ESP8266_ERROR_BUSY;
    }
#endif
    if (handle->transaction.cancel_requested ||
        handle->transaction.state == ESP8266_TRANSACTION_CANCELING) {
        return ESP8266_PENDING;
    }
    if (esp8266_terminal_unexposed(handle)) {
        const esp8266_transaction_decision_t decision = {
            ESP8266_ERROR_CANCELED, ESP8266_OUTCOME_NOT_EXECUTED
        };
        const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
        const esp8266_status_t published = esp8266_transaction_publish(handle, &decision, now);
        if (published != ESP8266_OK) {
            return published;
        }
    } else {
        handle->transaction.cancel_requested = true;
    }
    return ESP8266_PENDING;
}

/* =========================================================================
 * API 08: esp8266_take_result
 * ========================================================================= */

esp8266_status_t esp8266_take_result(
    esp8266_handle_t *handle,
    esp8266_transaction_result_t *result
)
{
    if (!handle || !result) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (result == &handle->terminal.result) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->terminal.state == ESP8266_MAILBOX_EMPTY ||
        handle->terminal.state == ESP8266_MAILBOX_RESERVED) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (handle->terminal.state != ESP8266_MAILBOX_PENDING ||
        handle->transaction.state != ESP8266_TRANSACTION_TERMINAL) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    *result = handle->terminal.result;
    handle->transaction = (esp8266_transaction_context_t){0};
    handle->terminal = (esp8266_terminal_mailbox_t){0};

    return ESP8266_OK;
}

/* =========================================================================
 * API 09: esp8266_take_event
 * ========================================================================= */

#if ESP8266_ENABLE_EVENT_QUEUE
/* Validate ring geometry without overflowing a size_t sum or reading storage. */
static bool esp8266_event_queue_valid(const esp8266_handle_t *handle)
{
    const esp8266_event_storage_t *storage = &handle->config.event_storage;
    const esp8266_event_queue_context_t *queue = &handle->event_queue;
    const size_t capacity = storage->capacity;

    if (!storage->data || !capacity ||
        !esp8266_storage_valid(storage->data, capacity, sizeof(*storage->data)) ||
        queue->head >= capacity || queue->tail >= capacity || queue->count > capacity) {
        return false;
    }

    const size_t remaining = capacity - queue->tail;
    const size_t expected_head = queue->count >= remaining ?
        queue->count - remaining : queue->tail + queue->count;

    return queue->head == expected_head;
}

esp8266_status_t esp8266_take_event(
    esp8266_handle_t *handle,
    esp8266_event_t *event
)
{
    if (!handle || !event) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!(handle->config.features & ESP8266_FEATURE_EVENT_QUEUE)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!esp8266_event_queue_valid(handle)) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    esp8266_event_queue_context_t *queue = &handle->event_queue;
    const esp8266_event_storage_t *storage = &handle->config.event_storage;
    if (!queue->count) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (event == &storage->data[queue->tail]) {
        return ESP8266_ERROR_INVALID_ARG;
    }

    *event = storage->data[queue->tail];
    ++queue->tail;
    if (queue->tail == storage->capacity) {
        queue->tail = 0u;
    }
    --queue->count;

    return ESP8266_OK;
}
#endif

/* =========================================================================
 * API 10: esp8266_get_snapshot
 * ========================================================================= */

/* Select the earlier armed deadline under the unsigned half-range contract. */
static void esp8266_snapshot_deadline(
    const esp8266_transaction_context_t *transaction,
    esp8266_transaction_snapshot_t *snapshot
)
{
    snapshot->deadline_valid = transaction->phase_deadline_valid ||
        transaction->overall_deadline_valid;
    if (!snapshot->deadline_valid) {
        return;
    }

    if (!transaction->phase_deadline_valid ||
        (transaction->overall_deadline_valid &&
         (uint32_t)(transaction->phase_deadline_ms - transaction->overall_deadline_ms) <=
             ESP8266_INTERVAL_MAX)) {
        snapshot->deadline_ms = transaction->overall_deadline_ms;
    } else {
        snapshot->deadline_ms = transaction->phase_deadline_ms;
    }
}

/* A retained terminal result outlives the cleared active transaction context. */
static void esp8266_snapshot_transaction(
    const esp8266_handle_t *handle,
    esp8266_transaction_snapshot_t *snapshot
)
{
    const esp8266_transaction_context_t *transaction = &handle->transaction;
    snapshot->state = transaction->state;
    snapshot->active = handle->terminal.state == ESP8266_MAILBOX_RESERVED;
    snapshot->result_pending = handle->terminal.state == ESP8266_MAILBOX_PENDING;

    if (snapshot->result_pending) {
        snapshot->transaction_id = handle->terminal.result.transaction_id;
        snapshot->payload_bytes_accepted = handle->terminal.result.bytes_accepted;
    } else if (snapshot->active) {
        snapshot->transaction_id = transaction->id;
        snapshot->command_bytes_accepted = transaction->command_offset;
        snapshot->payload_bytes_accepted = transaction->payload_offset;
        snapshot->started_ms = transaction->started_ms;
        esp8266_snapshot_deadline(transaction, snapshot);
    }
}

#if ESP8266_ENABLE_NETWORK
/* Count assigned current-session records without treating storage capacity as link count. */
static void esp8266_snapshot_connections(
    const esp8266_handle_t *handle,
    esp8266_network_snapshot_t *snapshot
)
{
    const esp8266_connection_storage_t *storage = &handle->config.network.connections;
    if (!handle->session_id) {
        return;
    }
    for (size_t i = 0u; i < storage->capacity; ++i) {
        const esp8266_connection_t *connection = &storage->data[i];
        if (connection->handle.session_id != handle->session_id ||
            !connection->handle.generation) {
            continue;
        }
        ++snapshot->tracked_connections;
        if (snapshot->connection_table_valid && connection->state == ESP8266_CONNECTION_OPEN) {
            ++snapshot->open_connections;
        }
    }
}
#endif

#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
/* Expose observed modes separately from the requested configuration. */
static void esp8266_snapshot_network(
    const esp8266_handle_t *handle,
    esp8266_network_snapshot_t *snapshot
)
{
    const bool trusted = handle->synchronized && handle->session_id != 0u &&
        handle->state == ESP8266_STATE_READY;
    bool enabled = false;
    bool known = true;
#if ESP8266_ENABLE_WIFI
    if (handle->config.features & ESP8266_FEATURE_WIFI) {
        enabled = true;
        snapshot->wifi_mode = handle->wifi.mode;
        snapshot->station_state = handle->wifi.station;
        snapshot->ap_state = handle->wifi.ap;
        known = handle->wifi.mode != ESP8266_WIFI_MODE_UNKNOWN;
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if (handle->config.features &
        (ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS)) {
        enabled = true;
        snapshot->connection_mode = handle->network.mode;
        snapshot->rx_mode = handle->network.rx_mode;
        known = known && handle->network.mode != ESP8266_CONNECTION_MODE_UNKNOWN &&
            handle->network.rx_mode != ESP8266_RX_MODE_UNKNOWN;
        snapshot->connection_table_valid = trusted && handle->network.table_valid;
        esp8266_snapshot_connections(handle, snapshot);
    }
#endif
    snapshot->configuration_valid = trusted && enabled && known;
}
#endif

esp8266_status_t esp8266_get_snapshot(
    const esp8266_handle_t *handle,
    esp8266_snapshot_t *snapshot
)
{
    if (!handle || !snapshot) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
#if ESP8266_ENABLE_NETWORK
    const esp8266_connection_storage_t *storage = &handle->config.network.connections;
    if ((handle->config.features &
         (ESP8266_FEATURE_TCP | ESP8266_FEATURE_UDP | ESP8266_FEATURE_TLS)) &&
        (!storage->capacity ||
         !esp8266_storage_valid(storage->data, storage->capacity, sizeof(*storage->data)))) {
        return ESP8266_ERROR_INVALID_STATE;
    }
#endif
    *snapshot = (esp8266_snapshot_t){
        .capabilities = {
            .hardware = handle->port->capabilities,
            .software_compiled = ESP8266_SW_COMPILED,
            .software_enabled = handle->config.features,
            .firmware = handle->firmware_caps
        },
        .fault = handle->fault,
        .timestamp_ms = handle->last_process_ms,
        .session_id = handle->session_id,
        .dropped_events = handle->dropped_events,
        .state = handle->state,
        .last_error = handle->last_error,
        .synchronized = handle->synchronized,
        .event_loss = handle->event_loss
    };
    esp8266_snapshot_transaction(handle, &snapshot->transaction);
#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_NETWORK
    esp8266_snapshot_network(handle, &snapshot->network);
#endif
    return ESP8266_OK;
}

/* =========================================================================
 * API 11: esp8266_get_fault
 * ========================================================================= */

esp8266_status_t esp8266_get_fault(
    const esp8266_handle_t *handle,
    esp8266_fault_info_t *fault
)
{
    if (!handle || !fault) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (fault == &handle->fault) {
        return ESP8266_ERROR_INVALID_ARG;
    }

    *fault = handle->fault;

    return ESP8266_OK;
}

/* =========================================================================
 * API 12: esp8266_get_firmware_info
 * ========================================================================= */

esp8266_status_t esp8266_get_firmware_info(
    const esp8266_handle_t *handle,
    esp8266_firmware_info_t *info
)
{
    if (!handle || !info) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (info == &handle->firmware) {
        return ESP8266_ERROR_INVALID_ARG;
    }

    *info = handle->firmware;

    return ESP8266_OK;
}

/* =========================================================================
 * API 13: esp8266_get_statistics
 * ========================================================================= */

#if ESP8266_ENABLE_STATISTICS

esp8266_status_t esp8266_get_statistics(
    const esp8266_handle_t *handle,
    esp8266_statistics_t *statistics
)
{
    if (!handle || !statistics) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!(handle->config.features & ESP8266_FEATURE_STATISTICS)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!handle->config.statistics) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (statistics == handle->config.statistics) {
        return ESP8266_ERROR_INVALID_ARG;
    }

    *statistics = *handle->config.statistics;

    return ESP8266_OK;
}

#endif

/* =========================================================================
 * API 14: esp8266_reset_statistics
 * ========================================================================= */

#if ESP8266_ENABLE_STATISTICS

esp8266_status_t esp8266_reset_statistics(esp8266_handle_t *handle)
{
    if (!handle) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!(handle->config.features & ESP8266_FEATURE_STATISTICS)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!handle->config.statistics) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    *handle->config.statistics = (esp8266_statistics_t){0};

    return ESP8266_OK;
}

#endif

/* =========================================================================
 * API 15: esp8266_has_pending
 * ========================================================================= */

/* Compare an armed deadline using unsigned half-range ordering. */
static bool esp8266_pending_due(
    esp8266_time_t now,
    esp8266_time_t deadline,
    bool armed
)
{
    return armed && (uint32_t)(now - deadline) <= ESP8266_INTERVAL_MAX;
}

/* Waiting phases need service when their deadlines become due. */
static bool esp8266_pending_deadline(const esp8266_handle_t *handle)
{
    const esp8266_transaction_context_t *transaction = &handle->transaction;
    const bool active = handle->terminal.state == ESP8266_MAILBOX_RESERVED;
    bool armed = handle->parser.frame_deadline_valid ||
        (active && (transaction->phase_deadline_valid || transaction->overall_deadline_valid));
#if ESP8266_ENABLE_AUTO_RECOVERY
    armed = armed || handle->auto_recovery_due_valid;
#endif
    if (!armed) {
        return false;
    }

    const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);

#if ESP8266_ENABLE_AUTO_RECOVERY
    if (esp8266_pending_due(now, handle->auto_recovery_due_ms,
                            handle->auto_recovery_due_valid)) {
        return true;
    }
#endif
    return esp8266_pending_due(now, handle->parser.frame_deadline_ms,
                               handle->parser.frame_deadline_valid) ||
        (active && (esp8266_pending_due(now, transaction->phase_deadline_ms,
                                      transaction->phase_deadline_valid) ||
                    esp8266_pending_due(now, transaction->overall_deadline_ms,
                                      transaction->overall_deadline_valid)));
}

/* Detect work that can be attempted without waiting for a response deadline. */
static bool esp8266_pending_local(const esp8266_handle_t *handle)
{
    const esp8266_transaction_context_t *transaction = &handle->transaction;
#if ESP8266_ENABLE_TCP_SERVER
    if (handle->network.server.executor_active &&
        handle->terminal.state == ESP8266_MAILBOX_EMPTY) {
        return true;
    }
#endif

    if (handle->state == ESP8266_STATE_PROBING ||
        handle->state == ESP8266_STATE_RECOVERING ||
        handle->parser.chunk_offset < handle->parser.chunk_length) {
        return true;
    }
    if (handle->terminal.state != ESP8266_MAILBOX_RESERVED) {
        /* After bootstrap or a completed operation, the next admission may
         * depend on an independent TX-idle observation even with no RX work. */
        return handle->state == ESP8266_STATE_READY && handle->synchronized &&
            !handle->fault.latched && handle->tx_quiescence_required &&
            (handle->port->capabilities & ESP8266_HW_TX_QUIESCENCE) &&
            handle->port->optional.query_tx_idle;
    }

    return transaction->cancel_requested ||
        transaction->state == ESP8266_TRANSACTION_COMMAND_TX ||
        transaction->state == ESP8266_TRANSACTION_PAYLOAD_TX ||
        transaction->state == ESP8266_TRANSACTION_CANCELING;
}

bool esp8266_has_pending(const esp8266_handle_t *handle)
{
    if (!handle || !handle->port || !handle->port->required.now_ms ||
        handle->state < ESP8266_STATE_UNSYNCHRONIZED ||
        handle->state > ESP8266_STATE_FAULT) {
        return false;
    }
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (handle->auto_recovery_wait_result || handle->auto_recovery_due_valid) {
        if (handle->terminal.state != ESP8266_MAILBOX_EMPTY ||
            handle->transaction.state != ESP8266_TRANSACTION_IDLE) {
            return false;
        }
        if (handle->auto_recovery_wait_result) {
            return true;
        }
        const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
        return esp8266_pending_due(now, handle->auto_recovery_due_ms, true);
    }
#endif
    /* Backoff is an intentional no-I/O wait; stale RX hints cannot bypass it. */
    if (handle->state == ESP8266_STATE_RECOVERING && handle->recovery.retry_wait) {
        const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
        return esp8266_pending_due(now, handle->recovery.deadline_ms, true) ||
            esp8266_pending_due(now, handle->recovery.physical_deadline_ms, true);
    }
    if (esp8266_pending_local(handle) || esp8266_pending_deadline(handle)) {
        return true;
    }

    const esp8266_port_t *port = handle->port;

    return (port->capabilities & ESP8266_HW_RX_NOTIFICATION) != 0u &&
        port->optional.has_rx_work && port->optional.has_rx_work(port->context);
}

/* =========================================================================
 * API 16: esp8266_next_deadline
 * ========================================================================= */

/* Collect armed deadlines using the ownership rules of each state machine. */
static size_t esp8266_deadline_collect(
    const esp8266_handle_t *handle,
    esp8266_time_t *deadlines
)
{
    size_t count = 0u;
#if ESP8266_ENABLE_TCP_SERVER
    if (handle->network.server.executor_active) {
        deadlines[count++] = (esp8266_time_t)(handle->network.server.started_ms +
            handle->network.server.interval_ms);
    }
#endif

    if (handle->start_phase == ESP8266_START_QUEUED ||
        handle->start_phase == ESP8266_START_ACTIVE) {
        deadlines[count++] = handle->start_deadline_ms;
    }
    if (handle->recovery.deadline_valid) {
        deadlines[count++] = handle->recovery.deadline_ms;
    }
    if ((handle->state == ESP8266_STATE_RECOVERING &&
         (handle->recovery.retry_wait ||
          handle->recovery.physical_phase == ESP8266_PHYSICAL_HOLD ||
#if ESP8266_ENABLE_POWER_CYCLE
          handle->recovery.physical_phase == ESP8266_PHYSICAL_SETTLE ||
#endif
#if ESP8266_ENABLE_SOFTWARE_RESET
          handle->recovery.software_phase == ESP8266_SOFT_RESET_ARM ||
          handle->recovery.software_phase == ESP8266_SOFT_RESET_TX ||
          handle->recovery.software_phase == ESP8266_SOFT_RESET_RETIRE_TX ||
#endif
          ((handle->recovery.physical_phase == ESP8266_PHYSICAL_DONE
#if ESP8266_ENABLE_SOFTWARE_RESET
            || handle->recovery.software_phase == ESP8266_SOFT_RESET_DONE
#endif
            ) &&
           handle->recovery.boot_phase == ESP8266_BOOT_WAIT))) ||
        ((handle->state == ESP8266_STATE_PROBING ||
          handle->state == ESP8266_STATE_RECOVERING) &&
         (handle->recovery.at_probe_phase == ESP8266_AT_PROBE_TX ||
          handle->recovery.at_probe_phase == ESP8266_AT_PROBE_WAIT ||
          handle->recovery.gmr_probe_phase == ESP8266_AT_PROBE_TX ||
          handle->recovery.gmr_probe_phase == ESP8266_AT_PROBE_WAIT ||
          handle->recovery.echo_probe_phase == ESP8266_AT_PROBE_TX ||
          handle->recovery.echo_probe_phase == ESP8266_AT_PROBE_WAIT))) {
        deadlines[count++] = handle->recovery.physical_deadline_ms;
    }
    if (handle->parser.frame_deadline_valid) {
        deadlines[count++] = handle->parser.frame_deadline_ms;
    }
    if (handle->terminal.state == ESP8266_MAILBOX_RESERVED) {
        if (handle->transaction.phase_deadline_valid) {
            deadlines[count++] = handle->transaction.phase_deadline_ms;
        }
        if (handle->transaction.overall_deadline_valid) {
            deadlines[count++] = handle->transaction.overall_deadline_ms;
        }
    }
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (handle->auto_recovery_due_valid && handle->terminal.state == ESP8266_MAILBOX_EMPTY) {
        deadlines[count++] = handle->auto_recovery_due_ms;
    }
#endif
    return count;
}

/* Map the unambiguous half-range around now onto ordered unsigned keys. */
static uint32_t esp8266_deadline_key(
    esp8266_time_t now,
    esp8266_time_t deadline
)
{
    return (uint32_t)(deadline - now) ^ UINT32_C(0x80000000);
}

esp8266_status_t esp8266_next_deadline(
    const esp8266_handle_t *handle,
    esp8266_time_t *deadline_ms
)
{
    if (!handle || !deadline_ms) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (handle->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!handle->port || !handle->port->required.now_ms ||
        handle->state > ESP8266_STATE_FAULT) {
        return ESP8266_ERROR_INVALID_STATE;
    }

    esp8266_time_t deadlines[6u + ESP8266_ENABLE_AUTO_RECOVERY + ESP8266_ENABLE_TCP_SERVER];
    const size_t count = esp8266_deadline_collect(handle, deadlines);
    if (!count) {
        return ESP8266_ERROR_NO_DATA;
    }

    const esp8266_time_t now = handle->port->required.now_ms(handle->port->context);
    esp8266_time_t nearest = deadlines[0];
    for (size_t i = 1u; i < count; ++i) {
        if (esp8266_deadline_key(now, deadlines[i]) <
            esp8266_deadline_key(now, nearest)) {
            nearest = deadlines[i];
        }
    }
    *deadline_ms = nearest;
    return ESP8266_OK;
}

/* =========================================================================
 * Internal T08A: fault containment and old TX retirement
 * ========================================================================= */

/* Reject API admission errors and transient statuses as root fault causes. */
static bool esp8266_fault_observation_valid(const esp8266_fault_observation_t *o)
{
    if (!o || o->source <= ESP8266_ERROR_SOURCE_NONE ||
        o->source > ESP8266_ERROR_SOURCE_RECOVERY) {
        return false;
    }
    switch (o->status) {
    case ESP8266_ERROR_TIMEOUT:
    case ESP8266_ERROR_UART:
    case ESP8266_ERROR_PORT:
    case ESP8266_ERROR_BUFFER_OVERFLOW:
    case ESP8266_ERROR_DATA_LOSS:
    case ESP8266_ERROR_PARSER:
    case ESP8266_ERROR_PROTOCOL:
    case ESP8266_ERROR_SYNC_LOST:
    case ESP8266_ERROR_CONNECTION_LOST:
    case ESP8266_ERROR_RECOVERY_FAILED:
    case ESP8266_ERROR_ID_EXHAUSTED:
        return true;
    default:
        return false;
    }
}

/* Retain first causal observation before mutating lifecycle or transaction. */
static void esp8266_fault_capture(
    esp8266_handle_t *h,
    const esp8266_fault_observation_t *o,
    esp8266_time_t now
)
{
    if (!h->fault.latched) {
        h->fault = (esp8266_fault_info_t){
            .timestamp_ms = now, .session_id = h->session_id,
            .transaction_id = h->terminal.state == ESP8266_MAILBOX_RESERVED ?
                h->transaction.id : 0u,
            .uart_faults = o->uart_faults, .status = o->status,
            .source = o->source, .driver_state = h->state,
            .transaction_state = h->transaction.state,
            .valid = true, .latched = true
        };
    }
    h->last_error = o->status;
}

/* Stop all normal work without releasing external RX storage or retiring wire TX. */
static void esp8266_fault_contain(esp8266_handle_t *h, esp8266_time_t now)
{
    esp8266_terminal_invalidate(h, now);
    h->state = ESP8266_STATE_FAULT;
    h->parser.chunk_offset = 0u;
    h->parser.chunk_length = 0u;
    h->start_phase = ESP8266_START_FINISHED;
    h->recovery.deadline_valid = false;
#if ESP8266_ENABLE_WIFI
    h->wifi = (esp8266_wifi_context_t){0};
#endif
#if ESP8266_ENABLE_NETWORK
    h->network = (esp8266_network_context_t){0};
#endif
}

static esp8266_status_t esp8266_fault_latch_impl(
    esp8266_handle_t *h,
    const esp8266_fault_observation_t *observation,
    esp8266_time_t now,
    bool allow_event
)
{
    if (!h || !esp8266_fault_observation_valid(observation)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port || h->state > ESP8266_STATE_FAULT) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_state_t previous = h->state;
    esp8266_fault_capture(h, observation, now);
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_server_session_lost(h, observation->status);
#endif
    esp8266_fault_contain(h, now);
    esp8266_status_t status = ESP8266_OK;
    if (h->terminal.state == ESP8266_MAILBOX_RESERVED) {
        const esp8266_transaction_decision_t d = {
            observation->status, ESP8266_OUTCOME_UNKNOWN
        };
        status = esp8266_transaction_publish(h, &d, now);
    }
#if ESP8266_ENABLE_AUTO_RECOVERY
    if (status != ESP8266_OK || !esp8266_auto_status_eligible(observation->status) ||
        (previous != ESP8266_STATE_READY && previous != ESP8266_STATE_FAULT &&
         previous != ESP8266_STATE_UNSYNCHRONIZED)) {
        h->auto_recovery_due_valid = false;
        h->auto_recovery_wait_result = false;
    } else if (previous == ESP8266_STATE_READY) {
        esp8266_auto_schedule(h, now);
    }
#endif
    if (previous != h->state) {
        esp8266_state_notify_budgeted(h, previous, now, allow_event);
    }
    return status;
}

esp8266_status_t esp8266_fault_latch(
    esp8266_handle_t *h, const esp8266_fault_observation_t *observation,
    esp8266_time_t now
)
{
    return esp8266_fault_latch_impl(h, observation, now, true);
}

/* Only a physical recovery admission owns retirement of an uncertain old stream. */
static esp8266_status_t esp8266_recovery_tx_check(
    const esp8266_handle_t *h,
    esp8266_time_t now
)
{
    if (!h) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    const esp8266_recovery_config_t *r = &h->config.recovery;
    if (!h->port || h->state != ESP8266_STATE_RECOVERING || h->synchronized ||
        h->parser.state != ESP8266_PARSER_LOST ||
        h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE || !r->methods ||
        h->recovery.method_index >= r->method_count) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_recovery_method_t method = r->methods[h->recovery.method_index];
    if (method == ESP8266_RECOVERY_SOFTWARE ||
        !esp8266_recovery_method_valid(method, h->port)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    const bool start = h->start_phase == ESP8266_START_QUEUED ||
        h->start_phase == ESP8266_START_ACTIVE;
    if (!start && !h->recovery.deadline_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_time_t deadline = start ? h->start_deadline_ms : h->recovery.deadline_ms;
    return esp8266_pending_due(now, deadline, true) ? ESP8266_ERROR_TIMEOUT : ESP8266_OK;
}

esp8266_status_t esp8266_recovery_tx_step(
    esp8266_handle_t *h,
    esp8266_time_t now,
    bool abort_request
)
{
    const esp8266_status_t status = esp8266_recovery_tx_check(h, now);
    if (status != ESP8266_OK || !h->tx_quiescence_required) {
        return status;
    }
    if (!abort_request) {
        return esp8266_io_tx_quiesce(h);
    }
    const esp8266_port_t *port = h->port;
    if (!(port->capabilities & ESP8266_HW_ABORT)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!port->optional.request_abort) {
        return ESP8266_ERROR_PORT;
    }
    switch (port->optional.request_abort(port->context)) {
    case ESP8266_IO_OK:
        return ESP8266_PENDING;
    case ESP8266_IO_BUSY:
        return ESP8266_ERROR_BUSY;
    default:
        return ESP8266_ERROR_PORT;
    }
}

/* =========================================================================
 * Internal T08B: physical recovery and RX epoch retirement
 * ========================================================================= */

/* A successful control callback is not evidence that an old RX epoch is gone. */
static esp8266_status_t esp8266_physical_control(
    esp8266_handle_t *h,
    esp8266_port_set_control_t control,
    bool value,
    esp8266_physical_phase_t next
)
{
    switch (control(h->port->context, value)) {
    case ESP8266_IO_OK:
        if (!h->recovery.attempt) {
            h->recovery.attempt = 1u;
        }
        h->recovery.physical_phase = next;
        return ESP8266_PENDING;
    case ESP8266_IO_BUSY:
        return ESP8266_ERROR_BUSY;
    default:
        if (!h->recovery.attempt) {
            h->recovery.attempt = 1u;
        }
        h->recovery.physical_phase = ESP8266_PHYSICAL_CONTROL_UNKNOWN;
        return ESP8266_ERROR_PORT;
    }
}

esp8266_status_t esp8266_recovery_physical_step(
    esp8266_handle_t *h,
    esp8266_time_t now
)
{
    const esp8266_status_t status = esp8266_recovery_tx_check(h, now);
    if (status != ESP8266_OK) {
        return status;
    }
    if (h->tx_quiescence_required) {
        return ESP8266_ERROR_BUSY;
    }

    const esp8266_port_t *port = h->port;
    const esp8266_recovery_method_t method =
        h->config.recovery.methods[h->recovery.method_index];
    esp8266_port_set_control_t control;
    uint32_t hold;
    bool assert_value;
    switch (method) {
    case ESP8266_RECOVERY_RESET:
        control = port->optional.set_reset_asserted;
        hold = port->timing.reset_hold_ms;
        assert_value = true;
        break;
    case ESP8266_RECOVERY_ENABLE:
        control = port->optional.set_enabled;
        hold = port->timing.enable_hold_ms;
        assert_value = false;
        break;
#if ESP8266_ENABLE_POWER_CYCLE
    case ESP8266_RECOVERY_POWER_CYCLE:
        control = port->optional.set_powered;
        hold = port->timing.power_off_ms;
        assert_value = false;
        break;
#endif
    default:
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!control || !port->optional.retire_rx) {
        return ESP8266_ERROR_PORT;
    }

    esp8266_recovery_context_t *r = &h->recovery;
    switch (r->physical_phase) {
    case ESP8266_PHYSICAL_IDLE:
        return esp8266_physical_control(h, control, assert_value,
                                        ESP8266_PHYSICAL_ARM_HOLD);
    case ESP8266_PHYSICAL_ARM_HOLD:
        /* Caller supplies a fresh observation after confirmed control. */
        r->physical_deadline_ms = (esp8266_time_t)(now + hold);
        r->physical_phase = ESP8266_PHYSICAL_HOLD;
        return ESP8266_PENDING;
    case ESP8266_PHYSICAL_HOLD:
        if (esp8266_pending_due(now, r->physical_deadline_ms, true)) {
            r->physical_phase = ESP8266_PHYSICAL_RETIRE_RX;
        }
        return ESP8266_PENDING;
    case ESP8266_PHYSICAL_RETIRE_RX:
        switch (port->optional.retire_rx(port->context)) {
        case ESP8266_IO_OK:
            h->parser = (esp8266_parser_context_t){.state = ESP8266_PARSER_LOST};
            r->physical_phase = ESP8266_PHYSICAL_RELEASE;
            return ESP8266_PENDING;
        case ESP8266_IO_BUSY:
            return ESP8266_ERROR_BUSY;
        default:
            return ESP8266_ERROR_PORT;
        }
    case ESP8266_PHYSICAL_RELEASE:
        return esp8266_physical_control(h, control, !assert_value,
#if ESP8266_ENABLE_POWER_CYCLE
            method == ESP8266_RECOVERY_POWER_CYCLE ? ESP8266_PHYSICAL_ARM_SETTLE :
#endif
                ESP8266_PHYSICAL_DONE);
#if ESP8266_ENABLE_POWER_CYCLE
    case ESP8266_PHYSICAL_ARM_SETTLE:
        if (method != ESP8266_RECOVERY_POWER_CYCLE) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        r->physical_deadline_ms = (esp8266_time_t)(now + port->timing.power_settle_ms);
        r->physical_phase = ESP8266_PHYSICAL_SETTLE;
        return ESP8266_PENDING;
    case ESP8266_PHYSICAL_SETTLE:
        if (method != ESP8266_RECOVERY_POWER_CYCLE) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        if (esp8266_pending_due(now, r->physical_deadline_ms, true)) {
            r->physical_phase = ESP8266_PHYSICAL_DONE;
            return ESP8266_OK;
        }
        return ESP8266_PENDING;
#endif
    case ESP8266_PHYSICAL_DONE:
        return ESP8266_OK;
    case ESP8266_PHYSICAL_CONTROL_UNKNOWN:
    default:
        return ESP8266_ERROR_INVALID_STATE;
    }
}

/* =========================================================================
 * Internal T08C1: qualify current physical boot before probing
 * ========================================================================= */

static bool esp8266_reset_boundary_done(const esp8266_recovery_context_t *r)
{
#if ESP8266_ENABLE_SOFTWARE_RESET
    return r->physical_phase == ESP8266_PHYSICAL_DONE ||
        r->software_phase == ESP8266_SOFT_RESET_DONE;
#else
    return r->physical_phase == ESP8266_PHYSICAL_DONE;
#endif
}

esp8266_status_t esp8266_recovery_boot_step(
    esp8266_handle_t *h,
    esp8266_time_t now
)
{
    esp8266_status_t status;
#if ESP8266_ENABLE_SOFTWARE_RESET
    const bool software = h && h->recovery.software_phase == ESP8266_SOFT_RESET_DONE;
    if (software) {
        const esp8266_recovery_config_t *policy = &h->config.recovery;
        if (!h->port || h->state != ESP8266_STATE_RECOVERING || h->synchronized ||
            h->parser.state != ESP8266_PARSER_LOST ||
            h->terminal.state != ESP8266_MAILBOX_EMPTY ||
            h->transaction.state != ESP8266_TRANSACTION_IDLE ||
            !h->recovery.deadline_valid || !policy->methods ||
            h->recovery.method_index >= policy->method_count ||
            policy->methods[h->recovery.method_index] != ESP8266_RECOVERY_SOFTWARE ||
            !esp8266_software_port_valid(h->port) || h->recovery.software_offset != 8u) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        status = esp8266_pending_due(now, h->recovery.deadline_ms, true) ?
            ESP8266_ERROR_TIMEOUT : ESP8266_OK;
    } else
#endif
    {
        status = esp8266_recovery_tx_check(h, now);
    }
    if (status != ESP8266_OK) {
        return status;
    }
    esp8266_recovery_context_t *r = &h->recovery;
    if (!esp8266_reset_boundary_done(r) || h->tx_quiescence_required ||
        (r->boot_phase != ESP8266_BOOT_IDLE && r->boot_phase != ESP8266_BOOT_WAIT)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_port_t *port = h->port;
    if (!port->optional.qualify_boot) {
        return ESP8266_ERROR_PORT;
    }
    if (r->boot_phase == ESP8266_BOOT_IDLE) {
        if (!esp8266_interval_valid(h->config.timeouts.boot_ms, true)) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
        /* Fresh post-physical observation; never extend the admission deadline. */
        r->physical_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.boot_ms);
        r->boot_phase = ESP8266_BOOT_WAIT;
        return ESP8266_PENDING;
    }
    if (esp8266_pending_due(now, r->physical_deadline_ms, true)) {
        r->boot_phase = ESP8266_BOOT_FAILED;
        return ESP8266_ERROR_TIMEOUT;
    }

    switch (port->optional.qualify_boot(port->context)) {
    case ESP8266_IO_OK:
        h->parser = (esp8266_parser_context_t){.state = ESP8266_PARSER_TEXT};
        r->boot_phase = ESP8266_BOOT_QUALIFIED;
        return ESP8266_OK;
    case ESP8266_IO_BUSY:
        return ESP8266_ERROR_BUSY;
    default:
        r->boot_phase = ESP8266_BOOT_FAILED;
        return ESP8266_ERROR_PORT;
    }
}

/* =========================================================================
 * Internal T08C2: bounded pre-profile AT probe
 * ========================================================================= */

static const uint8_t esp8266_probe_at[] = {'A', 'T', '\r', '\n'};

static const uint8_t esp8266_probe_gmr[] = {'A', 'T', '+', 'G', 'M', 'R', '\r', '\n'};

static const uint8_t esp8266_probe_ate0[] = {'A', 'T', 'E', '0', '\r', '\n'};

typedef enum {
    ESP8266_PROBE_AT,
    ESP8266_PROBE_GMR,
    ESP8266_PROBE_ATE0
} esp8266_probe_kind_t;

static bool esp8266_gmr_exact(
    const esp8266_const_buffer_t *line, const char *text, size_t length);

static bool esp8266_probe_start_owner(const esp8266_handle_t *h)
{
    return h->start_phase == ESP8266_START_QUEUED ||
        h->start_phase == ESP8266_START_ACTIVE;
}

/* Probe only inside an admitted, independently established command boundary. */
static esp8266_status_t esp8266_probe_check(const esp8266_handle_t *h, bool gmr)
{
    if (!h) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port || h->synchronized || h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE ||
        h->parser.state != ESP8266_PARSER_TEXT || h->parser.frame_remaining ||
        h->parser.frame_deadline_valid || h->parser.header_quoted) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_recovery_context_t *r = &h->recovery;
    const bool start = esp8266_probe_start_owner(h);
    if (h->state == ESP8266_STATE_PROBING) {
        if (!start || h->config.attach_mode != ESP8266_ATTACH_CLEAN_SESSION ||
            h->session_id || h->fault.latched) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    } else if (h->state == ESP8266_STATE_RECOVERING) {
        if ((!start && !r->deadline_valid) ||
            !esp8266_reset_boundary_done(r) ||
            r->boot_phase != ESP8266_BOOT_QUALIFIED) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    } else {
        return ESP8266_ERROR_INVALID_STATE;
    }

    const esp8266_at_probe_phase_t phase = gmr ? r->gmr_probe_phase : r->at_probe_phase;
    const uint8_t offset = gmr ? r->gmr_probe_offset : r->at_probe_offset;
    const size_t length = gmr ? sizeof(esp8266_probe_gmr) : sizeof(esp8266_probe_at);
    if (gmr && (r->at_probe_phase != ESP8266_AT_PROBE_DONE ||
                r->at_probe_offset != sizeof(esp8266_probe_at))) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (phase == ESP8266_AT_PROBE_IDLE) {
        if (offset || h->parser.line_length || h->parser.cr_pending ||
            (!gmr && (h->tx_quiescence_required || r->at_probe_echo_seen ||
                      h->parser.chunk_offset != h->parser.chunk_length)) ||
            (gmr && r->gmr.phase != ESP8266_GMR_IDLE)) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        const esp8266_status_t status = esp8266_start_bootstrap(&h->config);
        if (status != ESP8266_OK) {
            return status;
        }
        if (!esp8266_interval_valid(h->config.timeouts.tx_ms, true) ||
            !esp8266_interval_valid(h->config.timeouts.command_ms, true) ||
            (!gmr && start && h->state == ESP8266_STATE_RECOVERING &&
             !esp8266_interval_valid(h->config.timeouts.overall_ms, true))) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
    } else if (phase == ESP8266_AT_PROBE_TX) {
        if (offset >= length) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    } else if (phase != ESP8266_AT_PROBE_WAIT || offset != length) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (gmr && (!h->config.workspace.command.data || !h->config.workspace.command.capacity ||
        h->config.workspace.command.data == h->config.workspace.line.data ||
        h->config.workspace.command.data == h->config.workspace.rx_chunk.data ||
        (phase != ESP8266_AT_PROBE_IDLE && r->gmr.phase != ESP8266_GMR_COLLECTING))) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!h->port->required.now_ms || !h->port->required.read_rx ||
        !h->port->required.write_tx) {
        return ESP8266_ERROR_PORT;
    }
    if (!h->config.workspace.line.data || !h->config.workspace.line.capacity ||
        !h->config.workspace.rx_chunk.data || !h->config.workspace.rx_chunk.capacity ||
        h->parser.line_length > h->config.workspace.line.capacity ||
        h->parser.chunk_offset > h->parser.chunk_length ||
        h->parser.chunk_length > h->config.workspace.rx_chunk.capacity) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    return ESP8266_OK;
}

static bool esp8266_probe_due(const esp8266_handle_t *h, esp8266_time_t now,
                             esp8266_at_probe_phase_t phase)
{
    const esp8266_time_t admission = esp8266_probe_start_owner(h) ?
        h->start_deadline_ms : h->recovery.deadline_ms;
    return esp8266_pending_due(now, admission, true) ||
        esp8266_pending_due(now, h->recovery.physical_deadline_ms,
                           phase != ESP8266_AT_PROBE_IDLE);
}

/* Strict bootstrap subset: no normal URC routing or profile-dependent tokens. */
static esp8266_status_t esp8266_probe_line(
    esp8266_handle_t *h,
    size_t length
)
{
    const uint8_t *line = h->config.workspace.line.data;
    esp8266_recovery_context_t *r = &h->recovery;
    if (length == 2u && line[0] == (uint8_t)'A' && line[1] == (uint8_t)'T' &&
        !r->at_probe_echo_seen && r->at_probe_offset >= 3u) {
        r->at_probe_echo_seen = true;
        return ESP8266_PENDING;
    }
    if (length == 2u && line[0] == (uint8_t)'O' && line[1] == (uint8_t)'K' &&
        r->at_probe_phase == ESP8266_AT_PROBE_WAIT) {
        return ESP8266_OK;
    }
    /* Includes firmware ERROR, busy, ready, duplicates and unexpected information. */
    return ESP8266_ERROR_PROTOCOL;
}

/* Before complete TX only an in-order prefix of the accepted command echo is legal. */
static bool esp8266_probe_early_byte(const esp8266_handle_t *h, uint8_t byte, bool gmr)
{
    const esp8266_parser_context_t *p = &h->parser;
    const esp8266_recovery_context_t *r = &h->recovery;
    const uint8_t *command = gmr ? esp8266_probe_gmr : esp8266_probe_at;
    const size_t stem = (gmr ? sizeof(esp8266_probe_gmr) : sizeof(esp8266_probe_at)) - 2u;
    const uint8_t offset = gmr ? r->gmr_probe_offset : r->at_probe_offset;
    if (gmr ? r->gmr.echo_seen : r->at_probe_echo_seen) {
        return false;
    }
    if (p->cr_pending) {
        return byte == (uint8_t)'\n' && offset >= stem + 1u;
    }
    if (p->line_length < stem) {
        return p->line_length < offset && byte == command[p->line_length];
    }
    return p->line_length == stem && byte == (uint8_t)'\r' &&
        offset >= stem + 1u;
}

static esp8266_status_t esp8266_probe_parse(
    esp8266_handle_t *h,
    size_t budget,
    size_t *consumed,
    esp8266_probe_kind_t kind
)
{
    esp8266_parser_context_t *p = &h->parser;
    esp8266_recovery_context_t *r = &h->recovery;
    const bool gmr = kind == ESP8266_PROBE_GMR;
    const bool echo = kind == ESP8266_PROBE_ATE0;
    const esp8266_at_probe_phase_t phase = echo ? r->echo_probe_phase :
        gmr ? r->gmr_probe_phase : r->at_probe_phase;
    while (*consumed < budget && p->chunk_offset < p->chunk_length) {
        const uint8_t byte = h->config.workspace.rx_chunk.data[p->chunk_offset];
        if (phase == ESP8266_AT_PROBE_TX) {
            if (echo) {
                const size_t index = p->line_length + (p->cr_pending ? 1u : 0u);
                if (index >= r->echo_probe_offset || byte != esp8266_probe_ate0[index]) {
                    return ESP8266_ERROR_PROTOCOL;
                }
            } else if (!esp8266_probe_early_byte(h, byte, gmr)) {
                return ESP8266_ERROR_PROTOCOL;
            }
        }
        const esp8266_parse_result_t result = esp8266_parser_text_step(
            p, &h->config.workspace.line, byte, false
        );
        if (!echo && (result.kind == ESP8266_PARSE_INVALID_ARG ||
            result.kind == ESP8266_PARSE_BLOCKED)) {
            return ESP8266_ERROR_PARSER;
        }
        ++p->chunk_offset;
        ++*consumed;
        switch (result.kind) {
        case ESP8266_PARSE_MORE:
            break;
        case ESP8266_PARSE_LINE: {
            if (echo) {
                const esp8266_const_buffer_t line = {h->config.workspace.line.data, result.length};
                if (phase == ESP8266_AT_PROBE_WAIT) {
                    if (!r->echo_probe_seen && esp8266_gmr_exact(&line, "ATE0", 4u)) {
                        r->echo_probe_seen = true;
                        return ESP8266_PENDING;
                    }
                    if (esp8266_gmr_exact(&line, "OK", 2u)) {
                        return ESP8266_OK;
                    }
                }
                return ESP8266_ERROR_PROTOCOL;
            }
            if (gmr) {
                const esp8266_const_buffer_t line = {h->config.workspace.line.data, result.length};
                /* One complete GMR line per step bounds additional scan/copy work. */
                return esp8266_gmr_line(&h->recovery.gmr, &line);
            }
            const esp8266_status_t status = esp8266_probe_line(h, result.length);
            if (status != ESP8266_PENDING) {
                return status;
            }
            break;
        }
        case ESP8266_PARSE_LINE_OVERFLOW:
            return ESP8266_ERROR_BUFFER_OVERFLOW;
        case ESP8266_PARSE_FRAMING_ERROR:
            return echo ? ESP8266_ERROR_PROTOCOL : ESP8266_ERROR_PARSER;
        default:
            /* Never attempt data header/prompt recovery before profile qualification. */
            return ESP8266_ERROR_PROTOCOL;
        }
    }
    return ESP8266_PENDING;
}

static esp8266_at_probe_result_t esp8266_bootstrap_probe_step(
    esp8266_handle_t *h,
    size_t max_rx,
    size_t max_tx,
    esp8266_probe_kind_t kind
)
{
    const bool gmr = kind == ESP8266_PROBE_GMR;
    const bool echo = kind == ESP8266_PROBE_ATE0;
    /* ATE0 admission and active-phase guards are owned by its wrapper. */
    esp8266_at_probe_result_t out = {
        .status = echo ? ESP8266_OK : esp8266_probe_check(h, gmr)
    };
    if (out.status != ESP8266_OK) {
        return out;
    }
    const esp8266_port_t *port = h->port;
    esp8266_recovery_context_t *r = &h->recovery;
    esp8266_at_probe_phase_t *phase = echo ? &r->echo_probe_phase :
        gmr ? &r->gmr_probe_phase : &r->at_probe_phase;
    uint8_t *offset = echo ? &r->echo_probe_offset :
        gmr ? &r->gmr_probe_offset : &r->at_probe_offset;
    const uint8_t *command = echo ? esp8266_probe_ate0 :
        gmr ? esp8266_probe_gmr : esp8266_probe_at;
    const size_t length = echo ? sizeof(esp8266_probe_ate0) :
        gmr ? sizeof(esp8266_probe_gmr) : sizeof(esp8266_probe_at);
    esp8266_time_t now = 0u;
    if (!echo) {
        now = port->required.now_ms(port->context);
    }
    if (!echo && esp8266_probe_due(h, now, *phase)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (*phase == ESP8266_AT_PROBE_IDLE) {
        if (gmr) {
            const esp8266_status_t status = esp8266_gmr_begin(&r->gmr, &h->config.workspace.command);
            if (status != ESP8266_OK) {
                out.status = status;
                goto failed;
            }
        }
        if (!gmr && esp8266_probe_start_owner(h)) {
            /* API03 permits one separate probe interval after controlled attach reset. */
            if (h->state == ESP8266_STATE_RECOVERING) {
                h->start_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.overall_ms);
            }
            h->start_phase = ESP8266_START_ACTIVE;
        }
        r->physical_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.tx_ms);
        *phase = ESP8266_AT_PROBE_TX;
        out.status = ESP8266_PENDING;
        return out;
    }

    const bool retained = h->parser.chunk_offset < h->parser.chunk_length;
    const esp8266_io_rx_result_t rx = esp8266_io_rx(h, max_rx);
    out.rx_copied = rx.count;
    out.uart_faults = rx.faults;
    if (rx.status != ESP8266_OK && rx.status != ESP8266_ERROR_BUSY) {
        out.status = rx.status;
        goto failed;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_probe_due(h, now, *phase)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (rx.status == ESP8266_ERROR_BUSY) {
        out.status = ESP8266_ERROR_BUSY;
        return out;
    }

    if (retained || rx.count) {
        const esp8266_status_t parsed = esp8266_probe_parse(h, max_rx, &out.rx_consumed, kind);
        if (parsed == ESP8266_OK) {
            now = port->required.now_ms(port->context);
            if (esp8266_probe_due(h, now, *phase)) {
                out.status = ESP8266_ERROR_TIMEOUT;
                goto failed;
            }
            *phase = ESP8266_AT_PROBE_DONE;
        } else if (parsed != ESP8266_PENDING) {
            out.status = parsed;
            goto failed;
        }
        /* Preserve any tail and require another clean observation before further TX. */
        out.status = echo && parsed == ESP8266_OK ? ESP8266_PENDING : parsed;
        return out;
    }
    if (*phase != ESP8266_AT_PROBE_TX || !max_rx || !max_tx) {
        out.status = ESP8266_PENDING;
        return out;
    }

    const esp8266_const_buffer_t suffix = {
        command + *offset,
        length - *offset
    };
    const esp8266_io_tx_result_t tx = esp8266_io_tx(h, &suffix, max_tx, false);
    out.tx_accepted = tx.accepted;
    *offset = (uint8_t)(*offset + tx.accepted);
    if (tx.status != ESP8266_OK && tx.status != ESP8266_ERROR_BUSY) {
        out.status = tx.status;
        goto failed;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_probe_due(h, now, *phase)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (*offset == length) {
        r->physical_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.command_ms);
        *phase = ESP8266_AT_PROBE_WAIT;
    }
    out.status = tx.status == ESP8266_ERROR_BUSY ? ESP8266_ERROR_BUSY : ESP8266_PENDING;
    return out;

failed:
    /* Preserve this step's I/O accounting, and fail only the selected probe.
     * Admission rejection above intentionally does not reach this epilogue. */
    *phase = ESP8266_AT_PROBE_FAILED;
    if (gmr) {
        r->gmr.phase = ESP8266_GMR_FAILED;
    }
    return out;
}

esp8266_at_probe_result_t esp8266_bootstrap_at_step(
    esp8266_handle_t *h, size_t max_rx, size_t max_tx
)
{
    return esp8266_bootstrap_probe_step(h, max_rx, max_tx, ESP8266_PROBE_AT);
}

esp8266_at_probe_result_t esp8266_bootstrap_gmr_step(
    esp8266_handle_t *h, size_t max_rx, size_t max_tx
)
{
    return esp8266_bootstrap_probe_step(h, max_rx, max_tx, ESP8266_PROBE_GMR);
}

/* =========================================================================
 * Internal T08C3A: bounded GMR identity extraction
 * ========================================================================= */

static bool esp8266_gmr_prefix(
    const esp8266_const_buffer_t *line,
    const char *prefix,
    size_t length
)
{
    if (line->length < length) {
        return false;
    }
    for (size_t i = 0u; i < length; ++i) {
        if (line->data[i] != (uint8_t)prefix[i]) {
            return false;
        }
    }
    return true;
}

static bool esp8266_gmr_exact(
    const esp8266_const_buffer_t *line,
    const char *text,
    size_t length
)
{
    return line->length == length && esp8266_gmr_prefix(line, text, length);
}

static bool esp8266_gmr_digit(uint8_t byte)
{
    return byte >= (uint8_t)'0' && byte <= (uint8_t)'9';
}

/* Parse a numeric prefix, never coerce a missing component or silently overflow. */
static bool esp8266_gmr_version(
    const esp8266_const_buffer_t *line,
    size_t *suffix,
    bool sdk,
    esp8266_version_t *version
)
{
    size_t offset = *suffix;
    uint16_t parts[4] = {0u};
    unsigned int count = 0u;
    if (sdk && offset < line->length && line->data[offset] == (uint8_t)'v') {
        ++offset;
    }
    for (;;) {
        if (count == 4u || offset == line->length ||
            !esp8266_gmr_digit(line->data[offset])) {
            return false;
        }
        uint32_t value = 0u;
        unsigned int digits = 0u;
        do {
            const uint32_t digit = (uint32_t)(line->data[offset] - (uint8_t)'0');
            if (digits == 5u || value > (UINT16_MAX - digit) / 10u) {
                return false;
            }
            value = value * 10u + digit;
            ++offset;
            ++digits;
        } while (offset < line->length && esp8266_gmr_digit(line->data[offset]));
        parts[count++] = (uint16_t)value;
        if (offset == line->length || line->data[offset] != (uint8_t)'.') {
            break;
        }
        ++offset;
    }
    if (count < (sdk ? 2u : 3u)) {
        return false;
    }
    if (offset < line->length) {
        const uint8_t delimiter = line->data[offset];
        if ((delimiter != (uint8_t)'-' && delimiter != (uint8_t)'(' &&
             delimiter != (uint8_t)' ') || line->length - offset == 1u) {
            return false;
        }
    }
    *version = (esp8266_version_t){parts[0], parts[1], parts[2], parts[3]};
    *suffix = offset;
    return true;
}

static bool esp8266_gmr_marker(const esp8266_const_buffer_t *line, size_t offset)
{
    static const char marker[] = " - ESP8266 - ";
    const size_t n = sizeof(marker) - 1u;
    while (line->length - offset >= n) {
        const esp8266_const_buffer_t tail = {line->data + offset, line->length - offset};
        if (esp8266_gmr_prefix(&tail, marker, n)) {
            return true;
        }
        ++offset;
    }
    return false;
}

static bool esp8266_gmr_compile(const esp8266_const_buffer_t *line)
{
    const size_t n = sizeof("compile time") - 1u;
    if (line->length <= n) {
        return false;
    }
    size_t pos = n;
    if (line->data[pos] == (uint8_t)'(') {
        ++pos;
        const size_t first = pos;
        while (pos < line->length && line->data[pos] != (uint8_t)')') {
            ++pos;
        }
        if (pos == first || pos == line->length) {
            return false;
        }
        ++pos;
    }
    return pos < line->length && line->data[pos] == (uint8_t)':' &&
        line->length - pos > 1u;
}

esp8266_status_t esp8266_gmr_begin(
    esp8266_gmr_context_t *context,
    const esp8266_buffer_t *identity
)
{
    if (!context || !identity || !identity->data || !identity->capacity) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_buffer_t storage = *identity;
    *context = (esp8266_gmr_context_t){
        .identity = storage, .phase = ESP8266_GMR_COLLECTING
    };
    return ESP8266_OK;
}

static esp8266_status_t esp8266_gmr_fail(
    esp8266_gmr_context_t *context,
    esp8266_status_t status
)
{
    context->phase = ESP8266_GMR_FAILED;
    return status;
}

esp8266_status_t esp8266_gmr_line(
    esp8266_gmr_context_t *context,
    const esp8266_const_buffer_t *line
)
{
    if (!context || !line || (!line->data && line->length)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (context->phase != ESP8266_GMR_COLLECTING || !context->identity.data ||
        context->used > context->identity.capacity) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!line->length) {
        return ESP8266_PENDING;
    }
    /* Reject non-printable and ambiguous non-ASCII metadata before publication. */
    for (size_t i = 0u; i < line->length; ++i) {
        if (line->data[i] < UINT8_C(0x20) || line->data[i] > UINT8_C(0x7e)) {
            return esp8266_gmr_fail(context, ESP8266_ERROR_PROTOCOL);
        }
    }
    if (esp8266_gmr_exact(line, "AT+GMR", sizeof("AT+GMR") - 1u)) {
        if (context->echo_seen || context->seen) {
            return esp8266_gmr_fail(context, ESP8266_ERROR_PROTOCOL);
        }
        context->echo_seen = true;
        return ESP8266_PENDING;
    }
    if (esp8266_gmr_exact(line, "OK", sizeof("OK") - 1u)) {
        const uint8_t required = ESP8266_GMR_AT_VERSION | ESP8266_GMR_SDK_VERSION |
            ESP8266_GMR_COMPILE;
        if ((context->seen & required) != required) {
            return esp8266_gmr_fail(context, ESP8266_ERROR_PROTOCOL);
        }
        if ((context->seen & ESP8266_GMR_BIN_VERSION) && context->esp8266_marker) {
            context->info.family = ESP8266_FIRMWARE_ESP_AT;
        }
        context->phase = ESP8266_GMR_DONE;
        return ESP8266_OK;
    }

    /* Work on a local candidate; no partial field or transcript writes on failure. */
    esp8266_firmware_info_t info = context->info;
    bool marker = context->esp8266_marker;
    uint8_t bit;
    size_t suffix = 0u;
    bool valid;
    if (esp8266_gmr_prefix(line, "AT version:", sizeof("AT version:") - 1u)) {
        bit = ESP8266_GMR_AT_VERSION;
        suffix = sizeof("AT version:") - 1u;
        valid = esp8266_gmr_version(line, &suffix, false, &info.at_version);
        if (valid) {
            marker = esp8266_gmr_marker(line, suffix);
            info.at_version_valid = true;
        }
    } else if (esp8266_gmr_prefix(line, "SDK version:", sizeof("SDK version:") - 1u)) {
        bit = ESP8266_GMR_SDK_VERSION;
        suffix = sizeof("SDK version:") - 1u;
        valid = esp8266_gmr_version(line, &suffix, true, &info.sdk_version);
        info.sdk_version_valid = valid;
    } else if (esp8266_gmr_prefix(line, "Bin version:", sizeof("Bin version:") - 1u)) {
        bit = ESP8266_GMR_BIN_VERSION;
        suffix = sizeof("Bin version:") - 1u;
        valid = esp8266_gmr_version(line, &suffix, false, &info.binary_version);
        info.binary_version_valid = valid;
    } else if (esp8266_gmr_prefix(line, "compile time", sizeof("compile time") - 1u)) {
        bit = ESP8266_GMR_COMPILE;
        valid = esp8266_gmr_compile(line);
    } else {
        return esp8266_gmr_fail(context, ESP8266_ERROR_PROTOCOL);
    }
    if (!valid || (context->seen & bit)) {
        return esp8266_gmr_fail(context, ESP8266_ERROR_PROTOCOL);
    }
    const size_t remaining = context->identity.capacity - context->used;
    if (remaining < 2u || line->length > remaining - 2u) {
        return esp8266_gmr_fail(context, ESP8266_ERROR_BUFFER_OVERFLOW);
    }
    for (size_t i = 0u; i < line->length; ++i) {
        context->identity.data[context->used + i] = line->data[i];
    }
    context->used += line->length;
    context->identity.data[context->used++] = (uint8_t)'\r';
    context->identity.data[context->used++] = (uint8_t)'\n';
    context->info = info;
    context->esp8266_marker = marker;
    context->seen |= bit;
    return ESP8266_PENDING;
}

/* =========================================================================
 * Internal T08C4: exact pre-profile identity qualification
 * ========================================================================= */

static bool esp8266_profile_version_equal(
    const esp8266_version_t *a, const esp8266_version_t *b
)
{
    return a->major == b->major && a->minor == b->minor &&
        a->patch == b->patch && a->revision == b->revision;
}

static bool esp8266_profile_identity_equal(
    const esp8266_const_buffer_t *identity, const esp8266_gmr_context_t *gmr
)
{
    if (!identity->data || identity->length != gmr->used) {
        return false;
    }
    for (size_t i = 0u; i < gmr->used; ++i) {
        if (identity->data[i] != gmr->identity.data[i]) {
            return false;
        }
    }
    return true;
}

/* A policy choice never substitutes for observed family and exact identity. */
static bool esp8266_profile_policy_match(
    esp8266_profile_selection_t selection, const esp8266_profile_t *profile
)
{
    if (selection == ESP8266_PROFILE_CUSTOM) {
        return ESP8266_ENABLE_CUSTOM_PROFILE && profile->family == ESP8266_FIRMWARE_CUSTOM;
    }
    return (selection == ESP8266_PROFILE_AUTO || selection == ESP8266_PROFILE_ESP_AT) &&
        profile->family == ESP8266_FIRMWARE_ESP_AT;
}

esp8266_status_t esp8266_bootstrap_profile_match(
    const esp8266_handle_t *h, esp8266_time_t now,
    esp8266_profile_candidate_t *candidate
)
{
    if (!h || !candidate) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    const esp8266_recovery_context_t *r = &h->recovery;
    const esp8266_gmr_context_t *g = &r->gmr;
    const bool start = esp8266_probe_start_owner(h);
    if (!h->port || h->synchronized || h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE ||
        h->parser.state != ESP8266_PARSER_TEXT || h->parser.cr_pending ||
        h->parser.line_length || h->parser.frame_remaining || h->parser.frame_deadline_valid ||
        h->parser.header_quoted ||
        r->at_probe_phase != ESP8266_AT_PROBE_DONE ||
        r->at_probe_offset != sizeof(esp8266_probe_at) ||
        r->gmr_probe_phase != ESP8266_AT_PROBE_DONE ||
        r->gmr_probe_offset != sizeof(esp8266_probe_gmr) || g->phase != ESP8266_GMR_DONE ||
        !g->identity.data || g->identity.data != h->config.workspace.command.data ||
        g->identity.capacity != h->config.workspace.command.capacity ||
        !g->used || g->used > g->identity.capacity ||
        h->parser.chunk_offset > h->parser.chunk_length ||
        h->parser.chunk_length > h->config.workspace.rx_chunk.capacity) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (h->state == ESP8266_STATE_PROBING) {
        if (!start || h->config.attach_mode != ESP8266_ATTACH_CLEAN_SESSION ||
            h->session_id || h->fault.latched) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    } else if (h->state == ESP8266_STATE_RECOVERING) {
        if ((!start && !r->deadline_valid) ||
            !esp8266_reset_boundary_done(r) ||
            r->boot_phase != ESP8266_BOOT_QUALIFIED) {
            return ESP8266_ERROR_INVALID_STATE;
        }
    } else {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (esp8266_pending_due(now, start ? h->start_deadline_ms : r->deadline_ms, true)) {
        return ESP8266_ERROR_TIMEOUT;
    }

    /* Legacy/custom grammars need independent evidence; do not infer from version. */
    const uint8_t required = ESP8266_GMR_AT_VERSION | ESP8266_GMR_SDK_VERSION |
        ESP8266_GMR_COMPILE | ESP8266_GMR_BIN_VERSION;
    if (g->info.family != ESP8266_FIRMWARE_ESP_AT || !g->esp8266_marker ||
        (g->seen & required) != required || !g->info.at_version_valid ||
        !g->info.sdk_version_valid || !g->info.binary_version_valid) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!esp8266_features_valid(h->config.features, h->port->capabilities)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }

    const esp8266_profile_registry_t *registry = &h->config.profile_registry;
    if (!esp8266_storage_valid(registry->profiles, registry->count, sizeof(*registry->profiles))) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    const esp8266_profile_t *match = NULL;
    for (size_t i = 0u; i < registry->count; ++i) {
        const esp8266_profile_t *p = registry->profiles[i];
        if (!p) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
        if (!esp8266_profile_policy_match(h->config.profile, p) ||
            !esp8266_profile_identity_equal(&p->identity, g)) {
            continue;
        }
        if (match) {
            return ESP8266_ERROR_INVALID_CONFIG;
        }
        match = p;
    }
    if (!match) {
        return ESP8266_ERROR_UNSUPPORTED;
    }

    const uint32_t observed = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY |
        ESP8266_FW_NORMAL_MODE;
    if (!esp8266_profile_valid(match) ||
        (match->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         match->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) ||
        !esp8266_profile_version_equal(&match->version, &g->info.binary_version) ||
        match->limits.max_command_length < sizeof(esp8266_probe_gmr) ||
        (match->capabilities.supported & observed) != observed) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    /* These are the only firmware capabilities independently observed so far. */
    *candidate = (esp8266_profile_candidate_t){
        .profile = match, .observed = { .known = observed, .supported = observed }
    };
    return ESP8266_OK;
}

/* =========================================================================
 * Internal T08C5: final RX evidence and session publication
 * ========================================================================= */

static bool esp8266_commit_due(const esp8266_handle_t *h, esp8266_time_t now)
{
    return esp8266_pending_due(now, esp8266_probe_start_owner(h) ?
        h->start_deadline_ms : h->recovery.deadline_ms, true);
}

/* Optional ATE0 is sent only after exact identity qualification. Retain the
 * GMR transcript and its owner until the final clean session commit. */
static esp8266_at_probe_result_t esp8266_bootstrap_echo_step(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_time_t now
)
{
    esp8266_at_probe_result_t out = {.status = ESP8266_PENDING};
    esp8266_recovery_context_t *r = &h->recovery;
    esp8266_parser_context_t *p = &h->parser;
    if (r->echo_probe_phase == ESP8266_AT_PROBE_IDLE) {
        esp8266_profile_candidate_t candidate = {0};
        out.status = esp8266_bootstrap_profile_match(h, now, &candidate);
        if (out.status != ESP8266_OK) {
            goto failed;
        }
        if (candidate.profile->family != ESP8266_FIRMWARE_ESP_AT ||
            candidate.profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3) {
            out.status = ESP8266_ERROR_UNSUPPORTED;
            goto failed;
        }
        if (p->chunk_offset != p->chunk_length) {
            out.status = ESP8266_ERROR_PROTOCOL;
            goto failed;
        }
        r->physical_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.tx_ms);
        r->echo_probe_phase = ESP8266_AT_PROBE_TX;
        out.status = ESP8266_PENDING;
        return out;
    }
    const bool transmitting = r->echo_probe_phase == ESP8266_AT_PROBE_TX;
    if ((!transmitting && r->echo_probe_phase != ESP8266_AT_PROBE_WAIT) ||
        (transmitting && r->echo_probe_offset >= sizeof(esp8266_probe_ate0)) ||
        (!transmitting && r->echo_probe_offset != sizeof(esp8266_probe_ate0)) ||
        p->state != ESP8266_PARSER_TEXT || p->frame_deadline_valid ||
        p->header_quoted || p->frame_remaining) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        goto failed;
    }
    return esp8266_bootstrap_probe_step(h, budget->max_rx_bytes,
        budget->max_tx_bytes, ESP8266_PROBE_ATE0);

failed:
    r->echo_probe_phase = ESP8266_AT_PROBE_FAILED;
    return out;
}

/* No fallible operation between the final admission sample and publication. */
static void esp8266_commit_publish(
    esp8266_handle_t *h, const esp8266_profile_candidate_t *candidate,
    esp8266_time_t now, bool allow_event
)
{
    const esp8266_state_t previous = h->state;
#if ESP8266_ENABLE_TCP_SERVER
    /* Defensive: a new epoch cannot silently abandon an admitted parent. */
    esp8266_server_session_lost(h, ESP8266_ERROR_SYNC_LOST);
#endif
#if ESP8266_ENABLE_NETWORK
    esp8266_initialize_connections(&h->config.network);
    h->network = (esp8266_network_context_t){0};
#endif
#if ESP8266_ENABLE_WIFI
    h->wifi = (esp8266_wifi_context_t){0};
#endif
    h->profile = candidate->profile;
    h->firmware = h->recovery.gmr.info;
    h->firmware_caps = candidate->observed;
    ++h->session_id;
    h->recovery = (esp8266_recovery_context_t){0};
    h->parser = (esp8266_parser_context_t){.state = ESP8266_PARSER_TEXT};
    h->start_phase = ESP8266_START_FINISHED;
    h->start_deadline_ms = 0u;
#if ESP8266_ENABLE_AUTO_RECOVERY
    h->auto_recovery_due_valid = false;
    h->auto_recovery_wait_result = false;
    h->auto_recovery_due_ms = 0u;
#endif
    h->fault.latched = false;
    h->last_error = ESP8266_OK;
    h->last_process_ms = now;
    h->synchronized = true;
    h->state = ESP8266_STATE_READY;
    esp8266_state_notify_budgeted(h, previous, now, allow_event);
}

static esp8266_at_probe_result_t esp8266_bootstrap_commit_step_impl(
    esp8266_handle_t *h, size_t max_rx, bool allow_event
)
{
    esp8266_at_probe_result_t out = {.status = ESP8266_ERROR_INVALID_ARG};
    if (!h) {
        return out;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        out.status = ESP8266_ERROR_NOT_INITIALIZED;
        return out;
    }
    if (!h->port || (h->state != ESP8266_STATE_PROBING &&
        h->state != ESP8266_STATE_RECOVERING)) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        return out;
    }
    if (h->session_id == UINT32_MAX) {
        out.status = ESP8266_ERROR_ID_EXHAUSTED;
        return out;
    }
    if (!h->port->required.now_ms || !h->port->required.read_rx) {
        out.status = ESP8266_ERROR_PORT;
        return out;
    }
    if (!h->config.workspace.rx_chunk.data || !h->config.workspace.rx_chunk.capacity) {
        out.status = ESP8266_ERROR_INVALID_CONFIG;
        return out;
    }
#if ESP8266_ENABLE_NETWORK
    if (!esp8266_network_valid(&h->config)) {
        out.status = ESP8266_ERROR_INVALID_CONFIG;
        return out;
    }
#endif
    const esp8266_port_t *port = h->port;
    esp8266_time_t now = port->required.now_ms(port->context);
    esp8266_profile_candidate_t candidate = {0};
    out.status = esp8266_bootstrap_profile_match(h, now, &candidate);
    if (out.status != ESP8266_OK) {
        return out;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_commit_due(h, now)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        return out;
    }

    /* Even with a retained tail, observe sticky RX faults before rejecting it. */
    const bool retained = h->parser.chunk_offset != h->parser.chunk_length;
    const esp8266_io_rx_result_t rx = esp8266_io_rx(h, max_rx ? 1u : 0u);
    out.rx_copied = rx.count;
    out.uart_faults = rx.faults;
    out.status = rx.status;
    if (rx.status != ESP8266_OK && rx.status != ESP8266_ERROR_BUSY) {
        return out;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_commit_due(h, now)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        return out;
    }
    if (retained || rx.count) {
        out.status = ESP8266_ERROR_PROTOCOL;
        return out;
    }
    if (rx.status == ESP8266_ERROR_BUSY) {
        return out;
    }
    if (!max_rx) {
        out.status = ESP8266_PENDING;
        return out;
    }

    if (h->config.disable_command_echo &&
        h->recovery.echo_probe_phase != ESP8266_AT_PROBE_DONE) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        return out;
    }

    /* Logical commit point: complete evidence, sampled before bounded publication. */
    esp8266_commit_publish(h, &candidate, now, allow_event);
    out.status = ESP8266_OK;
    return out;
}

esp8266_at_probe_result_t esp8266_bootstrap_commit_step(
    esp8266_handle_t *h, size_t max_rx
)
{
    return esp8266_bootstrap_commit_step_impl(h, max_rx, true);
}

/* =========================================================================
 * T08C6A: cooperative bootstrap executor (one bounded stage per pass)
 * ========================================================================= */

static esp8266_fault_observation_t esp8266_bootstrap_observation(
    esp8266_at_probe_result_t result
)
{
    esp8266_fault_observation_t observation = {
        .uart_faults = result.uart_faults,
        .status = result.status,
        .source = ESP8266_ERROR_SOURCE_RECOVERY
    };
    if (result.uart_faults || result.status == ESP8266_ERROR_UART) {
        observation.source = ESP8266_ERROR_SOURCE_UART;
    } else if (result.status == ESP8266_ERROR_PARSER) {
        observation.source = ESP8266_ERROR_SOURCE_PARSER;
    }
    /* Admission/identity errors are not valid operational fault enum values. */
    if (!esp8266_fault_observation_valid(&observation)) {
        observation.status = ESP8266_ERROR_RECOVERY_FAILED;
    }
    return observation;
}

static esp8266_status_t esp8266_bootstrap_fault(
    esp8266_handle_t *h, esp8266_at_probe_result_t result,
    esp8266_time_t now, bool allow_event
)
{
    const esp8266_fault_observation_t observation = esp8266_bootstrap_observation(result);
    const esp8266_status_t contained = esp8266_fault_latch_impl(
        h, &observation, now, allow_event);
    return contained == ESP8266_OK ? result.status : contained;
}


#if ESP8266_ENABLE_SOFTWARE_RESET
/* T08C6C: never transmit AT+RST without a current admitted command boundary. */
static esp8266_at_probe_result_t esp8266_software_reset_step(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_time_t now
)
{
    static const uint8_t command[] = {'A', 'T', '+', 'R', 'S', 'T', '\r', '\n'};
    esp8266_at_probe_result_t out = {.status = ESP8266_PENDING};
    esp8266_recovery_context_t *r = &h->recovery;
    const esp8266_port_t *port = h->port;
    if (!esp8266_software_port_valid(port) || !esp8266_software_profile_valid(h)) {
        out.status = ESP8266_ERROR_UNSUPPORTED;
        return out;
    }
    if (h->state != ESP8266_STATE_RECOVERING || h->synchronized ||
        !h->session_id || h->fault.latched || !r->deadline_valid ||
        h->start_phase != ESP8266_START_FINISHED ||
        h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE ||
        r->physical_phase != ESP8266_PHYSICAL_IDLE ||
        r->boot_phase != ESP8266_BOOT_IDLE) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        return out;
    }
    if (esp8266_pending_due(now, r->deadline_ms, true) ||
        (r->software_phase != ESP8266_SOFT_RESET_IDLE &&
         esp8266_pending_due(now, r->physical_deadline_ms, true))) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (r->software_phase == ESP8266_SOFT_RESET_RETIRE_TX) {
        if (r->software_offset != sizeof(command) || h->parser.state != ESP8266_PARSER_LOST) {
            out.status = ESP8266_ERROR_INVALID_STATE;
            goto failed;
        }
        out.status = esp8266_io_tx_quiesce(h);
        now = port->required.now_ms(port->context);
        if (out.status == ESP8266_OK || out.status == ESP8266_ERROR_BUSY) {
            if (esp8266_pending_due(now, r->deadline_ms, true) ||
                esp8266_pending_due(now, r->physical_deadline_ms, true)) {
                out.status = ESP8266_ERROR_TIMEOUT;
                goto failed;
            }
            if (out.status == ESP8266_OK) {
                r->software_phase = ESP8266_SOFT_RESET_DONE;
                out.status = ESP8266_PENDING;
            }
            return out;
        }
        goto failed;
    }
    if (h->parser.state != ESP8266_PARSER_TEXT || h->parser.line_length ||
        h->parser.cr_pending || h->parser.header_quoted ||
        h->parser.chunk_offset != h->parser.chunk_length ||
        h->parser.frame_remaining || h->parser.frame_deadline_valid ||
        r->software_offset >= sizeof(command) ||
        r->software_echo_offset > r->software_offset ||
        (r->software_phase != ESP8266_SOFT_RESET_TX && r->software_echo_offset) ||
        (r->software_phase != ESP8266_SOFT_RESET_TX && h->tx_quiescence_required)) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        goto failed;
    }
    if (r->software_phase == ESP8266_SOFT_RESET_IDLE) {
        if (!esp8266_interval_valid(h->config.timeouts.tx_ms, true)) {
            out.status = ESP8266_ERROR_INVALID_CONFIG;
            goto failed;
        }
        r->physical_deadline_ms = (esp8266_time_t)(now + h->config.timeouts.tx_ms);
        r->software_phase = ESP8266_SOFT_RESET_ARM;
        return out;
    }
    if (r->software_phase != ESP8266_SOFT_RESET_ARM &&
        r->software_phase != ESP8266_SOFT_RESET_TX) {
        out.status = ESP8266_ERROR_INVALID_STATE;
        goto failed;
    }

    /* Before full reset TX only the accepted, in-order echo prefix is owned.
     * Leave the unread suffix and boot traffic to the armed backend. */
    const esp8266_io_rx_result_t rx = esp8266_io_rx(h, budget->max_rx_bytes ? 1u : 0u);
    out.rx_copied = rx.count;
    out.uart_faults = rx.faults;
    if (rx.status != ESP8266_OK && rx.status != ESP8266_ERROR_BUSY) {
        out.status = rx.status;
        goto failed;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_pending_due(now, r->deadline_ms, true) ||
        esp8266_pending_due(now, r->physical_deadline_ms, true)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (rx.count) {
        if (r->software_phase != ESP8266_SOFT_RESET_TX ||
            r->software_echo_offset >= r->software_offset ||
            h->config.workspace.rx_chunk.data[0] != command[r->software_echo_offset]) {
            out.status = ESP8266_ERROR_PROTOCOL;
            goto failed;
        }
        ++r->software_echo_offset;
        h->parser.chunk_offset = h->parser.chunk_length;
        out.rx_consumed = 1u;
        return out;
    }
    if (rx.status == ESP8266_ERROR_BUSY || !budget->max_rx_bytes) {
        out.status = rx.status == ESP8266_ERROR_BUSY ? ESP8266_ERROR_BUSY : ESP8266_PENDING;
        return out;
    }
    if (r->software_phase == ESP8266_SOFT_RESET_ARM) {
        const esp8266_io_status_t armed = port->optional.prepare_software_reset(port->context);
        now = port->required.now_ms(port->context);
        if (armed != ESP8266_IO_OK && armed != ESP8266_IO_BUSY) {
            out.status = ESP8266_ERROR_PORT;
            goto failed;
        }
        if (esp8266_pending_due(now, r->deadline_ms, true) ||
            esp8266_pending_due(now, r->physical_deadline_ms, true)) {
            out.status = ESP8266_ERROR_TIMEOUT;
            goto failed;
        }
        if (armed == ESP8266_IO_OK) {
            r->software_phase = ESP8266_SOFT_RESET_TX;
        } else {
            out.status = ESP8266_ERROR_BUSY;
        }
        return out;
    }
    if (!budget->max_tx_bytes) {
        return out;
    }
    const esp8266_const_buffer_t suffix = {
        command + r->software_offset, sizeof(command) - r->software_offset
    };
    const esp8266_io_tx_result_t tx = esp8266_io_tx(h, &suffix, budget->max_tx_bytes, false);
    out.tx_accepted = tx.accepted;
    r->software_offset = (uint8_t)(r->software_offset + tx.accepted);
    if (h->tx_quiescence_required && !r->attempt) {
        r->attempt = 1u;
    }
    if (tx.status != ESP8266_OK && tx.status != ESP8266_ERROR_BUSY) {
        out.status = tx.status;
        goto failed;
    }
    now = port->required.now_ms(port->context);
    if (esp8266_pending_due(now, r->deadline_ms, true) ||
        esp8266_pending_due(now, r->physical_deadline_ms, true)) {
        out.status = ESP8266_ERROR_TIMEOUT;
        goto failed;
    }
    if (r->software_offset == sizeof(command)) {
        /* Do not flush RX: reset response and early boot may already be buffered. */
        h->parser = (esp8266_parser_context_t){.state = ESP8266_PARSER_LOST};
        r->software_phase = ESP8266_SOFT_RESET_RETIRE_TX;
    }
    out.status = tx.status == ESP8266_ERROR_BUSY ? ESP8266_ERROR_BUSY : ESP8266_PENDING;
    return out;

failed:
    r->software_phase = ESP8266_SOFT_RESET_FAILED;
    return out;
}

#endif

/* T08C6D1: abort request acceptance is not evidence of TX retirement.
 * The caller owns the admission deadline and rechecks it after every callback. */
static esp8266_status_t esp8266_recovery_retire_step(
    esp8266_handle_t *h, esp8266_time_t now
)
{
    esp8266_recovery_context_t *r = &h->recovery;
    if (r->retire_phase == ESP8266_RETIRE_ABORT) {
        const esp8266_status_t status = esp8266_recovery_tx_step(h, now, true);
        if (status == ESP8266_PENDING) {
            r->retire_phase = ESP8266_RETIRE_ABORT_ACCEPTED;
        } else if (status == ESP8266_ERROR_BUSY) {
            r->retire_phase = ESP8266_RETIRE_QUERY;
        }
        return status;
    }
    if (r->retire_phase != ESP8266_RETIRE_QUERY &&
        r->retire_phase != ESP8266_RETIRE_ABORT_ACCEPTED) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_status_t status = esp8266_recovery_tx_step(h, now, false);
    if (status == ESP8266_ERROR_BUSY && r->retire_phase == ESP8266_RETIRE_QUERY &&
        (h->port->capabilities & ESP8266_HW_ABORT)) {
        r->retire_phase = ESP8266_RETIRE_ABORT;
    }
    return status;
}

/* T08C6D2: only a manual admission may retry. Configuration and port
 * failures are not transient evidence; never retry a held/unknown actuator. */
static bool esp8266_recovery_retry(
    esp8266_handle_t *h, esp8266_at_probe_result_t result, esp8266_time_t now
)
{
    esp8266_recovery_context_t *r = &h->recovery;
    const esp8266_recovery_config_t *policy = &h->config.recovery;
    if (h->state != ESP8266_STATE_RECOVERING ||
        esp8266_probe_start_owner(h) || !r->deadline_valid || r->retry_wait ||
        !r->attempt || r->attempt >= policy->max_attempts ||
        h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE ||
        h->synchronized || !policy->methods || r->method_index >= policy->method_count ||
        (r->physical_phase != ESP8266_PHYSICAL_IDLE &&
         r->physical_phase != ESP8266_PHYSICAL_DONE) ||
        esp8266_pending_due(now, r->deadline_ms, true)) {
        return false;
    }
    switch (result.status) {
    case ESP8266_ERROR_TIMEOUT:
    case ESP8266_ERROR_UART:
    case ESP8266_ERROR_DATA_LOSS:
    case ESP8266_ERROR_PARSER:
    case ESP8266_ERROR_PROTOCOL:
    case ESP8266_ERROR_SYNC_LOST:
        break;
    default:
        return false;
    }
    const uint32_t remaining = (uint32_t)(r->deadline_ms - now);
    if (policy->backoff_ms >= remaining) {
        return false;
    }

    /* Scan at most one full list, beginning after the failed method.
     * A single physical method may repeat; software may never be replayed. */
    size_t index = r->method_index;
    bool found = false;
    for (size_t n = 0u; n < policy->method_count; ++n) {
        index = index == policy->method_count - 1u ? 0u : index + 1u;
        const esp8266_recovery_method_t method = policy->methods[index];
        if (method != ESP8266_RECOVERY_SOFTWARE &&
            esp8266_recovery_method_valid(method, h->port)) {
            found = true;
            break;
        }
    }
    if (!found) {
        return false;
    }
    const esp8266_fault_observation_t observation = esp8266_bootstrap_observation(result);
    esp8266_fault_capture(h, &observation, now);
    /* Quarantine old parser data; the next physical epoch must retire backend RX.
     * Preserve TX uncertainty, first cause, session, and all public history. */
    esp8266_terminal_invalidate(h, now);
    h->parser = (esp8266_parser_context_t){.state = ESP8266_PARSER_LOST};
#if ESP8266_ENABLE_WIFI
    h->wifi = (esp8266_wifi_context_t){0};
#endif
#if ESP8266_ENABLE_NETWORK
    h->network = (esp8266_network_context_t){0};
#endif
    const esp8266_time_t deadline = r->deadline_ms;
    const uint8_t attempt = (uint8_t)(r->attempt + 1u);
    *r = (esp8266_recovery_context_t){
        .method_index = index, .deadline_ms = deadline, .deadline_valid = true,
        .physical_deadline_ms = (esp8266_time_t)(now + policy->backoff_ms),
        .attempt = attempt, .retry_wait = true
    };
    return true;
}

static esp8266_at_probe_result_t esp8266_bootstrap_execute(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_time_t now
)
{
    esp8266_at_probe_result_t result = {.status = ESP8266_PENDING};
    esp8266_recovery_context_t *r = &h->recovery;
    if (h->state == ESP8266_STATE_RECOVERING && r->retry_wait) {
        if (esp8266_commit_due(h, now)) {
            result.status = ESP8266_ERROR_TIMEOUT;
        } else if (esp8266_pending_due(now, r->physical_deadline_ms, true)) {
            r->retry_wait = false;
        }
        return result;
    }
    if (h->state == ESP8266_STATE_RECOVERING &&
        r->boot_phase != ESP8266_BOOT_QUALIFIED) {
        if (!h->config.recovery.methods ||
            r->method_index >= h->config.recovery.method_count) {
            result.status = ESP8266_ERROR_INVALID_STATE;
            return result;
        }
        const bool software = h->config.recovery.methods[r->method_index] == ESP8266_RECOVERY_SOFTWARE;
#if ESP8266_ENABLE_SOFTWARE_RESET
        if (software && r->software_phase != ESP8266_SOFT_RESET_DONE) {
            return esp8266_software_reset_step(h, budget, now);
        }
#else
        if (software) {
            result.status = ESP8266_ERROR_UNSUPPORTED;
            return result;
        }
#endif
        const bool boot_wait = esp8266_reset_boundary_done(r) &&
            r->boot_phase == ESP8266_BOOT_WAIT;
        const esp8266_time_t boot_deadline = r->physical_deadline_ms;
        if (software) {
            result.status = esp8266_recovery_boot_step(h, now);
        } else if (r->physical_phase == ESP8266_PHYSICAL_IDLE && h->tx_quiescence_required) {
            result.status = esp8266_recovery_retire_step(h, now);
        } else if (r->physical_phase != ESP8266_PHYSICAL_DONE) {
            result.status = esp8266_recovery_physical_step(h, now);
        } else {
            result.status = esp8266_recovery_boot_step(h, now);
        }
        if (result.status == ESP8266_OK || result.status == ESP8266_PENDING ||
            result.status == ESP8266_ERROR_BUSY) {
            /* A callback that crosses a deadline cannot authorize another stage. */
            const esp8266_time_t after = h->port->required.now_ms(h->port->context);
            if (esp8266_commit_due(h, after) ||
                (boot_wait && esp8266_pending_due(after, boot_deadline, true))) {
                if (boot_wait) {
                    r->boot_phase = ESP8266_BOOT_FAILED;
                }
                result.status = ESP8266_ERROR_TIMEOUT;
            }
        }
        return result;
    }
    if (r->at_probe_phase != ESP8266_AT_PROBE_DONE) {
        return esp8266_bootstrap_at_step(h, budget->max_rx_bytes, budget->max_tx_bytes);
    }
    if (r->gmr_probe_phase != ESP8266_AT_PROBE_DONE) {
        return esp8266_bootstrap_gmr_step(h, budget->max_rx_bytes, budget->max_tx_bytes);
    }
    if (h->config.disable_command_echo && r->echo_probe_phase != ESP8266_AT_PROBE_DONE) {
        return esp8266_bootstrap_echo_step(h, budget, now);
    }
    return esp8266_bootstrap_commit_step_impl(h, budget->max_rx_bytes,
                                               budget->max_events != 0u);
}


/* T08C6B: READY text/transaction executor. No unqualified binary routing. */
static esp8266_status_t esp8266_ready_fault(
    esp8266_handle_t *h,
    esp8266_fault_observation_t *observation,
    esp8266_time_t now
)
{
    const esp8266_status_t status = observation->status;
    if (!esp8266_fault_observation_valid(observation)) {
        observation->status = ESP8266_ERROR_PROTOCOL;
    }
    const esp8266_status_t contained = esp8266_fault_latch(h, observation, now);
    return contained == ESP8266_OK ? status : contained;
}

static esp8266_status_t esp8266_ready_stop(
    esp8266_handle_t *h, esp8266_time_t now
)
{
    if (h->terminal.state != ESP8266_MAILBOX_RESERVED) {
        return ESP8266_PENDING;
    }
    return esp8266_transaction_stop_step(h, now);
}

static esp8266_response_policy_t esp8266_ready_policy(const esp8266_handle_t *h)
{
    esp8266_response_policy_t policy = {.grammar = h->profile->grammar};
#if ESP8266_ENABLE_NETWORK
    policy.connection_mode_known = h->network.mode == ESP8266_CONNECTION_MODE_SINGLE ||
        h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE;
    policy.multiple = h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE;
    if (h->profile->limits.max_connections) {
        policy.max_link_id = (esp8266_link_id_t)(h->profile->limits.max_connections - 1u);
    } else {
        policy.connection_mode_known = false;
    }
#endif
    return policy;
}

static bool esp8266_ready_echo(const esp8266_transaction_context_t *t,
                               const esp8266_const_buffer_t *line)
{
    if (!t->command.command.data || !t->command.command.length ||
        line->length != t->command.command.length) {
        return false;
    }
    for (size_t i = 0u; i < line->length; ++i) {
        if (line->data[i] != t->command.command.data[i]) {
            return false;
        }
    }
    return true;
}

/* Response storage is optional; never silently truncate supplied storage. */
static esp8266_status_t esp8266_ready_information(
    esp8266_transaction_context_t *t, const esp8266_const_buffer_t *line
)
{
    const esp8266_buffer_t *b = &t->command.response;
    if (!b->capacity) {
        return ESP8266_PENDING;
    }
    if (!b->data || t->response_length > b->capacity ||
        b->capacity - t->response_length < 2u ||
        line->length > b->capacity - t->response_length - 2u) {
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    for (size_t i = 0u; i < line->length; ++i) {
        b->data[t->response_length++] = line->data[i];
    }
    b->data[t->response_length++] = (uint8_t)'\r';
    b->data[t->response_length++] = (uint8_t)'\n';
    return ESP8266_PENDING;
}


#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
/* Quoted IPv4 decoder shared by interface and DNS queries. */
static bool esp8266_wifi_parse_ipv4_field(const esp8266_const_buffer_t *line,
                                          size_t *at, esp8266_ipv4_t *out,
                                          bool quoted)
{
    size_t p = *at;
    if (p == line->length || (quoted && line->data[p++] != '"')) {
        return false;
    }
    esp8266_ipv4_t ip = {0};
    for (size_t i = 0u; i < sizeof(ip.bytes); ++i) {
        unsigned int n = 0u;
        size_t digits = 0u;
        while (p < line->length && line->data[p] >= '0' && line->data[p] <= '9') {
            n = n * 10u + (unsigned int)(line->data[p++] - '0');
            if (++digits > 3u || n > 255u) {
                return false;
            }
        }
        if (!digits || ((i != 3u || quoted) &&
            (p == line->length || line->data[p++] != (i == 3u ? '"' : '.')))) {
            return false;
        }
        ip.bytes[i] = (uint8_t)n;
    }
    *out = ip;
    *at = p;
    return true;
}

static bool esp8266_wifi_parse_ipv4(const esp8266_const_buffer_t *line,
                                    size_t *at, esp8266_ipv4_t *out)
{
    return esp8266_wifi_parse_ipv4_field(line, at, out, true);
}

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
/* The documented query returns exactly one decimal mask in 0..3. */
static bool esp8266_wifi_dhcp_line(esp8266_transaction_context_t *t,
                                   const esp8266_const_buffer_t *line)
{
    const size_t n = sizeof("+CWDHCP:") - 1u;
    if (t->dhcp_candidate || line->length != n + 1u) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, n};
    if (!esp8266_submit_equals(&prefix, "+CWDHCP:") ||
        line->data[n] < '0' || line->data[n] > '3') {
        return false;
    }
    t->dhcp_candidate = (uint8_t)(line->data[n] - '0' + 1);
    return true;
}

/* Exactly one pool record; the active subnet must already be qualified.
 * ESP-AT documents the fields but does not specify response IP quoting. */
static bool esp8266_wifi_pool_line(esp8266_handle_t *h,
                                   const esp8266_const_buffer_t *line)
{
    esp8266_transaction_context_t *t = &h->transaction;
    size_t at = sizeof("+CWDHCPS:") - 1u;
    if (t->dhcp_pool_candidate.enabled || line->length <= at) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, at};
    if (!esp8266_submit_equals(&prefix, "+CWDHCPS:")) {
        return false;
    }
    uint32_t minutes = 0u;
    size_t digits = 0u;
    while (at < line->length && line->data[at] >= '0' && line->data[at] <= '9') {
        minutes = minutes * 10u + (uint32_t)(line->data[at++] - '0');
        if (++digits > 4u || minutes > 2880u) {
            return false;
        }
    }
    if (!minutes || at == line->length || line->data[at++] != ',' ||
        at == line->length) {
        return false;
    }
    esp8266_dhcp_server_config_t pool = {.lease_time_s = minutes * 60u, .enabled = true};
    const bool quoted = line->data[at] == '"';
    if (!esp8266_wifi_parse_ipv4_field(line, &at, &pool.start_address, quoted) ||
        at == line->length || line->data[at++] != ',' ||
        !esp8266_wifi_parse_ipv4_field(line, &at, &pool.end_address, quoted) ||
        at != line->length || !h->wifi.ap_ipv4_known ||
        !h->wifi.ap_dhcp_known || !h->wifi.ap_dhcp_enabled ||
        !esp8266_wifi_lease_valid(&h->wifi.ap_ipv4, &pool)) {
        return false;
    }
    t->dhcp_pool_candidate = pool;
    return true;
}
#endif

/* Strict IPv4-only interface query: exactly one value for each documented IPv4 field. */
static bool esp8266_wifi_ipv4_line(esp8266_transaction_context_t *t,
                                      const esp8266_const_buffer_t *line)
{
#if ESP8266_ENABLE_WIFI_AP
    static const char *const ap[] = {"+CIPAP:ip:", "+CIPAP:gateway:", "+CIPAP:netmask:"};
#endif
#if ESP8266_ENABLE_WIFI_STA
    static const char *const sta[] = {"+CIPSTA:ip:", "+CIPSTA:gateway:", "+CIPSTA:netmask:"};
#endif
    const char *const *prefixes =
#if ESP8266_ENABLE_WIFI_AP
        t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4 ? ap :
#endif
#if ESP8266_ENABLE_WIFI_STA
        t->wifi_observation == ESP8266_WIFI_OBS_STA_IPV4 ? sta :
#endif
        NULL;
    if (!prefixes) {
        return false;
    }
    esp8266_ipv4_t *const values[] = {&t->ipv4_candidate.address,
        &t->ipv4_candidate.gateway, &t->ipv4_candidate.netmask};
    for (size_t field = 0u; field < 3u; ++field) {
        const char *prefix = prefixes[field];
        size_t at = 0u;
        while (at < line->length && prefix[at] && line->data[at] == (uint8_t)prefix[at]) {
            ++at;
        }
        if (prefix[at]) {
            continue;
        }
        const uint8_t bit = (uint8_t)(1u << field);
        if (t->ipv4_seen & bit) {
            return false;
        }
        esp8266_ipv4_t ip;
        if (!esp8266_wifi_parse_ipv4(line, &at, &ip) || at != line->length) {
            return false;
        }
        *values[field] = ip;
        t->ipv4_seen |= bit;
        return true;
    }
    return false;
}

static bool esp8266_wifi_ipv4_complete(const esp8266_transaction_context_t *t)
{
    const esp8266_static_ipv4_config_t *ip = &t->ipv4_candidate;
    const uint32_t mask = esp8266_wifi_ipv4_word(&ip->netmask);
    const uint32_t host = UINT32_MAX ^ mask;
    const uint32_t ap = esp8266_wifi_ipv4_word(&ip->address);
    const uint32_t gw = esp8266_wifi_ipv4_word(&ip->gateway);
    return !t->ipv4_conflict && t->ipv4_seen == 7u && mask && host >= UINT32_C(3) &&
        !(host & (host + UINT32_C(1))) && esp8266_wifi_ipv4_unicast(&ip->address) &&
        (ap & host) && (ap & host) != host && (gw == 0u ||
        (esp8266_wifi_ipv4_unicast(&ip->gateway) && (ap & mask) == (gw & mask) &&
         (gw & host) && (gw & host) != host)) &&
        (t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4 || gw != ap);
}

static bool esp8266_wifi_mac_nibble(uint8_t byte, uint8_t *value)
{
    if (byte >= '0' && byte <= '9') {
        *value = (uint8_t)(byte - '0');
    } else if (byte >= 'a' && byte <= 'f') {
        *value = (uint8_t)(byte - 'a' + 10);
    } else if (byte >= 'A' && byte <= 'F') {
        *value = (uint8_t)(byte - 'A' + 10);
    } else {
        return false;
    }
    return true;
}

/* Decode exactly six hexadecimal octets, optionally quoted. */
static bool esp8266_wifi_parse_mac(const esp8266_const_buffer_t *field,
                                   esp8266_mac_t *out)
{
    const bool quoted = field->length == 19u;
    if ((field->length != 17u && !quoted) ||
        (quoted && (field->data[0] != '"' || field->data[18] != '"'))) {
        return false;
    }
    size_t at = quoted ? 1u : 0u;
    esp8266_mac_t mac = {0};
    uint8_t nonzero = 0u;
    for (size_t i = 0u; i < sizeof(mac.bytes); ++i) {
        uint8_t high, low;
        if ((i && field->data[at++] != ':') ||
            !esp8266_wifi_mac_nibble(field->data[at++], &high) ||
            !esp8266_wifi_mac_nibble(field->data[at++], &low)) {
            return false;
        }
        mac.bytes[i] = (uint8_t)((high << 4) | low);
        nonzero |= mac.bytes[i];
    }
    if (!nonzero || (mac.bytes[0] & 1u)) {
        return false;
    }
    *out = mac;
    return true;
}

/* Exactly one quoted, six-octet unicast interface address. */
static bool esp8266_wifi_mac_line(esp8266_transaction_context_t *t,
                                  const esp8266_const_buffer_t *line)
{
    const char *prefix =
#if ESP8266_ENABLE_WIFI_AP
        t->wifi_observation == ESP8266_WIFI_OBS_AP_MAC ? "+CIPAPMAC:" :
#endif
#if ESP8266_ENABLE_WIFI_STA
        t->wifi_observation == ESP8266_WIFI_OBS_STA_MAC ? "+CIPSTAMAC:" :
#endif
        NULL;
    if (!prefix) {
        return false;
    }
    size_t at = 0u;
    while (at < line->length && prefix[at] && line->data[at] == (uint8_t)prefix[at]) {
        ++at;
    }
    if (prefix[at] || t->mac_seen || line->length - at != 19u) {
        return false;
    }
    const esp8266_const_buffer_t field = {line->data + at, line->length - at};
    if (!esp8266_wifi_parse_mac(&field, &t->mac_candidate)) {
        return false;
    }
    t->mac_seen = true;
    return true;
}

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
/* CWLIF reports DHCP-visible addresses, not a complete association census. */
static bool esp8266_wifi_station_parse(const esp8266_const_buffer_t *line,
                                       esp8266_dhcp_station_t *station)
{
    size_t at = sizeof("+CWLIF:") - 1u;
    if (line->length <= at) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, at};
    esp8266_dhcp_station_t candidate = {0};
    if (!esp8266_submit_equals(&prefix, "+CWLIF:") ||
        !esp8266_wifi_parse_ipv4_field(line, &at, &candidate.address,
                                      line->data[at] == '"') ||
        !esp8266_wifi_ipv4_unicast(&candidate.address) ||
        at == line->length || line->data[at++] != ',') {
        return false;
    }
    const esp8266_const_buffer_t field = {line->data + at, line->length - at};
    if (!esp8266_wifi_parse_mac(&field, &candidate.mac)) {
        return false;
    }
    *station = candidate;
    return true;
}

esp8266_status_t esp8266_wifi_station_next(
    const esp8266_const_buffer_t *response, size_t *offset,
    esp8266_dhcp_station_t *station)
{
    if (!response || !offset || !station || *offset > response->length ||
        (response->length && !response->data)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (*offset == response->length) {
        return ESP8266_ERROR_NO_DATA;
    }
    size_t end = *offset;
    while (end < response->length && response->data[end] != '\r') {
        ++end;
    }
    if (response->length - end < 2u || response->data[end + 1u] != '\n') {
        return ESP8266_ERROR_PROTOCOL;
    }
    const esp8266_const_buffer_t line = {response->data + *offset, end - *offset};
    if (!esp8266_wifi_station_parse(&line, station)) {
        return ESP8266_ERROR_PROTOCOL;
    }
    *offset = end + 2u;
    return ESP8266_OK;
}

static esp8266_status_t esp8266_wifi_station_line(esp8266_transaction_context_t *t,
                                                  const esp8266_const_buffer_t *line)
{
    esp8266_dhcp_station_t station;
    if (!esp8266_wifi_station_parse(line, &station)) {
        return ESP8266_ERROR_PROTOCOL;
    }
    if (!t->scan_truncated) {
        const esp8266_status_t status = esp8266_ready_information(t, line);
        if (status == ESP8266_ERROR_BUFFER_OVERFLOW) {
            t->scan_truncated = true;
        } else {
            return status;
        }
    }
    return ESP8266_PENDING;
}
#endif

#if ESP8266_ENABLE_WIFI_STA
static bool esp8266_wifi_hostname_line(esp8266_transaction_context_t *t,
                                        const esp8266_const_buffer_t *line)
{
    const size_t prefix_length = sizeof("+CWHOSTNAME:") - 1u;
    if (t->hostname_candidate.length || line->length <= prefix_length) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, prefix_length};
    if (!esp8266_submit_equals(&prefix, "+CWHOSTNAME:")) {
        return false;
    }
    esp8266_const_buffer_t name = {line->data + prefix_length, line->length - prefix_length};
    if (name.length >= 2u && name.data[0] == '"' && name.data[name.length - 1u] == '"') {
        ++name.data;
        name.length -= 2u;
    }
    if (!esp8266_wifi_hostname_valid(&name)) {
        return false;
    }
    esp8266_build_copy(t->hostname_candidate.bytes, name.data, name.length);
    t->hostname_candidate.length = name.length;
    return true;
}

#if ESP8266_ENABLE_DNS
static bool esp8266_wifi_dns_line(esp8266_transaction_context_t *t,
                                   const esp8266_const_buffer_t *line)
{
    size_t at = sizeof("+CIPDNS:") - 1u;
    if (t->dns_seen || line->length <= at) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, at};
    if (!esp8266_submit_equals(&prefix, "+CIPDNS:") ||
        (line->data[at] != '0' && line->data[at] != '1')) {
        return false;
    }
    esp8266_dns_config_t result = {.manual = line->data[at++] == '1'};
    while (at < line->length) {
        if (result.server_count == 3u || line->data[at++] != ',' ||
            !esp8266_wifi_parse_ipv4(line, &at, &result.servers[result.server_count]) ||
            !esp8266_wifi_ipv4_unicast(&result.servers[result.server_count])) {
            return false;
        }
        ++result.server_count;
    }
    /* Query is an observation: auto mode can report DHCP-provided addresses. */
    t->dns_candidate = result;
    t->dns_seen = true;
    return true;
}
#endif
#endif
#endif

#if ESP8266_ENABLE_WIFI_SCAN
/* All cursor reads are bounded by the current complete line. */
static bool esp8266_scan_byte(const esp8266_const_buffer_t *line, size_t *at, uint8_t byte)
{
    if (*at >= line->length || line->data[*at] != byte) {
        return false;
    }
    ++*at;
    return true;
}

static bool esp8266_scan_uint(const esp8266_const_buffer_t *line, size_t *at,
                              uint32_t maximum, uint32_t *value)
{
    const size_t start = *at;
    uint32_t n = 0u;
    while (*at < line->length) {
        const uint8_t b = line->data[*at];
        if (b < '0' || b > '9') {
            break;
        }
        const uint32_t digit = (uint32_t)(b - '0');
        if (digit > maximum || n > (maximum - digit) / 10u) {
            return false;
        }
        n = n * 10u + digit;
        ++*at;
    }
    *value = n;
    return *at != start;
}

static bool esp8266_scan_hex(const esp8266_const_buffer_t *line, size_t *at, uint8_t *value)
{
    if (*at >= line->length) {
        return false;
    }
    const uint8_t b = line->data[(*at)++];
    if (b >= '0' && b <= '9') {
        *value = (uint8_t)(b - '0');
    } else if (b >= 'a' && b <= 'f') {
        *value = (uint8_t)(b - 'a' + 10);
    } else if (b >= 'A' && b <= 'F') {
        *value = (uint8_t)(b - 'A' + 10);
    } else {
        return false;
    }
    return true;
}

/* Parse exactly the five qualified fields; output is committed only on success. */
static bool esp8266_scan_parse(const esp8266_const_buffer_t *line,
                               esp8266_scan_entry_t *out)
{
    static const esp8266_auth_mode_t auth[] = {
        ESP8266_AUTH_OPEN, ESP8266_AUTH_WEP, ESP8266_AUTH_WPA_PSK, ESP8266_AUTH_WPA2_PSK,
        ESP8266_AUTH_WPA_WPA2_PSK, ESP8266_AUTH_WPA2_ENTERPRISE,
        ESP8266_AUTH_WPA3_PSK, ESP8266_AUTH_WPA2_WPA3_PSK
    };
    const size_t prefix_length = sizeof("+CWLAP:") - 1u;
    if (line->length <= prefix_length) {
        return false;
    }
    const esp8266_const_buffer_t prefix = {line->data, prefix_length};
    if (!esp8266_submit_equals(&prefix, "+CWLAP:")) {
        return false;
    }
    size_t at = prefix_length;
    const bool wrapped = esp8266_scan_byte(line, &at, '(');
    uint32_t n;
    if (!esp8266_scan_uint(line, &at, 7u, &n) ||
        !esp8266_scan_byte(line, &at, ',') || !esp8266_scan_byte(line, &at, '"')) {
        return false;
    }
    esp8266_scan_entry_t entry = {0};
    entry.result.auth_mode = auth[n];
    bool closed = false;
    while (at < line->length) {
        uint8_t b = line->data[at++];
        if (b == '"') {
            closed = true;
            break;
        }
        if (b == '\\') {
            if (at >= line->length) {
                return false;
            }
            b = line->data[at++];
            if (b != '\\' && b != ',' && b != '"') {
                return false;
            }
        }
        if (b < 0x20u || b == 0x7fu || entry.ssid_length == sizeof(entry.ssid)) {
            return false;
        }
        entry.ssid[entry.ssid_length++] = b;
    }
    if (!closed || !esp8266_scan_byte(line, &at, ',')) {
        return false;
    }
    const bool negative = esp8266_scan_byte(line, &at, '-');
    if (!esp8266_scan_uint(line, &at, negative ? 128u : 127u, &n) ||
        !esp8266_scan_byte(line, &at, ',') || !esp8266_scan_byte(line, &at, '"')) {
        return false;
    }
    entry.result.rssi_dbm = negative ? (int16_t)-(int16_t)n : (int16_t)n;
    for (size_t i = 0u; i < sizeof(entry.result.bssid.bytes); ++i) {
        uint8_t high, low;
        if ((i && !esp8266_scan_byte(line, &at, ':')) ||
            !esp8266_scan_hex(line, &at, &high) || !esp8266_scan_hex(line, &at, &low)) {
            return false;
        }
        entry.result.bssid.bytes[i] = (uint8_t)((high << 4) | low);
    }
    if (!esp8266_scan_byte(line, &at, '"') || !esp8266_scan_byte(line, &at, ',') ||
        !esp8266_scan_uint(line, &at, 14u, &n) || !n ||
        (wrapped && !esp8266_scan_byte(line, &at, ')')) || at != line->length) {
        return false;
    }
    entry.result.channel = (uint8_t)n;
    *out = entry;
    return true;
}

esp8266_status_t esp8266_wifi_scan_next(
    const esp8266_const_buffer_t *response, size_t *offset, esp8266_scan_entry_t *entry)
{
    if (!response || !offset || !entry || *offset > response->length ||
        (response->length && !response->data)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (*offset == response->length) {
        return ESP8266_ERROR_NO_DATA;
    }
    size_t end = *offset;
    while (end < response->length && response->data[end] != '\r') {
        ++end;
    }
    if (response->length - end < 2u || response->data[end + 1u] != '\n') {
        return ESP8266_ERROR_PROTOCOL;
    }
    const esp8266_const_buffer_t line = {response->data + *offset, end - *offset};
    if (!esp8266_scan_parse(&line, entry)) {
        return ESP8266_ERROR_PROTOCOL;
    }
    *offset = end + 2u;
    return ESP8266_OK;
}

static esp8266_status_t esp8266_scan_line(esp8266_transaction_context_t *t,
                                         const esp8266_const_buffer_t *line)
{
    esp8266_scan_entry_t entry;
    if (!esp8266_scan_parse(line, &entry)) {
        return ESP8266_ERROR_PROTOCOL;
    }
    /* Preserve a contiguous prefix of whole rows; drain and validate the remainder. */
    if (!t->scan_truncated) {
        const esp8266_status_t status = esp8266_ready_information(t, line);
        if (status == ESP8266_ERROR_BUFFER_OVERFLOW) {
            t->scan_truncated = true;
        } else {
            return status;
        }
    }
    return ESP8266_PENDING;
}
#endif

#if ESP8266_ENABLE_NETWORK
/* Capture response evidence without allocating response storage or trusting OK alone. */
static esp8266_status_t esp8266_net_line(esp8266_transaction_context_t *t,
                                        const esp8266_const_buffer_t *line)
{
    const char *zero = NULL, *one = NULL;
    switch (t->network_observation) {
    case ESP8266_NET_OBS_MUX:
        zero = "+CIPMUX:0";
        one = "+CIPMUX:1";
        break;
    case ESP8266_NET_OBS_RX_MODE:
        zero = "+CIPRECVMODE:0";
        one = "+CIPRECVMODE:1";
        break;
    case ESP8266_NET_OBS_CENSUS:
        /* Any record (or unfamiliar information) prohibits empty-table proof. */
        t->network_conflict = true;
        return ESP8266_PENDING;
    case ESP8266_NET_OBS_DINFO:
    case ESP8266_NET_OBS_DINFO_ON:
    case ESP8266_NET_OBS_CONNECT:
    case ESP8266_NET_OBS_CLOSE:
    case ESP8266_NET_OBS_MUX_SET:
    case ESP8266_NET_OBS_RX_SET:
    case ESP8266_NET_OBS_PULL:
        return ESP8266_ERROR_PROTOCOL;
    default:
        return ESP8266_PENDING;
    }
    if (t->network_seen ||
        (!esp8266_submit_equals(line, zero) && !esp8266_submit_equals(line, one))) {
        return ESP8266_ERROR_PROTOCOL;
    }
    t->network_seen = true;
    t->network_value = esp8266_submit_equals(line, one) ? 1u : 0u;
    return ESP8266_PENDING;
}
#endif

static esp8266_status_t esp8266_ready_line(
    esp8266_handle_t *h, const esp8266_const_buffer_t *line, esp8266_time_t now
)
{
    const esp8266_response_policy_t policy = esp8266_ready_policy(h);
    const esp8266_response_result_t response = esp8266_response_classify(line, &policy);
    if (response.status != ESP8266_OK) {
        return response.status;
    }
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    esp8266_transaction_context_t *owned = &h->transaction;
    if (h->terminal.state == ESP8266_MAILBOX_RESERVED &&
        (((ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP) &&
          owned->network_observation == ESP8266_NET_OBS_CONNECT) ||
         owned->network_observation == ESP8266_NET_OBS_CLOSE) &&
        (response.kind == ESP8266_RESPONSE_CONNECT || response.kind == ESP8266_RESPONSE_CLOSED)) {
        const bool opening = (ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP) &&
            owned->network_observation == ESP8266_NET_OBS_CONNECT;
        const esp8266_connection_t *slot = &h->config.network.connections.data[owned->network_slot];
        const size_t link = opening ? owned->network_slot : slot->handle.link_id;
#if ESP8266_ENABLE_TCP_SERVER
        /* A different accepted socket can close or connect during CIPCLOSE.
         * The matching CLOSED still belongs to the existing child transaction.
         */
        if (!opening && h->network.server.inbound_owned &&
            (response.kind == ESP8266_RESPONSE_CONNECT || response.link_id != link)) {
            /* The closing slot remains reserved until its terminal record.
             * A same-ID reconnect would make the in-flight close ambiguous. */
            if (response.kind == ESP8266_RESPONSE_CONNECT && response.link_id == link) {
                return ESP8266_ERROR_CONNECTION_LOST;
            }
            const esp8266_status_t status = esp8266_urc_dispatch(h, &response, now);
            return status == ESP8266_OK && h->network.table_valid ?
                ESP8266_PENDING : ESP8266_ERROR_CONNECTION_LOST;
        }
#endif
        if (owned->state != ESP8266_TRANSACTION_WAIT_RESPONSE ||
            (!opening && (owned->target.session_id != slot->handle.session_id ||
             owned->target.generation != slot->handle.generation ||
             owned->target.link_id != slot->handle.link_id)) ||
            !response.link_id_valid || response.link_id != link || owned->network_seen ||
            response.kind != (opening ? ESP8266_RESPONSE_CONNECT : ESP8266_RESPONSE_CLOSED)) {
            return ESP8266_ERROR_PROTOCOL;
        }
        owned->network_seen = true;
        return ESP8266_PENDING;
    }
#endif
#if ESP8266_ENABLE_WIFI_STA
    esp8266_transaction_context_t *wifi = &h->transaction;
    if (h->terminal.state == ESP8266_MAILBOX_RESERVED &&
        wifi->wifi_observation == ESP8266_WIFI_OBS_STA_IPV4 &&
        (response.kind == ESP8266_RESPONSE_WIFI_DISCONNECT ||
         response.kind == ESP8266_RESPONSE_WIFI_CONNECTED ||
         response.kind == ESP8266_RESPONSE_WIFI_GOT_IP)) {
        wifi->ipv4_conflict = true;
    }
    if (h->terminal.state == ESP8266_MAILBOX_RESERVED &&
        (wifi->wifi_observation == ESP8266_WIFI_OBS_JOIN ||
         wifi->wifi_observation == ESP8266_WIFI_OBS_LEAVE) &&
        wifi->state == ESP8266_TRANSACTION_WAIT_RESPONSE) {
        if (response.kind == ESP8266_RESPONSE_WIFI_DISCONNECT) {
            wifi->wifi_evidence = 0u;
        } else if (response.kind == ESP8266_RESPONSE_WIFI_CONNECTED) {
            wifi->wifi_evidence = 1u;
        } else if (response.kind == ESP8266_RESPONSE_WIFI_GOT_IP) {
            if (wifi->wifi_observation == ESP8266_WIFI_OBS_JOIN && wifi->wifi_evidence != 1u) {
                return ESP8266_ERROR_PROTOCOL;
            }
            wifi->wifi_evidence = 2u;
        }
    }
#endif
    const esp8266_status_t urc = esp8266_urc_dispatch(h, &response, now);
#if ESP8266_ENABLE_WIFI_AP
    /* A SoftAP peer notification owns neither a command response nor a link.
     * It must not invalidate an in-flight network observation or server child. */
    if (response.kind == ESP8266_RESPONSE_AP_STATION) {
        return urc == ESP8266_OK ? ESP8266_PENDING : urc;
    }
#endif
#if ESP8266_ENABLE_TCP_SERVER
    if (response.kind == ESP8266_RESPONSE_SERVER_FULL) {
        return urc == ESP8266_OK ? ESP8266_PENDING : urc;
    }
#endif
    if (urc != ESP8266_ERROR_NO_DATA) {
#if ESP8266_ENABLE_TCP_SERVER
        if (h->transaction.server_child && !h->network.table_valid) {
            return ESP8266_ERROR_CONNECTION_LOST;
        }
#endif
#if ESP8266_ENABLE_NETWORK
        if (h->terminal.state == ESP8266_MAILBOX_RESERVED && h->transaction.network_observation) {
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
            /* A peer may close immediately after its last passive bytes. */
            if (h->transaction.network_observation != ESP8266_NET_OBS_PULL ||
                response.kind != ESP8266_RESPONSE_CLOSED || !response.link_id_valid ||
                response.link_id != h->transaction.target.link_id ||
                !h->transaction.network_seen ||
                h->transaction.pull_written != h->transaction.pull_actual)
#endif
            {
                h->transaction.network_conflict = true;
            }
        }
#endif
        return urc == ESP8266_OK ? ESP8266_PENDING : urc;
    }
    if (h->terminal.state != ESP8266_MAILBOX_RESERVED) {
        /* Let the common fault path invalidate and retain any pending result. */
        return ESP8266_ERROR_PROTOCOL;
    }
    esp8266_transaction_context_t *t = &h->transaction;
    if (t->state == ESP8266_TRANSACTION_COMMAND_TX) {
        return ESP8266_ERROR_PROTOCOL;
    }
    if (t->firmware_error_code && response.kind != ESP8266_RESPONSE_ERROR) {
        return ESP8266_ERROR_PROTOCOL;
    }
    if (response.kind == ESP8266_RESPONSE_INFORMATION && esp8266_ready_echo(t, line)) {
        if (t->echo_seen || t->state != ESP8266_TRANSACTION_WAIT_RESPONSE ||
            t->command_offset != t->command_length) {
            return ESP8266_ERROR_PROTOCOL;
        }
        t->echo_seen = true;
        return ESP8266_PENDING;
    }
    esp8266_transaction_decision_t decision;
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    if (t->command.completion == ESP8266_COMPLETION_PROMPT_SEND) {
        decision = esp8266_transaction_send_response(h, &response, now);
    } else
#endif
    {
        decision = esp8266_transaction_response(h, &response, now);
    }
    if (decision.status == ESP8266_PENDING) {
        if (response.kind == ESP8266_RESPONSE_ERROR_CODE) {
            if (t->state != ESP8266_TRANSACTION_WAIT_RESPONSE || t->firmware_error_code ||
                !response.error_code) {
                return ESP8266_ERROR_PROTOCOL;
            }
            t->firmware_error_code = response.error_code;
            return ESP8266_PENDING;
        }
        if (response.kind == ESP8266_RESPONSE_INFORMATION) {
            if (t->command.completion != ESP8266_COMPLETION_OK_ERROR ||
                t->state != ESP8266_TRANSACTION_WAIT_RESPONSE) {
                return ESP8266_ERROR_PROTOCOL;
            }
#if ESP8266_ENABLE_TCP_SERVER
            if (t->server_child) {
                return h->network.server.phase == ESP8266_SERVER_QUERY &&
                    esp8266_server_line(&h->network.server, t->session_id, t->id, line) == ESP8266_OK ?
                    ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
            }
#endif
#if ESP8266_ENABLE_WIFI
            if (t->wifi_observation) {
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
                if (t->wifi_observation == ESP8266_WIFI_OBS_AP_STATIONS) {
                    return esp8266_wifi_station_line(t, line);
                }
                if (t->wifi_observation == ESP8266_WIFI_OBS_AP_POOL_QUERY) {
                    return esp8266_wifi_pool_line(h, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
                if (t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_QUERY) {
                    return esp8266_wifi_dhcp_line(t, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
#endif
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
                if (t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4 ||
                    t->wifi_observation == ESP8266_WIFI_OBS_STA_IPV4) {
                    return esp8266_wifi_ipv4_line(t, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
                if (t->wifi_observation == ESP8266_WIFI_OBS_STA_MAC ||
                    t->wifi_observation == ESP8266_WIFI_OBS_AP_MAC) {
                    return esp8266_wifi_mac_line(t, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
#endif
#if ESP8266_ENABLE_WIFI_SCAN
                if (t->wifi_observation == ESP8266_WIFI_OBS_SCAN) {
                    return esp8266_scan_line(t, line);
                }
#endif
#if ESP8266_ENABLE_WIFI_STA
                if (t->wifi_observation == ESP8266_WIFI_OBS_HOSTNAME_QUERY) {
                    return esp8266_wifi_hostname_line(t, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
#if ESP8266_ENABLE_DNS
                if (t->wifi_observation == ESP8266_WIFI_OBS_DNS_QUERY) {
                    return esp8266_wifi_dns_line(t, line) ?
                        ESP8266_PENDING : ESP8266_ERROR_PROTOCOL;
                }
#endif
                /* Documented CWJAP failure detail precedes ERROR; never store credentials. */
                if (t->wifi_observation == ESP8266_WIFI_OBS_JOIN && !t->wifi_error_seen &&
                    line->length == 8u && line->data[7] >= '0' && line->data[7] <= '9') {
                    const esp8266_const_buffer_t prefix = {line->data, 7u};
                    if (esp8266_submit_equals(&prefix, "+CWJAP:")) {
                        t->wifi_error_seen = true;
                        return ESP8266_PENDING;
                    }
                }
#endif
                return ESP8266_ERROR_PROTOCOL;
            }
#endif
#if ESP8266_ENABLE_NETWORK
            const esp8266_status_t evidence = esp8266_net_line(t, line);
            if (evidence != ESP8266_PENDING) {
                return evidence;
            }
#endif
            return esp8266_ready_information(t, line);
        }
        return ESP8266_PENDING;
    }
    if (decision.outcome == ESP8266_OUTCOME_UNKNOWN) {
        return decision.status;
    }
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    if (decision.outcome == ESP8266_OUTCOME_SUCCEEDED &&
        ((t->wifi_observation == ESP8266_WIFI_OBS_AP_DHCP_QUERY &&
          !t->dhcp_candidate) ||
         (t->wifi_observation == ESP8266_WIFI_OBS_AP_POOL_QUERY &&
          !t->dhcp_pool_candidate.enabled))) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
    if (decision.outcome == ESP8266_OUTCOME_SUCCEEDED &&
        (((t->wifi_observation == ESP8266_WIFI_OBS_AP_IPV4 ||
           t->wifi_observation == ESP8266_WIFI_OBS_STA_IPV4) &&
          !esp8266_wifi_ipv4_complete(t)) ||
         ((t->wifi_observation == ESP8266_WIFI_OBS_STA_MAC ||
           t->wifi_observation == ESP8266_WIFI_OBS_AP_MAC) && !t->mac_seen))) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
#if ESP8266_ENABLE_WIFI_STA
    if (decision.outcome == ESP8266_OUTCOME_SUCCEEDED &&
        ((t->wifi_observation == ESP8266_WIFI_OBS_HOSTNAME_QUERY &&
          !t->hostname_candidate.length)
#if ESP8266_ENABLE_DNS
         || (t->wifi_observation == ESP8266_WIFI_OBS_DNS_QUERY && !t->dns_seen)
#endif
        )) {
        return ESP8266_ERROR_PROTOCOL;
    }
    if (decision.outcome == ESP8266_OUTCOME_SUCCEEDED &&
        ((t->wifi_observation == ESP8266_WIFI_OBS_JOIN &&
          (t->wifi_evidence != 2u || t->wifi_error_seen)) ||
         (t->wifi_observation == ESP8266_WIFI_OBS_LEAVE && t->wifi_evidence))) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if (decision.outcome == ESP8266_OUTCOME_SUCCEEDED &&
        ((t->network_observation == ESP8266_NET_OBS_MUX ||
          t->network_observation == ESP8266_NET_OBS_RX_MODE) && !t->network_seen)) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    if (((ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP) &&
         t->network_observation == ESP8266_NET_OBS_CONNECT) ||
        t->network_observation == ESP8266_NET_OBS_CLOSE) {
        if (t->network_observation == ESP8266_NET_OBS_CLOSE) {
            const esp8266_connection_t *c = &h->config.network.connections.data[t->network_slot];
            if (t->target.session_id != c->handle.session_id ||
                t->target.generation != c->handle.generation ||
                t->target.link_id != c->handle.link_id) {
                return ESP8266_ERROR_CONNECTION_LOST;
            }
        }
        if (t->network_conflict || !h->network.table_valid ||
            (decision.outcome == ESP8266_OUTCOME_SUCCEEDED && !t->network_seen) ||
            (decision.outcome != ESP8266_OUTCOME_SUCCEEDED && t->network_seen)) {
            return ESP8266_ERROR_PROTOCOL;
        }
    }
#endif
#if ESP8266_ENABLE_NETWORK
    if ((t->network_observation == ESP8266_NET_OBS_MUX_SET ||
         t->network_observation == ESP8266_NET_OBS_RX_SET ||
         t->network_observation == ESP8266_NET_OBS_DINFO ||
         t->network_observation == ESP8266_NET_OBS_DINFO_ON) &&
        (t->network_conflict || !h->network.table_valid)) {
        return ESP8266_ERROR_PROTOCOL;
    }
#endif
    /* Classification/qualification may take time; expired evidence cannot publish. */
    now = h->port->required.now_ms(h->port->context);
    const esp8266_status_t stop = esp8266_ready_stop(h, now);
    return stop == ESP8266_PENDING ?
        esp8266_transaction_publish(h, &decision, now) : stop;
}


#if ESP8266_ENABLE_NETWORK
/* ESP-04A: never infer a wire grammar from requested configuration. */
static bool esp8266_stream_grammar(const esp8266_handle_t *h, esp8266_dispatch_input_t *in)
{
    const esp8266_network_context_t *n = &h->network;
    const uint32_t caps = h->firmware_caps.known & h->firmware_caps.supported;
    if (!h->profile || !n->table_valid || !n->remote_info_known ||
        (h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
         h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) ||
        !h->profile->limits.max_connections ||
        (n->mode != ESP8266_CONNECTION_MODE_SINGLE &&
         n->mode != ESP8266_CONNECTION_MODE_MULTIPLE) ||
        (n->mode == ESP8266_CONNECTION_MODE_MULTIPLE && !(caps & ESP8266_FW_MULTI_CONNECTION)) ||
        !h->config.network.max_rx_chunk_size ||
        !(h->config.features & (ESP8266_FEATURE_TCP | ESP8266_FEATURE_TLS | ESP8266_FEATURE_UDP))) {
        return false;
    }
    const bool multiple = n->mode == ESP8266_CONNECTION_MODE_MULTIPLE;
    const esp8266_link_id_t max_id = (esp8266_link_id_t)(h->profile->limits.max_connections - 1u);
    if (n->rx_mode == ESP8266_RX_MODE_ACTIVE && (caps & ESP8266_FW_ACTIVE_RX) &&
        h->profile->limits.max_frame_length) {
        in->ipd_mode = ESP8266_DISPATCH_IPD_ACTIVE;
        in->active = (esp8266_ipd_grammar_t){
            .max_frame_length = h->profile->limits.max_frame_length,
            .max_link_id = max_id, .multiple = multiple, .remote_info = n->remote_info
        };
        return true;
    }
#if ESP8266_ENABLE_PASSIVE_RX
    if (!n->remote_info && n->rx_mode == ESP8266_RX_MODE_PASSIVE && (caps & ESP8266_FW_PASSIVE_RX_TCP) &&
        (h->config.features & ESP8266_FEATURE_PASSIVE_RX)) {
        in->ipd_mode = ESP8266_DISPATCH_IPD_PASSIVE;
        in->passive = (esp8266_pending_grammar_t){
            .max_pending_length = INT32_MAX, .max_link_id = max_id, .multiple = multiple
        };
        return true;
    }
#endif
    return false;
}

static bool esp8266_stream_identity_equal(const esp8266_connection_handle_t *a,
                                          const esp8266_connection_handle_t *b)
{
    return a->session_id == b->session_id && a->generation == b->generation &&
        a->link_id == b->link_id;
}

static bool esp8266_stream_transport(const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    (void)h;
    (void)c;
#if ESP8266_ENABLE_TCP
    if (c->transport == ESP8266_TRANSPORT_TCP) {
        return (h->config.features & ESP8266_FEATURE_TCP) != 0u;
    }
#endif
#if ESP8266_ENABLE_TLS
    if (c->transport == ESP8266_TRANSPORT_TLS) {
        return (h->config.features & ESP8266_FEATURE_TLS) != 0u;
    }
#endif
    return false;
}

#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
/* Check queue invariants without overflowing read + count. */
static bool esp8266_stream_storage(const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    const size_t cap = c->rx.buffer.capacity;
    const size_t rd = c->rx_read_offset, wr = c->rx_write_offset, count = c->buffered_rx_bytes;
    if (!cap || !esp8266_rx_storage_valid(&c->rx, h->config.features) || count > cap) {
        return false;
    }
#if ESP8266_ENABLE_RX_LINEAR_BUFFER
    if (c->rx.mode == ESP8266_RX_STORAGE_LINEAR) {
        return rd <= wr && wr <= cap && count == wr - rd;
    }
#endif
#if ESP8266_ENABLE_RX_RING_BUFFER
    if (c->rx.mode == ESP8266_RX_STORAGE_RING && rd < cap && wr < cap) {
        const size_t tail = cap - rd;
        return wr == (count >= tail ? count - tail : rd + count);
    }
#endif
    return false;
}

static size_t esp8266_stream_free(const esp8266_connection_t *c)
{
    return c->rx.mode == ESP8266_RX_STORAGE_LINEAR ?
        c->rx.buffer.capacity - c->rx_write_offset :
        c->rx.buffer.capacity - c->buffered_rx_bytes;
}

static size_t esp8266_stream_advance(const esp8266_connection_t *c, size_t offset)
{
    ++offset;
    return c->rx.mode == ESP8266_RX_STORAGE_RING && offset == c->rx.buffer.capacity ?
        0u : offset;
}
#endif

#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
static bool esp8266_pull_active(const esp8266_handle_t *h)
{
    return h->terminal.state == ESP8266_MAILBOX_RESERVED &&
        h->transaction.network_observation == ESP8266_NET_OBS_PULL;
}

static esp8266_connection_t *esp8266_pull_target(const esp8266_handle_t *h)
{
    const esp8266_transaction_context_t *t = &h->transaction;
    esp8266_connection_t *c = esp8266_net_lookup(h, &t->target);
    if (!h->network.table_valid || !c || c->rx_data_lost ||
        c->transport != ESP8266_TRANSPORT_TCP ||
        !esp8266_stream_storage(h, c) || t->pull_requested > esp8266_stream_free(c)) {
        return NULL;
    }
    return c;
}

static size_t esp8266_pull_offset(const esp8266_connection_t *c, size_t count)
{
    const size_t tail = c->rx.buffer.capacity - c->rx_write_offset;
    return c->rx.mode == ESP8266_RX_STORAGE_RING && count >= tail ?
        count - tail : c->rx_write_offset + count;
}

esp8266_status_t esp8266_pull_rx(
    esp8266_handle_t *h,
    const esp8266_pull_request_t *request,
    esp8266_transaction_id_t *id
)
{
    if (!h || !request || !request->connection || !request->maximum || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_connection_handle_t *connection = request->connection;
    const uint32_t maximum = request->maximum;
    const esp8266_status_t access = esp8266_net_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    if (esp8266_operation_busy(h)) {
        return ESP8266_ERROR_BUSY;
    }
    const esp8266_connection_t *c = esp8266_net_lookup(h, connection);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    esp8266_dispatch_input_t grammar = {0};
    if (c->transport != ESP8266_TRANSPORT_TCP || !esp8266_stream_transport(h, c) ||
        !esp8266_stream_grammar(h, &grammar) || grammar.ipd_mode != ESP8266_DISPATCH_IPD_PASSIVE ||
        !h->profile->limits.max_receive_length) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (!c->pending_rx_valid || !c->firmware_pending_rx_bytes) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (!esp8266_stream_storage(h, c)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    uint32_t length = maximum > INT32_MAX ? INT32_MAX : maximum;
    if (length > h->profile->limits.max_receive_length) {
        length = h->profile->limits.max_receive_length;
    }
    if (length > c->firmware_pending_rx_bytes) {
        length = c->firmware_pending_rx_bytes;
    }
    const size_t free = esp8266_stream_free(c);
    if (free < length) {
        length = (uint32_t)free;
    }
    if (!length) {
        return ESP8266_ERROR_BUSY;
    }

    uint8_t text[40];
    size_t n = sizeof("AT+CIPRECVDATA=") - 1u;
    esp8266_build_copy(text, (const uint8_t *)"AT+CIPRECVDATA=", n);
    if (grammar.passive.multiple) {
        n += esp8266_net_decimal(text + n, connection->link_id);
        text[n++] = ',';
    } else if (connection->link_id) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    n += esp8266_net_decimal(text + n, length);
    const esp8266_command_t cmd = {
        .command = {text, n}, .effects = ESP8266_AT_EFFECT_NETWORK
    };
    esp8266_status_t status = esp8266_submit_validate(h, &cmd, id,
        ESP8266_SUBMIT_TYPED);
    if (status != ESP8266_OK) {
        return status;
    }
    const esp8266_command_request_t rule = {.id = ESP8266_CMD_CIPRECVDATA, .type = ESP8266_AT_SET};
    if (!esp8266_submit_rule_valid(h, &cmd, &rule, "AT+CIPRECVDATA")) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    status = esp8266_submit_text_valid(h, &cmd.command);
    if (status != ESP8266_OK) {
        return status;
    }
    esp8266_admission_t next = {
        .command = cmd, .target = *connection, .pull_requested = length,
        .network_observation = ESP8266_NET_OBS_PULL
    };
    if (!esp8266_submit_timeouts(h, &next.command)) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
    return esp8266_submit_admit(h, &next, id);
}

static bool esp8266_pull_terminal_valid(const esp8266_handle_t *h, bool succeeded)
{
    const esp8266_transaction_context_t *t = &h->transaction;
    const esp8266_connection_t *c = esp8266_pull_target(h);
    if (!c || t->network_conflict || !t->pull_requested ||
        t->pull_actual > t->pull_requested || t->pull_written != t->pull_actual ||
        h->parser.state != ESP8266_PARSER_TEXT) {
        return false;
    }
    if (c->state == ESP8266_CONNECTION_CLOSED &&
        (t->pull_pending_refresh ? c->firmware_pending_rx_bytes != 0u :
         c->firmware_pending_rx_bytes > t->pull_actual)) {
        return false;
    }
    return succeeded ? t->network_seen :
        (!t->network_seen && c->state == ESP8266_CONNECTION_OPEN);
}

static void esp8266_pull_publish(esp8266_handle_t *h)
{
    const esp8266_transaction_context_t *t = &h->transaction;
    esp8266_connection_t *c = esp8266_pull_target(h);
    /* Terminal validation proves actual <= requested <= free size_t capacity. */
    const size_t actual = (size_t)t->pull_actual;
    c->rx_write_offset = esp8266_pull_offset(c, actual);
    c->buffered_rx_bytes += actual;
    if (c->state == ESP8266_CONNECTION_CLOSED) {
        c->firmware_pending_rx_bytes = 0u;
        c->pending_rx_valid = false;
    } else if (!t->pull_pending_refresh) {
        /* Last report is a lower-information observation, not a live socket census. */
        c->firmware_pending_rx_bytes = c->firmware_pending_rx_bytes > t->pull_actual ?
            c->firmware_pending_rx_bytes - t->pull_actual : 0u;
        if (t->pull_actual < t->pull_requested) {
            c->firmware_pending_rx_bytes = 0u;
            c->pending_rx_valid = false;
        }
    }
}

static esp8266_status_t esp8266_pull_header(esp8266_handle_t *h,
                                            const esp8266_dispatch_result_t *token)
{
    esp8266_transaction_context_t *t = &h->transaction;
    const esp8266_connection_t *c = esp8266_pull_target(h);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || t->network_seen ||
        t->state != ESP8266_TRANSACTION_WAIT_RESPONSE ||
        token->header.link_id != t->target.link_id || token->header.length > t->pull_requested) {
        return ESP8266_ERROR_PROTOCOL;
    }
    t->network_seen = true;
    t->pull_actual = token->header.length;
    return ESP8266_PENDING;
}

static esp8266_status_t esp8266_pull_payload(esp8266_handle_t *h,
                                             const esp8266_dispatch_result_t *offer)
{
    esp8266_transaction_context_t *t = &h->transaction;
    esp8266_connection_t *c = esp8266_pull_target(h);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || !t->network_seen ||
        t->pull_written > t->pull_actual || offer->bytes.length > t->pull_actual - t->pull_written) {
        return ESP8266_ERROR_PROTOCOL;
    }
    /* The reservation and actual-length guards prove this conversion fits. */
    size_t offset = esp8266_pull_offset(c, (size_t)t->pull_written);
    for (size_t i = 0u; i < offer->bytes.length; ++i) {
        c->rx.buffer.data[offset] = offer->bytes.data[i];
        offset = esp8266_stream_advance(c, offset);
    }
    const esp8266_binary_result_t done = esp8266_parser_dispatch_commit(&h->parser, offer, offer->bytes.length);
    if (done.consumed != offer->bytes.length) {
        return ESP8266_ERROR_PARSER;
    }
    t->pull_written += (uint32_t)done.consumed;
    return ESP8266_PENDING;
}
#endif

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
esp8266_status_t esp8266_read(
    esp8266_handle_t *h,
    const esp8266_read_request_t *request,
    size_t *received
)
{
    if (!h || !request || !request->connection || !request->destination ||
        !received || !request->destination->data || !request->destination->capacity) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_connection_handle_t *connection = request->connection;
    esp8266_buffer_t *destination = request->destination;
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port || h->state != ESP8266_STATE_READY || !h->synchronized ||
        h->fault.latched || !h->network.table_valid) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    esp8266_connection_t *c = esp8266_urc_find_link(h, connection->link_id);
    if (!c || !esp8266_stream_identity_equal(connection, &c->handle) ||
        c->rx_data_lost || (c->state != ESP8266_CONNECTION_OPEN &&
                           c->state != ESP8266_CONNECTION_CLOSED)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    if (!esp8266_stream_transport(h, c)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
#if ESP8266_ENABLE_TCP_SERVER
    if ((c->role == ESP8266_ROLE_SERVER_ACCEPTED || h->network.server.inbound_owned) &&
        !esp8266_server_socket_ready(h, c)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
#endif
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    if (esp8266_pull_active(h) && esp8266_stream_identity_equal(connection, &h->transaction.target)) {
        return ESP8266_ERROR_BUSY;
    }
#endif
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    if (!esp8266_stream_storage(h, c)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const size_t count = destination->capacity < c->buffered_rx_bytes ?
        destination->capacity : c->buffered_rx_bytes;
    if (!count) {
        return ESP8266_ERROR_NO_DATA;
    }
    for (size_t i = 0u; i < count; ++i) {
        destination->data[i] = c->rx.buffer.data[c->rx_read_offset];
        c->rx_read_offset = esp8266_stream_advance(c, c->rx_read_offset);
    }
    c->buffered_rx_bytes -= count;
    if (!c->buffered_rx_bytes) {
        c->rx_read_offset = c->rx_write_offset = 0u;
    }
    *received = count;
    return ESP8266_OK;
#else
    return ESP8266_ERROR_UNSUPPORTED;
#endif
}

#endif /* TCP/TLS public stream read */

#if ESP8266_ENABLE_UDP
/* Advance by at most capacity, without computing offset + count when it wraps. */
static size_t esp8266_udp_advance(size_t offset, size_t count, size_t capacity)
{
    const size_t tail = capacity - offset;
    return count >= tail ? count - tail : offset + count;
}

static bool esp8266_udp_storage(const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    const esp8266_datagram_storage_t *d = &c->rx.datagrams;
    return c->rx.mode == ESP8266_RX_STORAGE_DATAGRAM &&
        esp8266_rx_storage_valid(&c->rx, h->config.features) &&
        c->buffered_rx_bytes <= d->payload.capacity &&
        c->rx_read_offset < d->payload.capacity && c->rx_write_offset < d->payload.capacity &&
        c->datagram_count <= d->descriptor_capacity &&
        c->datagram_head < d->descriptor_capacity && c->datagram_tail < d->descriptor_capacity &&
        c->rx_write_offset == esp8266_udp_advance(c->rx_read_offset, c->buffered_rx_bytes, d->payload.capacity) &&
        c->datagram_head == esp8266_udp_advance(c->datagram_tail, c->datagram_count, d->descriptor_capacity) &&
        (c->datagram_count || !c->buffered_rx_bytes);
}

/* Strict IPv4 decimal address. IPv6 and ambiguous/non-numeric endpoints fail closed. */
static bool esp8266_udp_endpoint(const esp8266_ipd_result_t *header, esp8266_datagram_t *d)
{
    if (!header->remote_ip.length) {
        return true;
    }
    const esp8266_const_buffer_t *ip = &header->remote_ip;
    size_t off = 0u;
    if (!header->remote_port) {
        return false;
    }
    for (size_t i = 0u; i < 4u; ++i) {
        uint32_t value = 0u;
        size_t digits = 0u;
        while (off < ip->length && ip->data[off] != (uint8_t)'.') {
            if (++digits > 3u || esp8266_parser_decimal_step(&value, 255u, ip->data[off++]) != ESP8266_DECIMAL_OK) {
                return false;
            }
        }
        if (!digits || (i < 3u ? off == ip->length : off != ip->length)) {
            return false;
        }
        d->remote.address.address.v4.bytes[i] = (uint8_t)value;
        if (i < 3u) {
            ++off;
        }
    }
    d->remote.address.family = ESP8266_IP_V4;
    d->remote.port = header->remote_port;
    d->remote_valid = true;
    return true;
}

static void esp8266_udp_publish(esp8266_handle_t *h, esp8266_connection_t *c)
{
    const esp8266_datagram_storage_t *d = &c->rx.datagrams;
    const esp8266_datagram_t stage = h->network.udp_stage;
    d->descriptors[c->datagram_head] = stage;
    c->datagram_head = esp8266_udp_advance(c->datagram_head, 1u, d->descriptor_capacity);
    ++c->datagram_count;
    c->rx_write_offset = esp8266_udp_advance(c->rx_write_offset, stage.length, d->payload.capacity);
    c->buffered_rx_bytes += stage.length;
    h->network.udp_stage = (esp8266_datagram_t){0};
    h->network.udp_written = 0u;
    h->network.rx_target = (esp8266_connection_handle_t){0};
}

static esp8266_status_t esp8266_udp_header(esp8266_handle_t *h, esp8266_connection_t *c,
                                          const esp8266_dispatch_result_t *token, esp8266_time_t now)
{
    if (!esp8266_udp_qualified(h, c) || token->kind != ESP8266_PARSE_FRAME_START ||
        !esp8266_udp_storage(h, c)) {
        return ESP8266_ERROR_PROTOCOL;
    }
    const esp8266_datagram_storage_t *d = &c->rx.datagrams;
    if (c->datagram_count == d->descriptor_capacity ||
        token->header.length > d->payload.capacity - c->buffered_rx_bytes) {
        c->rx_data_lost = true;
        c->state = ESP8266_CONNECTION_FAULT;
        return ESP8266_ERROR_DATA_LOSS;
    }
    /* The free-capacity check above also proves representability in size_t. */
    esp8266_datagram_t stage = {.offset = c->rx_write_offset, .length = (size_t)token->header.length,
                               .timestamp_ms = now};
    if (!esp8266_udp_endpoint(&token->header, &stage) ||
        stage.remote_valid != h->network.remote_info) {
        return ESP8266_ERROR_PROTOCOL;
    }
    h->network.udp_stage = stage;
    h->network.udp_written = 0u;
    h->network.rx_target = c->handle;
    if (!stage.length) {
        esp8266_udp_publish(h, c);
    }
    return ESP8266_PENDING;
}

static esp8266_status_t esp8266_udp_payload(esp8266_handle_t *h, esp8266_connection_t *c,
                                           const esp8266_dispatch_result_t *offer)
{
    const esp8266_datagram_storage_t *d = &c->rx.datagrams;
    const esp8266_datagram_t *stage = &h->network.udp_stage;
    const size_t written = h->network.udp_written;
    if (!esp8266_udp_qualified(h, c) || !esp8266_udp_storage(h, c) ||
        stage->offset != c->rx_write_offset || !stage->length ||
        stage->length > d->payload.capacity - c->buffered_rx_bytes ||
        c->datagram_count == d->descriptor_capacity || written > stage->length ||
        offer->bytes.length > stage->length - written) {
        return ESP8266_ERROR_PROTOCOL;
    }
    size_t off = esp8266_udp_advance(stage->offset, written, d->payload.capacity);
    for (size_t i = 0u; i < offer->bytes.length; ++i) {
        d->payload.data[off] = offer->bytes.data[i];
        off = esp8266_udp_advance(off, 1u, d->payload.capacity);
    }
    const esp8266_binary_result_t done = esp8266_parser_dispatch_commit(&h->parser, offer, offer->bytes.length);
    if (done.consumed != offer->bytes.length) {
        return ESP8266_ERROR_PARSER;
    }
    h->network.udp_written += done.consumed;
    if (done.kind == ESP8266_PARSE_FRAME_END) {
        if (h->network.udp_written != stage->length) {
            return ESP8266_ERROR_PROTOCOL;
        }
        esp8266_udp_publish(h, c);
    }
    return ESP8266_PENDING;
}

esp8266_status_t esp8266_receive_datagram(
    esp8266_handle_t *h, const esp8266_connection_handle_t *connection, esp8266_datagram_read_t *out)
{
    if (!h || !connection || !out || (!out->buffer.data && out->buffer.capacity)) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const esp8266_status_t access = esp8266_net_access(h);
    if (access != ESP8266_OK) {
        return access;
    }
    esp8266_connection_t *c = esp8266_net_lookup(h, connection);
    if (!c || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    if (!esp8266_udp_qualified(h, c)) {
        return ESP8266_ERROR_UNSUPPORTED;
    }
    if (esp8266_stream_identity_equal(connection, &h->network.rx_target)) {
        return ESP8266_ERROR_BUSY;
    }
    if (!esp8266_udp_storage(h, c)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (!c->datagram_count) {
        return ESP8266_ERROR_NO_DATA;
    }
    const esp8266_datagram_storage_t *d = &c->rx.datagrams;
    const esp8266_datagram_t packet = d->descriptors[c->datagram_tail];
    if (packet.offset != c->rx_read_offset || packet.length > c->buffered_rx_bytes) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (packet.length > out->buffer.capacity) {
        out->info.length = packet.length;
        return ESP8266_ERROR_BUFFER_OVERFLOW;
    }
    size_t off = packet.offset;
    for (size_t i = 0u; i < packet.length; ++i) {
        out->buffer.data[i] = d->payload.data[off];
        off = esp8266_udp_advance(off, 1u, d->payload.capacity);
    }
    c->rx_read_offset = off;
    c->buffered_rx_bytes -= packet.length;
    c->datagram_tail = esp8266_udp_advance(c->datagram_tail, 1u, d->descriptor_capacity);
    --c->datagram_count;
    out->info = packet;
    out->info.offset = 0u;
    return ESP8266_OK;
}
#endif

static esp8266_status_t esp8266_stream_header(esp8266_handle_t *h,
                                             const esp8266_dispatch_result_t *token, esp8266_time_t now)
{
    esp8266_connection_t *c = esp8266_urc_find_link(h, token->header.link_id);
    if (!c || c->state != ESP8266_CONNECTION_OPEN || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#if ESP8266_ENABLE_UDP
    if (c->transport == ESP8266_TRANSPORT_UDP) {
        return esp8266_udp_header(h, c, token, now);
    }
#else
    (void)now;
#endif
#if ESP8266_ENABLE_TCP_SERVER
    /* CLOSED has been observed, but the close transaction still owns the
     * slot until OK. No later binary frame can belong to that old socket. */
    if (c->role == ESP8266_ROLE_SERVER_ACCEPTED &&
        h->terminal.state == ESP8266_MAILBOX_RESERVED &&
        h->transaction.network_observation == ESP8266_NET_OBS_CLOSE &&
        h->transaction.network_seen &&
        h->transaction.target.link_id == c->handle.link_id) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#endif
    if (h->network.remote_info) {
        return ESP8266_ERROR_PROTOCOL;
    }
    if (!esp8266_stream_transport(h, c)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#if ESP8266_ENABLE_PASSIVE_RX
    if (token->kind == ESP8266_PARSE_PENDING_DATA) {
        /* Notification is an absolute firmware observation, not an increment. */
        c->firmware_pending_rx_bytes = token->header.length;
        c->pending_rx_valid = true;
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
        if (esp8266_pull_active(h) && h->transaction.network_seen &&
            esp8266_stream_identity_equal(&c->handle, &h->transaction.target)) {
            h->transaction.pull_pending_refresh = true;
        }
#endif
        return ESP8266_PENDING;
    }
#endif
#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    if (!esp8266_stream_storage(h, c)) {
        c->rx_data_lost = true;
        c->state = ESP8266_CONNECTION_FAULT;
        return ESP8266_ERROR_DATA_LOSS;
    }
    h->network.rx_target = token->header.length ? c->handle : (esp8266_connection_handle_t){0};
    return ESP8266_PENDING;
#else
    c->rx_data_lost = true;
    c->state = ESP8266_CONNECTION_FAULT;
    return ESP8266_ERROR_DATA_LOSS;
#endif
}

static esp8266_status_t esp8266_stream_payload(esp8266_handle_t *h,
                                              const esp8266_dispatch_result_t *offer)
{
    const esp8266_connection_handle_t *target = &h->network.rx_target;
    esp8266_connection_t *c = esp8266_urc_find_link(h, target->link_id);
    if (!c || !esp8266_stream_identity_equal(target, &c->handle) ||
        c->state != ESP8266_CONNECTION_OPEN || c->rx_data_lost) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#if ESP8266_ENABLE_UDP
    if (c->transport == ESP8266_TRANSPORT_UDP) {
        return esp8266_udp_payload(h, c, offer);
    }
#endif
    if (!esp8266_stream_transport(h, c)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#if (ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS) && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    if (esp8266_stream_storage(h, c) && offer->bytes.length <= esp8266_stream_free(c)) {
        const size_t count = offer->bytes.length;
        for (size_t i = 0u; i < count; ++i) {
            c->rx.buffer.data[c->rx_write_offset] = offer->bytes.data[i];
            c->rx_write_offset = esp8266_stream_advance(c, c->rx_write_offset);
        }
        c->buffered_rx_bytes += count;
        const esp8266_binary_result_t done = esp8266_parser_dispatch_commit(&h->parser, offer, count);
        if (done.consumed != count) {
            return ESP8266_ERROR_PARSER;
        }
        if (done.kind == ESP8266_PARSE_FRAME_END) {
            h->network.rx_target = (esp8266_connection_handle_t){0};
        }
        return ESP8266_PENDING;
    }
#else
    (void)offer;
#endif
    /* Conservative policy: no silent stream truncation, no unproved backpressure.
     * Existing delivered bytes cannot be revoked; invalidate all future reads. */
    c->rx_data_lost = true;
    c->state = ESP8266_CONNECTION_FAULT;
    return ESP8266_ERROR_DATA_LOSS;
}
#endif

static esp8266_status_t esp8266_ready_execute(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_work_t *work
)
{
    const esp8266_port_t *port = h->port;
    esp8266_time_t now = port->required.now_ms(port->context);
    esp8266_status_t status;
    esp8266_error_source_t source;
    uint32_t uart_faults = 0u;
    if (!h->synchronized || !h->profile || !h->session_id || h->fault.latched) {
        status = ESP8266_ERROR_SYNC_LOST;
        source = ESP8266_ERROR_SOURCE_TRANSACTION;
        goto failed;
    }
#if ESP8266_ENABLE_TCP_SERVER
    if (h->network.server.executor_active && h->terminal.state == ESP8266_MAILBOX_EMPTY &&
        !esp8266_server_remaining_ms(h->network.server.started_ms,
            h->network.server.interval_ms, now)) {
        esp8266_server_abort_setup(h, ESP8266_ERROR_TIMEOUT);
    }
#endif
    const esp8266_io_rx_result_t rx = esp8266_io_rx(h, budget->max_rx_bytes);
    work->rx_bytes = rx.count;
    now = port->required.now_ms(port->context);
    if (rx.status != ESP8266_OK && rx.status != ESP8266_ERROR_BUSY) {
        uart_faults = rx.faults;
        status = rx.status;
        source = ESP8266_ERROR_SOURCE_UART;
        goto failed;
    }
    status = esp8266_parser_guard(&h->parser, now, false);
    if (status != ESP8266_OK) {
        source = ESP8266_ERROR_SOURCE_PARSER;
        goto failed;
    }
    status = esp8266_ready_stop(h, now);
    if (status != ESP8266_PENDING) {
        if (status == ESP8266_OK) {
            return status;
        }
        source = ESP8266_ERROR_SOURCE_TRANSACTION;
        goto failed;
    }
    if (rx.status == ESP8266_ERROR_BUSY) {
        return ESP8266_PENDING;
    }
    esp8266_dispatch_input_t input = {
        .now = now, .frame_ms = h->config.timeouts.frame_ms, .max_bytes = 1u
    };
    bool stream = false;
#if ESP8266_ENABLE_NETWORK
    stream = esp8266_stream_grammar(h, &input);
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    if (esp8266_pull_active(h)) {
        const esp8266_connection_t *target = esp8266_pull_target(h);
        if (!stream || input.ipd_mode != ESP8266_DISPATCH_IPD_PASSIVE ||
            !target || h->transaction.network_conflict ||
            (target->state != ESP8266_CONNECTION_OPEN &&
             (!h->transaction.network_seen || h->transaction.pull_written != h->transaction.pull_actual))) {
            status = ESP8266_ERROR_CONNECTION_LOST;
            source = ESP8266_ERROR_SOURCE_NETWORK;
            goto failed;
        }
        input.recvdata = (esp8266_recvdata_grammar_t){
            .max_actual_length = h->transaction.pull_requested,
            .link_id = h->transaction.target.link_id,
            .response_expected = h->transaction.state == ESP8266_TRANSACTION_WAIT_RESPONSE &&
                !h->transaction.network_seen
        };
    }
#endif
#endif
    if (h->parser.state != ESP8266_PARSER_TEXT && !stream) {
        status = ESP8266_ERROR_PROTOCOL;
        source = ESP8266_ERROR_SOURCE_PARSER;
        goto failed;
    }
    size_t parsed = 0u;
    while (parsed < budget->max_rx_bytes &&
           h->parser.chunk_offset < h->parser.chunk_length) {
        bool prompt = false;
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
        prompt = esp8266_transaction_prompt_expected(h, now);
#endif
        input.prompt_expected = prompt;
#if ESP8266_ENABLE_NETWORK
        if (h->parser.state == ESP8266_PARSER_BINARY) {
            const size_t left = budget->max_rx_bytes - parsed;
            const size_t limit = h->config.network.max_rx_chunk_size;
            input.max_bytes = left < limit ? left : limit;
        }
#endif
        const esp8266_dispatch_result_t token = esp8266_parser_dispatch(
            &h->parser, &h->config.workspace, &input);
#if ESP8266_ENABLE_NETWORK
        if (token.status == ESP8266_OK && token.kind == ESP8266_PARSE_PAYLOAD && stream) {
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
            status = esp8266_pull_active(h) ? esp8266_pull_payload(h, &token) :
                esp8266_stream_payload(h, &token);
#else
            status = esp8266_stream_payload(h, &token);
#endif
            if (status == ESP8266_PENDING) {
                goto rx_complete;
            }
            source = ESP8266_ERROR_SOURCE_NETWORK;
            goto failed;
        }
#endif
        if (token.status != ESP8266_OK || !token.consumed) {
            status = token.status == ESP8266_OK ? ESP8266_ERROR_PARSER : token.status;
            source = ESP8266_ERROR_SOURCE_PARSER;
            goto failed;
        }
        parsed += token.consumed;
        /* Only the expected pull may authorize +CIPRECVDATA. */
#if ESP8266_ENABLE_PASSIVE_RX
        const bool recvdata_expected = input.recvdata.response_expected;
#else
        const bool recvdata_expected = false;
#endif
        if (h->parser.state != ESP8266_PARSER_TEXT &&
            (!stream || (h->parser.state == ESP8266_PARSER_HEADER &&
             (h->parser.line_length < 4u ||
              h->config.workspace.line.data[0] != (uint8_t)'+' ||
              h->config.workspace.line.data[1] != (uint8_t)'I' ||
              h->config.workspace.line.data[2] != (uint8_t)'P' ||
              h->config.workspace.line.data[3] != (uint8_t)'D') &&
              !recvdata_expected))) {
            now = port->required.now_ms(port->context);
            status = ESP8266_ERROR_PROTOCOL;
            source = ESP8266_ERROR_SOURCE_PARSER;
            goto failed;
        }
        if (token.kind == ESP8266_PARSE_MORE) {
            continue;
        }
        now = port->required.now_ms(port->context);
#if ESP8266_ENABLE_NETWORK
        /* Bind the binary owner before a local stop can publish a result while
         * leaving READY synchronized. The next step checks transaction deadline. */
        if (stream && (token.kind == ESP8266_PARSE_FRAME_START
#if ESP8266_ENABLE_PASSIVE_RX
                       || token.kind == ESP8266_PARSE_PENDING_DATA
#endif
                       )) {
            status = esp8266_parser_guard(&h->parser, now, false);
            if (status != ESP8266_OK) {
                source = ESP8266_ERROR_SOURCE_PARSER;
                goto failed;
            }
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
            status = esp8266_pull_active(h) && token.kind == ESP8266_PARSE_FRAME_START ?
                esp8266_pull_header(h, &token) : esp8266_stream_header(h, &token, now);
#else
            status = esp8266_stream_header(h, &token, now);
#endif
            if (status == ESP8266_PENDING) {
                goto rx_complete;
            }
            source = ESP8266_ERROR_SOURCE_NETWORK;
            goto failed;
        }
#endif
        status = esp8266_ready_stop(h, now);
        if (status != ESP8266_PENDING) {
            if (status == ESP8266_OK) {
                return status;
            }
            source = ESP8266_ERROR_SOURCE_TRANSACTION;
            goto failed;
        }
        if (token.kind == ESP8266_PARSE_LINE) {
            status = esp8266_ready_line(h, &token.bytes, now);
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
        } else if (token.kind == ESP8266_PARSE_PROMPT) {
            status = esp8266_transaction_prompt(h, now);
            if (status == ESP8266_OK) {
                status = ESP8266_PENDING;
            }
#endif
        } else {
            status = ESP8266_ERROR_PROTOCOL;
        }
        if (status != ESP8266_OK && status != ESP8266_PENDING) {
            source = ESP8266_ERROR_SOURCE_TRANSACTION;
            goto failed;
        }
        if (status == ESP8266_PENDING && token.kind == ESP8266_PARSE_LINE) {
            goto rx_complete;
        }
        return status;
    }
    /* Preserve RX-first admission and payload policy. An already exposed
     * command may resume at a drained, qualified partial echo boundary. */
    if (parsed || rx.count || !budget->max_rx_bytes ||
        (h->terminal.state == ESP8266_MAILBOX_RESERVED &&
         h->transaction.state == ESP8266_TRANSACTION_COMMAND_TX ?
            !esp8266_transaction_command_boundary(h) :
            (h->parser.chunk_offset != h->parser.chunk_length ||
             h->parser.state != ESP8266_PARSER_TEXT || h->parser.line_length ||
             h->parser.cr_pending))) {
        return ESP8266_PENDING;
    }
    if (h->terminal.state != ESP8266_MAILBOX_RESERVED) {
        if (h->tx_quiescence_required &&
            (port->capabilities & ESP8266_HW_TX_QUIESCENCE)) {
            status = esp8266_io_tx_quiesce(h);
            if (status == ESP8266_ERROR_BUSY) {
                return ESP8266_PENDING;
            }
            if (status != ESP8266_OK) {
                source = ESP8266_ERROR_SOURCE_PORT;
                goto failed;
            }
        }
#if ESP8266_ENABLE_TCP_SERVER
        if (h->network.server.executor_active) {
            return esp8266_server_schedule_child(h);
        }
#endif
        return ESP8266_OK;
    }
    goto tx_step;

rx_complete:
    /* Only a fully dispatched, drained token can yield a TX opportunity.
     * Command continuation requires exposure; payload requires its prior
     * qualified prompt. Never bypass retained RX or an incomplete frame. */
    if (!budget->max_tx_bytes ||
        h->terminal.state != ESP8266_MAILBOX_RESERVED ||
        !h->transaction.wire_exposed ||
        !((h->transaction.state == ESP8266_TRANSACTION_COMMAND_TX &&
           h->transaction.command_offset)
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
          || h->transaction.state == ESP8266_TRANSACTION_PAYLOAD_TX
#endif
          ) ||
        h->parser.state != ESP8266_PARSER_TEXT || h->parser.line_length ||
        h->parser.cr_pending || h->parser.header_quoted ||
        h->parser.frame_remaining || h->parser.frame_deadline_valid ||
        h->parser.chunk_offset != h->parser.chunk_length) {
        return ESP8266_PENDING;
    }

tx_step:
    /* RX was observed and dispatched before this bounded TX opportunity. */
    now = port->required.now_ms(port->context);
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    if ((((ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP) &&
          h->transaction.network_observation == ESP8266_NET_OBS_CONNECT) ||
         h->transaction.network_observation == ESP8266_NET_OBS_CLOSE) &&
        (!h->network.table_valid || h->transaction.network_conflict)) {
        status = ESP8266_ERROR_CONNECTION_LOST;
        source = ESP8266_ERROR_SOURCE_NETWORK;
        goto failed;
    }
#endif
    if (!budget->max_tx_bytes) {
        return ESP8266_PENDING;
    }
    const esp8266_transaction_state_t phase = h->transaction.state;
    const esp8266_time_t old_deadline = h->transaction.phase_deadline_ms;
    esp8266_io_tx_result_t tx;
    if (phase == ESP8266_TRANSACTION_COMMAND_TX) {
        tx = esp8266_transaction_command_step(h, now, budget->max_tx_bytes);
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    } else if (phase == ESP8266_TRANSACTION_PAYLOAD_TX) {
        tx = esp8266_transaction_payload_step(h, now, budget->max_tx_bytes);
#endif
    } else {
        return ESP8266_PENDING;
    }
    work->tx_bytes = tx.accepted;
    now = port->required.now_ms(port->context);
    if (tx.status != ESP8266_OK && tx.status != ESP8266_PENDING &&
        tx.status != ESP8266_ERROR_BUSY && tx.status != ESP8266_ERROR_NO_DATA) {
        status = tx.status;
        source = tx.status == ESP8266_ERROR_UART ? ESP8266_ERROR_SOURCE_UART : ESP8266_ERROR_SOURCE_TRANSACTION;
        goto failed;
    }
    /* A phase transition cannot hide the expiration of the old TX guard. */
    if (esp8266_pending_due(now, old_deadline, true)) {
        h->transaction.phase_deadline_ms = old_deadline;
    }
    status = esp8266_ready_stop(h, now);
    if (status == ESP8266_PENDING || status == ESP8266_OK) {
        return status;
    }
    source = ESP8266_ERROR_SOURCE_TRANSACTION;
    goto failed;

failed: {
    /* Preserve the original observation time and first-fault provenance. */
    esp8266_fault_observation_t observation = {uart_faults, status, source};
    return esp8266_ready_fault(h, &observation, now);
}
}

static esp8266_status_t esp8266_ready_process(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_work_t *work
)
{
    *work = (esp8266_work_t){.transitions = 1u};
#if ESP8266_ENABLE_EVENT_QUEUE
    h->process_events_remaining = budget->max_events;
    h->process_event_budget_active = true;
#endif
    const esp8266_status_t status = esp8266_ready_execute(h, budget, work);
    h->last_process_ms = h->port->required.now_ms(h->port->context);
#if ESP8266_ENABLE_EVENT_QUEUE
    work->events = budget->max_events - h->process_events_remaining;
    h->process_events_remaining = 0u;
    h->process_event_budget_active = false;
#endif
    return status;
}

#if ESP8266_ENABLE_AUTO_RECOVERY
static esp8266_status_t esp8266_auto_process(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_work_t *work
)
{
    *work = (esp8266_work_t){0};
    if (h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE) {
        return ESP8266_PENDING;
    }
    const esp8266_time_t now = h->port->required.now_ms(h->port->context);
    if (h->auto_recovery_wait_result) {
        h->auto_recovery_wait_result = false;
        h->auto_recovery_due_valid = true;
        h->auto_recovery_due_ms = (esp8266_time_t)(now + h->config.recovery.backoff_ms);
        work->transitions = 1u;
        h->last_process_ms = now;
        return ESP8266_PENDING;
    }
    if (!esp8266_pending_due(now, h->auto_recovery_due_ms, true)) {
        return ESP8266_PENDING;
    }
    /* Consume the one-shot admission before any admission error can occur. */
    h->auto_recovery_due_valid = false;
    work->transitions = 1u;
#if ESP8266_ENABLE_EVENT_QUEUE
    const size_t before = h->event_queue.count;
#endif
    const esp8266_status_t status = esp8266_recover_admit(h, budget->max_events != 0u);
#if ESP8266_ENABLE_EVENT_QUEUE
    work->events = h->event_queue.count - before;
#endif
    h->last_process_ms = now;
    return status;
}
#endif

esp8266_status_t esp8266_process(
    esp8266_handle_t *h, const esp8266_budget_t *budget, esp8266_work_t *work
)
{
    if (!h || !budget || !work || !budget->max_transitions) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->port || !h->port->required.now_ms) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    if (h->state == ESP8266_STATE_READY) {
        return esp8266_ready_process(h, budget, work);
    }
    if (h->state != ESP8266_STATE_PROBING && h->state != ESP8266_STATE_RECOVERING) {
        if (h->state != ESP8266_STATE_UNSYNCHRONIZED && h->state != ESP8266_STATE_FAULT) {
            return ESP8266_ERROR_INVALID_STATE;
        }
#if ESP8266_ENABLE_AUTO_RECOVERY
        if (h->auto_recovery_wait_result || h->auto_recovery_due_valid) {
            return esp8266_auto_process(h, budget, work);
        }
#endif
        *work = (esp8266_work_t){0};
        return ESP8266_OK;
    }
    if (h->terminal.state != ESP8266_MAILBOX_EMPTY ||
        h->transaction.state != ESP8266_TRANSACTION_IDLE || h->synchronized) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const esp8266_time_t now = h->port->required.now_ms(h->port->context);
#if ESP8266_ENABLE_EVENT_QUEUE
    const size_t events_before = h->event_queue.count;
#endif
    const esp8266_at_probe_result_t result = esp8266_bootstrap_execute(h, budget, now);
    esp8266_status_t status = result.status;
    if (status != ESP8266_OK && status != ESP8266_PENDING && status != ESP8266_ERROR_BUSY) {
        const esp8266_time_t after = h->port->required.now_ms(h->port->context);
        h->last_process_ms = after;
        status = esp8266_recovery_retry(h, result, after) ? ESP8266_PENDING :
            esp8266_bootstrap_fault(h, result, after, budget->max_events != 0u);
    } else if (h->state != ESP8266_STATE_READY) {
        h->last_process_ms = h->port->required.now_ms(h->port->context);
        status = ESP8266_PENDING;
    }
    *work = (esp8266_work_t){
        .rx_bytes = result.rx_copied, .tx_bytes = result.tx_accepted,
        .transitions = 1u
#if ESP8266_ENABLE_EVENT_QUEUE
        , .events = h->event_queue.count - events_before
#endif
    };
    return status;
}
