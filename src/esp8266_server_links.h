/** @file esp8266_server_links.h
 * @brief Internal inbound TCP identity allocation; serialized owner only.
 */
#ifndef ESP8266_SERVER_LINKS_H
#define ESP8266_SERVER_LINKS_H

#include "esp8266_server_state.h"

#if ESP8266_ENABLE_TCP_SERVER

/* Accepted sockets are usable only after verified setup (or graceful stop).
 * Listener proof is distinct from the public software capability.
 * No proof is inferred from the socket role alone.
 */
static inline bool esp8266_server_socket_ready(
    const esp8266_handle_t *h, const esp8266_connection_t *c)
{
    const esp8266_server_state_t *s = &h->network.server;
    const uint32_t cap = ESP8266_FW_BASE_AT | ESP8266_FW_NORMAL_MODE |
        ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX;
    const esp8266_connection_storage_t *storage = &h->config.network.connections;
    return c && h->state == ESP8266_STATE_READY && h->synchronized &&
        !h->fault.latched && h->network.table_valid && h->session_id &&
        s->session_id == h->session_id && s->inbound_owned && !s->executor_active &&
        s->limit_confirmed && s->timeout_confirmed && s->port && s->max_connections &&
        ((s->phase == ESP8266_SERVER_LISTENING && s->listener == ESP8266_LISTENER_ACTIVE) ||
         (s->phase == ESP8266_SERVER_STOPPED && s->listener == ESP8266_LISTENER_ABSENT)) &&
        h->profile && h->profile->family == ESP8266_FIRMWARE_ESP_AT &&
        h->profile->grammar == ESP8266_GRAMMAR_ESP_AT_2_3 &&
        (h->profile->capabilities.known & h->profile->capabilities.supported &
         ESP8266_FW_TCP_SERVER) &&
        (h->firmware_caps.known & h->firmware_caps.supported & cap) == cap &&
        (h->config.features & ESP8266_FEATURE_TCP) &&
        h->network.mode == ESP8266_CONNECTION_MODE_MULTIPLE &&
        h->network.rx_mode == ESP8266_RX_MODE_ACTIVE &&
        h->network.remote_info_known && !h->network.remote_info &&
        c->handle.session_id == h->session_id && c->handle.generation &&
        c->handle.link_id < h->profile->limits.max_connections &&
        storage->data && c->handle.link_id < storage->capacity &&
        c == &storage->data[c->handle.link_id] &&
        c->role == ESP8266_ROLE_SERVER_ACCEPTED && c->transport == ESP8266_TRANSPORT_TCP &&
        !c->rx_data_lost &&
        (c->state == ESP8266_CONNECTION_OPEN || c->state == ESP8266_CONNECTION_CLOSED);
}

/* CLOSED records are reusable only after all RX bytes and frame ownership
 * have been retired. No callback, I/O or event publication in this helper.
 */
static inline bool esp8266_server_reusable(
    const esp8266_handle_t *h, const esp8266_connection_t *c, esp8266_link_id_t id)
{
    if (c->state == ESP8266_CONNECTION_UNKNOWN) {
        return !c->handle.session_id && !c->handle.generation &&
            esp8266_server_slot_ready(c, h->config.features);
    }
    if (c->state != ESP8266_CONNECTION_CLOSED || c->role != ESP8266_ROLE_SERVER_ACCEPTED ||
        c->transport != ESP8266_TRANSPORT_TCP || c->handle.session_id != h->session_id ||
        c->handle.link_id != id || !c->handle.generation || c->handle.generation == UINT32_MAX ||
        c->buffered_rx_bytes || c->firmware_pending_rx_bytes || c->pending_rx_valid ||
        c->rx_data_lost) {
        return false;
    }
    const esp8266_connection_handle_t *target = &h->network.rx_target;
    if (target->session_id == c->handle.session_id &&
        target->generation == c->handle.generation && target->link_id == id) {
        return false;
    }
#if ESP8266_ENABLE_UDP
    if (c->datagram_count) {
        return false;
    }
#endif
    /* Reuse the initial storage geometry check with a local clean record. */
    const esp8266_connection_t clean = {.rx = c->rx};
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    if (c->rx_read_offset || c->rx_write_offset) {
        return false;
    }
#endif
    return esp8266_server_slot_ready(&clean, h->config.features);
}

static inline bool esp8266_server_accept_window(const esp8266_handle_t *h)
{
    const esp8266_server_state_t *s = &h->network.server;
    if (!s->inbound_owned || s->session_id != h->session_id ||
        !s->limit_confirmed || !s->port || !s->max_connections) {
        return false;
    }
    if (s->phase == ESP8266_SERVER_START) {
        /* Binding alone does not establish that START reached the wire. */
        return s->listener == ESP8266_LISTENER_POSSIBLE && s->active_id &&
            h->terminal.state == ESP8266_MAILBOX_RESERVED &&
            h->transaction.id == s->active_id && h->transaction.session_id == s->session_id &&
            h->transaction.wire_exposed;
    }
    return s->listener == ESP8266_LISTENER_ACTIVE &&
        (s->phase == ESP8266_SERVER_TIMEOUT || s->phase == ESP8266_SERVER_LISTENING ||
         s->phase == ESP8266_SERVER_STOP);
}

/* Caller has classified an explicit multi-link CONNECT at a trusted parser
 * line boundary. Exclusive server only: a conflicting record means the
 * table cannot safely identify this socket. Failure never replaces a record.
 */
static inline esp8266_status_t esp8266_server_accept(
    esp8266_handle_t *h, esp8266_link_id_t id)
{
    const esp8266_server_state_t *s = &h->network.server;
    const esp8266_connection_storage_t *storage = &h->config.network.connections;
    const uint32_t cap = ESP8266_FW_MULTI_CONNECTION | ESP8266_FW_ACTIVE_RX;
    if (!h->profile || h->profile->family != ESP8266_FIRMWARE_ESP_AT ||
        h->profile->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 ||
        !(h->profile->capabilities.known & h->profile->capabilities.supported &
          ESP8266_FW_TCP_SERVER) ||
        (h->firmware_caps.known & h->firmware_caps.supported & cap) != cap ||
        !(h->config.features & ESP8266_FEATURE_TCP) ||
        !h->network.table_valid || h->network.mode != ESP8266_CONNECTION_MODE_MULTIPLE ||
        h->network.rx_mode != ESP8266_RX_MODE_ACTIVE ||
        !h->network.remote_info_known || h->network.remote_info ||
        !esp8266_server_accept_window(h)) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    const size_t count = h->profile->limits.max_connections;
    if (!count || count > 5u || s->max_connections > count ||
        !storage->data || storage->capacity < count || (size_t)id >= count) {
        return ESP8266_ERROR_INVALID_CONFIG;
    }
#if ESP8266_ENABLE_SERVER_SHARED_RX
    const bool shared = esp8266_server_shared_rx(&h->config.network);
    /* No new lease while any earlier binary frame still owns the arena. */
    if (shared && (s->max_connections != 1u || h->network.rx_target.session_id ||
                   h->network.rx_target.generation)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
#endif
    size_t open = 0u;
    /* Inspect the complete declared table: find_link also searches all slots. */
    for (size_t i = 0u; i < storage->capacity; ++i) {
        const esp8266_connection_t *c = &storage->data[i];
#if ESP8266_ENABLE_SERVER_SHARED_RX
        /* Closed identities retain unread data. Never overwrite another lease,
         * even when the new firmware-assigned link differs from the old one. */
        if (shared && (c->buffered_rx_bytes || c->firmware_pending_rx_bytes ||
                       c->pending_rx_valid || c->rx_data_lost ||
                       c->rx_read_offset || c->rx_write_offset)) {
            return ESP8266_ERROR_CONNECTION_LOST;
        }
#endif
        if (c->state == ESP8266_CONNECTION_UNKNOWN &&
            !c->handle.generation && !c->handle.session_id) {
            continue;
        }
        if (i >= count || c->handle.session_id != h->session_id ||
            !c->handle.generation || (size_t)c->handle.link_id != i ||
            c->role != ESP8266_ROLE_SERVER_ACCEPTED || c->transport != ESP8266_TRANSPORT_TCP ||
            (c->state != ESP8266_CONNECTION_OPEN && c->state != ESP8266_CONNECTION_CLOSED)) {
            return ESP8266_ERROR_CONNECTION_LOST;
        }
        if (c->state == ESP8266_CONNECTION_OPEN) {
            ++open;
        }
    }
    esp8266_connection_t *c = &storage->data[id];
    if (open >= s->max_connections || !esp8266_server_reusable(h, c, id)) {
        return ESP8266_ERROR_CONNECTION_LOST;
    }
    const esp8266_generation_t generation = c->handle.generation + 1u;
    const esp8266_rx_config_t rx = c->rx;
    *c = (esp8266_connection_t){
        .handle = {h->session_id, generation, id}, .rx = rx,
        .state = ESP8266_CONNECTION_OPEN, .transport = ESP8266_TRANSPORT_TCP,
        .role = ESP8266_ROLE_SERVER_ACCEPTED, .local_port = s->port
    };
    return ESP8266_OK;
}

#endif /* ESP8266_ENABLE_TCP_SERVER */
#endif /* ESP8266_SERVER_LINKS_H */
