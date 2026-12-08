/** @file esp8266_server_types.h
 * @brief Private listener storage types; included by esp8266.h after base types.
 * @note Not a standalone public header or application API.
 */
#ifndef ESP8266_SERVER_TYPES_H
#define ESP8266_SERVER_TYPES_H

#if ESP8266_ENABLE_TCP_SERVER
typedef enum {
    ESP8266_SERVER_IDLE = 0,
    ESP8266_SERVER_QUERY,
    ESP8266_SERVER_LIMIT,
    ESP8266_SERVER_START,
    ESP8266_SERVER_TIMEOUT,
    ESP8266_SERVER_LISTENING,
    ESP8266_SERVER_STOP,
    ESP8266_SERVER_STOPPED,
    ESP8266_SERVER_BLOCKED,
    ESP8266_SERVER_UNKNOWN
} esp8266_server_phase_t;

typedef enum {
    ESP8266_LISTENER_UNKNOWN = 0,
    ESP8266_LISTENER_ABSENT,
    ESP8266_LISTENER_POSSIBLE,
    ESP8266_LISTENER_ACTIVE
} esp8266_listener_state_t;

typedef enum {
    ESP8266_SERVER_EVIDENCE_NONE = 0,
    ESP8266_SERVER_EVIDENCE_ABSENT,
    ESP8266_SERVER_EVIDENCE_PRESENT,
    ESP8266_SERVER_EVIDENCE_INVALID
} esp8266_server_evidence_t;

/* The executor owns the immutable plan and the serialized driver session.
 * The ownership flag means route/contain possible inbound links; it does
 * not authorize publishing a socket without separately validating its ID.
 */
typedef struct {
    esp8266_session_id_t session_id;
    esp8266_transaction_id_t last_id;
    esp8266_transaction_id_t active_id;
    esp8266_server_phase_t phase;
    esp8266_listener_state_t listener;
    esp8266_server_evidence_t evidence;
    uint16_t port; /**< Executor-owned immutable local port. */
    uint16_t max_connections; /**< Executor-owned concurrent limit. */
    bool inbound_owned;
    bool limit_confirmed;
    bool timeout_confirmed;
} esp8266_server_state_t;

#endif /* ESP8266_ENABLE_TCP_SERVER */
#endif /* ESP8266_SERVER_TYPES_H */
