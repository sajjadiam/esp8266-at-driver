/**
 * @file esp8266_response.h
 * @brief Internal ESP-AT text response classification (T02).
 * @note Only complete LINE tokens; not an application API.
 */
#ifndef ESP8266_RESPONSE_H
#define ESP8266_RESPONSE_H

#include "esp8266.h"

/** @brief Lexical token, not a transaction outcome. */
typedef enum {
    ESP8266_RESPONSE_INFORMATION = 0, /**< Unclassified line. */
    ESP8266_RESPONSE_OK, /**< Command completion candidate. */
    ESP8266_RESPONSE_ERROR, /**< Command failure candidate. */
    ESP8266_RESPONSE_FAIL, /**< Qualified legacy failure spelling. */
    ESP8266_RESPONSE_SEND_OK, /**< Stack send result candidate. */
    ESP8266_RESPONSE_SEND_FAIL, /**< Stack send failure candidate. */
    ESP8266_RESPONSE_READY, /**< Module ready notification. */
    ESP8266_RESPONSE_BUSY_PROCESSING, /**< Processing busy report. */
    ESP8266_RESPONSE_BUSY_SENDING, /**< Qualified sending busy spelling. */
    ESP8266_RESPONSE_WIFI_CONNECTED, /**< Station association. */
    ESP8266_RESPONSE_WIFI_DISCONNECT, /**< Station disassociation. */
    ESP8266_RESPONSE_WIFI_GOT_IP, /**< Station IPv4 report. */
    ESP8266_RESPONSE_WIFI_GOT_IPV6_LL, /**< Station link-local IPv6 report. */
    ESP8266_RESPONSE_WIFI_GOT_IPV6_GL, /**< Station global IPv6 report. */
    ESP8266_RESPONSE_CONNECT, /**< Connection established. */
    ESP8266_RESPONSE_CLOSED, /**< Connection ended. */
    ESP8266_RESPONSE_RESTART, /**< Restart warning. */
    ESP8266_RESPONSE_SEND_CANCELED, /**< Send cancellation report. */
    ESP8266_RESPONSE_AP_STATION, /**< Valid SoftAP peer notification, no link ID. */
    ESP8266_RESPONSE_RECV_BYTES, /**< AT port payload receipt; not a terminal result. */
    ESP8266_RESPONSE_SERVER_FULL, /**< Server capacity report, no link identity. */
    ESP8266_RESPONSE_ERROR_CODE, /**< Optional SYSLOG diagnostic, not terminal. */
    ESP8266_RESPONSE_LINK_DETAIL, /**< Unsupported alternate SYSMSG link report. */
    ESP8266_RESPONSE_MALFORMED /**< Recognized token with invalid fields. */
} esp8266_response_kind_t;

/** @brief Caller-qualified grammar and connection settings. */
typedef struct {
    esp8266_grammar_t grammar; /**< Qualified ESP-AT grammar only. */
    esp8266_link_id_t max_link_id; /**< Inclusive link ID limit. */
    bool multiple; /**< Observed multiplexing enabled. */
    bool connection_mode_known; /**< Connection settings are trustworthy. */
    bool allow_fail; /**< Explicit profile qualification of FAIL. */
    bool allow_busy_sending; /**< Explicit profile qualification of busy s.... */
} esp8266_response_policy_t;

/** @brief Classification without mutation or ownership transfer. */
typedef struct {
    esp8266_status_t status; /**< API validation result. */
    esp8266_response_kind_t kind; /**< Token classification. */
    esp8266_link_id_t link_id; /**< Valid only when link_id_valid. */
    bool link_id_valid; /**< Connection ID established by grammar. */
    uint32_t error_code; /**< Valid only for ERROR_CODE. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    uint32_t recv_bytes; /**< Valid only for RECV_BYTES. */
#endif
} esp8266_response_result_t;

/**
 * @brief Classify one complete, length-delimited text line.
 * @param[in] line Readable LINE span, no CR/LF terminator needed.
 * @param[in] policy Qualified grammar and observed connection mode.
 * @return OK with token (possibly INFORMATION or MALFORMED), INVALID_ARG for
 *     invalid descriptors, UNSUPPORTED for unqualified grammar.
 * @warning Never call on binary payload or treat a token as transaction completion.
 *     No clock, callbacks, retained pointers or state changes. Unknown lines are
 *     not necessarily safe to ignore. Caller resolves ownership and phase.
 */
esp8266_response_result_t esp8266_response_classify(
    const esp8266_const_buffer_t *line,
    const esp8266_response_policy_t *policy
);

#endif
