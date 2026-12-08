/** @file esp8266_server_state.h
 * @brief Pure internal TCP listener transition model; no UART or callbacks.
 */
#ifndef ESP8266_SERVER_STATE_H
#define ESP8266_SERVER_STATE_H

#include "esp8266_server.h"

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
    bool inbound_owned;
    bool limit_confirmed;
    bool timeout_confirmed;
} esp8266_server_state_t;

/* Zero-init once per proven new session; never clear to recover in-place. */
static inline esp8266_status_t esp8266_server_begin(
    esp8266_server_state_t *s, esp8266_session_id_t session)
{
    if (!s || !session) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (s->phase != ESP8266_SERVER_IDLE || s->session_id || s->inbound_owned ||
        s->active_id || s->last_id) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    *s = (esp8266_server_state_t){.session_id = session, .phase = ESP8266_SERVER_QUERY};
    return ESP8266_OK;
}

/* Return the next command only while no subtransaction owns the phase. */
static inline const esp8266_server_text_t *esp8266_server_next(
    const esp8266_server_state_t *s, const esp8266_server_plan_t *plan)
{
    if (!s || !plan || !s->session_id || s->active_id) {
        return NULL;
    }
    switch (s->phase) {
    case ESP8266_SERVER_QUERY: return &plan->query;
    case ESP8266_SERVER_LIMIT: return &plan->limit;
    case ESP8266_SERVER_START: return &plan->start;
    case ESP8266_SERVER_TIMEOUT: return &plan->timeout;
    case ESP8266_SERVER_STOP: return &plan->stop;
    default: return NULL;
    }
}

/* Bind an admitted child ID before process can expose any bytes to UART.
 * Caller must revalidate session, command, parser boundary and ownership.
 * No callback or processing may intervene between admission and binding.
 */
static inline esp8266_status_t esp8266_server_bind(
    esp8266_server_state_t *s, esp8266_session_id_t session,
    esp8266_transaction_id_t id)
{
    if (!s || !session || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (session != s->session_id || id <= s->last_id || s->active_id) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    switch (s->phase) {
    case ESP8266_SERVER_QUERY:
        s->evidence = ESP8266_SERVER_EVIDENCE_NONE;
        break;
    case ESP8266_SERVER_LIMIT:
        if (s->listener != ESP8266_LISTENER_ABSENT) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        break;
    case ESP8266_SERVER_START:
        if (s->listener != ESP8266_LISTENER_ABSENT || !s->limit_confirmed) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        s->inbound_owned = true;
        s->listener = ESP8266_LISTENER_POSSIBLE;
        break;
    case ESP8266_SERVER_TIMEOUT:
    case ESP8266_SERVER_STOP:
        if (!s->inbound_owned || s->listener != ESP8266_LISTENER_ACTIVE) {
            return ESP8266_ERROR_INVALID_STATE;
        }
        break;
    default:
        return ESP8266_ERROR_INVALID_STATE;
    }
    s->last_id = s->active_id = id;
    return ESP8266_OK;
}

/* Input is one complete parser text line, without CR/LF.
 * Only exact +CIPSERVER:0 proves absence. A present response is never
 * adopted, irrespective of optional port/type fields. Unknown or duplicate
 * evidence cannot authorize any mutating command.
 */
static inline esp8266_status_t esp8266_server_line(
    esp8266_server_state_t *s, esp8266_session_id_t session,
    esp8266_transaction_id_t id, const esp8266_const_buffer_t *line)
{
    static const uint8_t prefix[] = "+CIPSERVER:";
    const size_t n = sizeof(prefix) - 1u;
    if (!s || !line || !line->data || !id) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (s->phase != ESP8266_SERVER_QUERY || session != s->session_id ||
        id != s->active_id) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (line->length < n) {
        return ESP8266_ERROR_NO_DATA;
    }
    for (size_t i = 0u; i < n; ++i) {
        if (line->data[i] != prefix[i]) {
            return ESP8266_ERROR_NO_DATA;
        }
    }
    if (s->evidence != ESP8266_SERVER_EVIDENCE_NONE || line->length <= n) {
        s->evidence = ESP8266_SERVER_EVIDENCE_INVALID;
        return ESP8266_ERROR_PROTOCOL;
    }
    if (line->length == n + 1u && line->data[n] == '0') {
        s->evidence = ESP8266_SERVER_EVIDENCE_ABSENT;
        return ESP8266_OK;
    }
    /* A bare enabled flag is enough to refuse adoption. Optional suffix
     * is deliberately not interpreted as a verified endpoint.
     */
    if (line->data[n] == '1' &&
        (line->length == n + 1u ||
         (line->length > n + 2u && line->data[n + 1u] == ','))) {
        s->evidence = ESP8266_SERVER_EVIDENCE_PRESENT;
        return ESP8266_OK;
    }
    s->evidence = ESP8266_SERVER_EVIDENCE_INVALID;
    return ESP8266_ERROR_PROTOCOL;
}

/* A correlated terminal record is consumed exactly once. Return OK for
 * consumption, not for successful server setup. Only OK/SUCCEEDED with
 * untruncated evidence advances the model.
 */
static inline esp8266_status_t esp8266_server_finish(
    esp8266_server_state_t *s, const esp8266_transaction_result_t *r)
{
    if (!s || !r) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (!s->active_id || r->transaction_id != s->active_id ||
        r->session_id != s->session_id) {
        return ESP8266_ERROR_NO_DATA;
    }
    if (r->status == ESP8266_PENDING) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    const bool success = r->status == ESP8266_OK &&
        r->outcome == ESP8266_OUTCOME_SUCCEEDED && !r->response_truncated;
    s->active_id = 0u;
    switch (s->phase) {
    case ESP8266_SERVER_QUERY:
        if (success && s->evidence == ESP8266_SERVER_EVIDENCE_ABSENT) {
            s->listener = ESP8266_LISTENER_ABSENT;
            s->phase = ESP8266_SERVER_LIMIT;
        } else {
            s->listener = ESP8266_LISTENER_UNKNOWN;
            s->phase = ESP8266_SERVER_BLOCKED;
        }
        break;
    case ESP8266_SERVER_LIMIT:
        s->limit_confirmed = success;
        s->phase = success ? ESP8266_SERVER_START : ESP8266_SERVER_BLOCKED;
        break;
    case ESP8266_SERVER_START:
        if (success) {
            s->listener = ESP8266_LISTENER_ACTIVE;
            s->phase = ESP8266_SERVER_TIMEOUT;
        } else {
            s->listener = ESP8266_LISTENER_UNKNOWN;
            s->phase = ESP8266_SERVER_UNKNOWN;
        }
        break;
    case ESP8266_SERVER_TIMEOUT:
        s->timeout_confirmed = success;
        s->phase = success ? ESP8266_SERVER_LISTENING : ESP8266_SERVER_UNKNOWN;
        if (!success) {
            s->listener = ESP8266_LISTENER_UNKNOWN;
        }
        break;
    case ESP8266_SERVER_STOP:
        s->listener = success ? ESP8266_LISTENER_ABSENT : ESP8266_LISTENER_UNKNOWN;
        s->phase = success ? ESP8266_SERVER_STOPPED : ESP8266_SERVER_UNKNOWN;
        /* Existing sockets survive graceful listener deletion. */
        break;
    default:
        s->listener = ESP8266_LISTENER_UNKNOWN;
        s->phase = ESP8266_SERVER_UNKNOWN;
        return ESP8266_ERROR_INVALID_STATE;
    }
    return ESP8266_OK;
}

static inline esp8266_status_t esp8266_server_request_stop(esp8266_server_state_t *s)
{
    if (!s) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (s->active_id || s->phase != ESP8266_SERVER_LISTENING ||
        s->listener != ESP8266_LISTENER_ACTIVE || !s->inbound_owned) {
        return ESP8266_ERROR_INVALID_STATE;
    }
    s->phase = ESP8266_SERVER_STOP;
    return ESP8266_OK;
}

/* Session loss, unexpected CONNECT before START or other contradictory
 * evidence invalidates all observations. Retain the containment obligation.
 */
static inline void esp8266_server_invalidate(esp8266_server_state_t *s)
{
    if (s) {
        s->active_id = 0u;
        s->phase = ESP8266_SERVER_UNKNOWN;
        s->listener = ESP8266_LISTENER_UNKNOWN;
        s->evidence = ESP8266_SERVER_EVIDENCE_INVALID;
        s->limit_confirmed = false;
        s->timeout_confirmed = false;
    }
}

#endif /* ESP8266_ENABLE_TCP_SERVER */
#endif /* ESP8266_SERVER_STATE_H */
