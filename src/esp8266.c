/**
 * @file esp8266.c
 * @brief Portable ESP8266 AT driver; review increment implementing APIs 01 and 02.
 */
#include "esp8266.h"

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
        ((caps & ESP8266_HW_RX_NOTIFICATION) && !ops->has_rx_work)) {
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
        (!(features & ESP8266_FEATURE_TCP_SERVER) || (features & ESP8266_FEATURE_TCP)) &&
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
        work->line.data == work->command.data || work->line.data == work->rx_chunk.data ||
        work->command.data == work->rx_chunk.data) {
        return false;
    }
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    const uint32_t tx = ESP8266_FEATURE_TX_COPY | ESP8266_FEATURE_TX_STREAM;
    if (!esp8266_storage_valid(work->tx_chunk.data, work->tx_chunk.capacity, 1u) ||
        ((config->features & tx) && !work->tx_chunk.data) ||
        (work->tx_chunk.data && (work->tx_chunk.data == work->line.data ||
         work->tx_chunk.data == work->command.data ||
         work->tx_chunk.data == work->rx_chunk.data))) {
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

/* Validate populated per-form rules; missing rows and unsupported forms remain sparse. */
static bool esp8266_profile_rules_valid(const esp8266_profile_t *profile)
{
    const uint32_t fw_all = (ESP8266_FW_UDP_DATAGRAM << 1) - UINT32_C(1);
    const uint32_t effects = ESP8266_AT_EFFECT_WIFI | ESP8266_AT_EFFECT_NETWORK |
        ESP8266_AT_EFFECT_PARSER | ESP8266_AT_EFFECT_UART | ESP8266_AT_EFFECT_PERSISTENT |
        ESP8266_AT_EFFECT_RESET;
    for (size_t i = 0u; i < profile->rule_count; ++i) {
        for (size_t j = 0u; j < (size_t)ESP8266_AT_TYPE_COUNT; ++j) {
            const esp8266_command_rule_t *r = &profile->rules[i][j];
            if (r->supported && ((r->required_capabilities & (uint32_t)~fw_all) != 0u ||
                (r->effects & (uint32_t)~effects) != 0u ||
                (unsigned int)r->completion > (unsigned int)ESP8266_COMPLETION_CUSTOM ||
                (unsigned int)r->syntax > (unsigned int)ESP8266_AT_SYNTAX_CUSTOM)) {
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

/* Selected physical methods need a usable actuator and explicit old-TX evidence. */
static bool esp8266_recovery_method_valid(
    esp8266_recovery_method_t method,
    const esp8266_port_t *port
)
{
    const uint32_t caps = port->capabilities;
    const esp8266_port_timing_t *timing = &port->timing;
    if (method == ESP8266_RECOVERY_SOFTWARE) {
        return true;
    }
    if (!(caps & ESP8266_HW_TX_QUIESCENCE)) {
        return false;
    }
    switch (method) {
    case ESP8266_RECOVERY_RESET:
        return (caps & ESP8266_HW_RESET) && esp8266_interval_valid(timing->reset_hold_ms, true);
    case ESP8266_RECOVERY_ENABLE:
        return (caps & ESP8266_HW_ENABLE) && esp8266_interval_valid(timing->enable_hold_ms, true);
    case ESP8266_RECOVERY_POWER_CYCLE:
        return (caps & ESP8266_HW_POWER) && esp8266_interval_valid(timing->power_off_ms, true) &&
            esp8266_interval_valid(timing->power_settle_ms, true);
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
    if (!esp8266_storage_valid(n->connections.data, n->connections.capacity,
                               sizeof(*n->connections.data)) ||
        !esp8266_storage_valid(n->initial_rx, n->initial_rx_count, sizeof(*n->initial_rx)) ||
        (n->initial_rx_count && n->initial_rx_count != n->connections.capacity)) {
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
static void esp8266_initialize_storage(esp8266_handle_t *handle)
{
    (void)handle;
#if ESP8266_ENABLE_NETWORK
    const esp8266_network_config_t *n = &handle->config.network;
    for (size_t i = 0u; i < n->connections.capacity; ++i) {
        n->connections.data[i] = (esp8266_connection_t){0};
        if (n->initial_rx_count != 0u) {
            n->connections.data[i].rx = n->initial_rx[i];
        }
    }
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
static bool esp8266_deinit_busy(const esp8266_handle_t *handle)
{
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
    if (esp8266_deinit_busy(handle)) {
        return ESP8266_ERROR_BUSY;
    }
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
