/**
 * @file esp8266_response.c
 * @brief Exact bounded response token classification (T02).
 */
#include "esp8266_response.h"
#include "esp8266_parser.h"

/** @brief Immutable spelling descriptor. */
typedef struct {
    const char *text;
    size_t length;
    esp8266_response_kind_t kind;
} esp8266_response_literal_t;

#define ESP8266_RESPONSE_LITERAL(text_, kind_) \
    { (text_), sizeof(text_) - 1u, (kind_) }

static const esp8266_response_literal_t esp8266_response_literals[] = {
    ESP8266_RESPONSE_LITERAL("OK", ESP8266_RESPONSE_OK),
    ESP8266_RESPONSE_LITERAL("ERROR", ESP8266_RESPONSE_ERROR),
    ESP8266_RESPONSE_LITERAL("FAIL", ESP8266_RESPONSE_FAIL),
    ESP8266_RESPONSE_LITERAL("SEND OK", ESP8266_RESPONSE_SEND_OK),
    ESP8266_RESPONSE_LITERAL("SEND FAIL", ESP8266_RESPONSE_SEND_FAIL),
    ESP8266_RESPONSE_LITERAL("ready", ESP8266_RESPONSE_READY),
    ESP8266_RESPONSE_LITERAL("busy p...", ESP8266_RESPONSE_BUSY_PROCESSING),
    ESP8266_RESPONSE_LITERAL("busy s...", ESP8266_RESPONSE_BUSY_SENDING),
    ESP8266_RESPONSE_LITERAL("WIFI CONNECTED", ESP8266_RESPONSE_WIFI_CONNECTED),
    ESP8266_RESPONSE_LITERAL("WIFI DISCONNECT", ESP8266_RESPONSE_WIFI_DISCONNECT),
    ESP8266_RESPONSE_LITERAL("WIFI GOT IP", ESP8266_RESPONSE_WIFI_GOT_IP),
    ESP8266_RESPONSE_LITERAL("WIFI GOT IPv6 LL", ESP8266_RESPONSE_WIFI_GOT_IPV6_LL),
    ESP8266_RESPONSE_LITERAL("WIFI GOT IPv6 GL", ESP8266_RESPONSE_WIFI_GOT_IPV6_GL),
    ESP8266_RESPONSE_LITERAL("Will force to restart!!!", ESP8266_RESPONSE_RESTART),
    ESP8266_RESPONSE_LITERAL("SEND Canceled", ESP8266_RESPONSE_SEND_CANCELED)
};

/* Compare exact bytes without requiring a terminator. */
static bool esp8266_response_equal(
    const esp8266_const_buffer_t *line,
    const char *text,
    size_t length
)
{
    if (line->length != length) {
        return false;
    }

    for (size_t i = 0u; i < length; ++i) {
        if (line->data[i] != (uint8_t)text[i]) {
            return false;
        }
    }

    return true;
}

/* Match the documented SYSLOG prefix and exactly eight hexadecimal digits.
 * The current firmware category is 0x01; zero is reserved as no evidence. */
static esp8266_response_result_t esp8266_response_error_code(const esp8266_const_buffer_t *line)
{
    esp8266_response_result_t result = {.kind = ESP8266_RESPONSE_INFORMATION};
    if (line->length < 9u || line->data[0] != (uint8_t)'E') {
        return result;
    }
    const esp8266_const_buffer_t prefix = {line->data, 9u};
    if (!esp8266_response_equal(&prefix, "ERR CODE:", 9u)) {
        return result;
    }
    result.kind = ESP8266_RESPONSE_MALFORMED;
    if (line->length != 19u || line->data[9] != (uint8_t)'0' ||
        line->data[10] != (uint8_t)'x') {
        return result;
    }
    uint32_t code = 0u;
    for (size_t i = 11u; i < line->length; ++i) {
        const uint8_t ch = line->data[i];
        uint32_t digit;
        if (ch >= '0' && ch <= '9') {
            digit = (uint32_t)(ch - '0');
        } else if (ch >= 'a' && ch <= 'f') {
            digit = (uint32_t)(ch - 'a') + 10u;
        } else if (ch >= 'A' && ch <= 'F') {
            digit = (uint32_t)(ch - 'A') + 10u;
        } else {
            return result;
        }
        code = (code << 4u) | digit;
    }
    if ((code >> 24u) == 1u) {
        result.kind = ESP8266_RESPONSE_ERROR_CODE;
        result.error_code = code;
    }
    return result;
}

/* Recognize the bounded set of fixed spellings. */
static esp8266_response_kind_t esp8266_response_fixed(
    const esp8266_const_buffer_t *line,
    const esp8266_response_policy_t *policy
)
{
    for (size_t i = 0u; i < sizeof(esp8266_response_literals) /
            sizeof(esp8266_response_literals[0]); ++i) {
        const esp8266_response_literal_t *entry = &esp8266_response_literals[i];

        if (esp8266_response_equal(line, entry->text, entry->length)) {
            if ((entry->kind == ESP8266_RESPONSE_FAIL && !policy->allow_fail) ||
                (entry->kind == ESP8266_RESPONSE_BUSY_SENDING &&
                 !policy->allow_busy_sending)) {
                return ESP8266_RESPONSE_INFORMATION;
            }

            return entry->kind;
        }
    }

    return ESP8266_RESPONSE_INFORMATION;
}

#if ESP8266_ENABLE_WIFI_AP
/* The wire fields are quoted; MAC is six two-digit hexadecimal octets. */
static bool esp8266_response_ap_mac(const uint8_t *data, size_t length)
{
    if (length < 19u || data[0] != (uint8_t)'"' || data[18] != (uint8_t)'"') {
        return false;
    }
    for (size_t i = 0u; i < 17u; ++i) {
        const uint8_t ch = data[i + 1u];
        if (i % 3u == 2u) {
            if (ch != (uint8_t)':') {
                return false;
            }
        } else if (!((ch >= (uint8_t)'0' && ch <= (uint8_t)'9') ||
            (ch >= (uint8_t)'a' && ch <= (uint8_t)'f') ||
            (ch >= (uint8_t)'A' && ch <= (uint8_t)'F'))) {
            return false;
        }
    }
    return true;
}

/* Validate all four bounded decimal octets and the exact closing quote. */
static bool esp8266_response_ap_ipv4(const uint8_t *data, size_t length)
{
    if (length < 9u || length > 17u ||
        data[0] != (uint8_t)'"' || data[length - 1u] != (uint8_t)'"') {
        return false;
    }
    size_t pos = 1u;
    for (size_t octet = 0u; octet < 4u; ++octet) {
        uint32_t value = 0u;
        size_t digits = 0u;
        while (pos < length - 1u && data[pos] != (uint8_t)'.') {
            if (++digits > 3u || esp8266_parser_decimal_step(&value, 255u,
                data[pos++]) != ESP8266_DECIMAL_OK) {
                return false;
            }
        }
        if (!digits) {
            return false;
        }
        if (octet < 3u) {
            if (pos == length - 1u) {
                return false;
            }
            ++pos;
        }
    }
    return pos == length - 1u;
}

/* Recognize only the documented SoftAP notifications, not arbitrary + lines. */
static esp8266_response_kind_t esp8266_response_ap(const esp8266_const_buffer_t *line)
{
    static const esp8266_response_literal_t prefixes[] = {
        ESP8266_RESPONSE_LITERAL("+STA_CONNECTED:", ESP8266_RESPONSE_AP_STATION),
        ESP8266_RESPONSE_LITERAL("+STA_DISCONNECTED:", ESP8266_RESPONSE_AP_STATION),
        ESP8266_RESPONSE_LITERAL("+DIST_STA_IP:", ESP8266_RESPONSE_AP_STATION)
    };
    if (!line->length || line->data[0] != (uint8_t)'+') {
        return ESP8266_RESPONSE_INFORMATION;
    }
    for (size_t i = 0u; i < sizeof(prefixes) / sizeof(prefixes[0]); ++i) {
        const size_t n = prefixes[i].length;
        if (line->length < n) {
            continue;
        }
        const esp8266_const_buffer_t prefix = {line->data, n};
        if (!esp8266_response_equal(&prefix, prefixes[i].text, n)) {
            continue;
        }
        const uint8_t *data = line->data + n;
        const size_t length = line->length - n;
        if (!esp8266_response_ap_mac(data, length)) {
            return ESP8266_RESPONSE_MALFORMED;
        }
        if (i == 2u) {
            if (length <= 20u || data[19] != (uint8_t)',' ||
                !esp8266_response_ap_ipv4(data + 20u, length - 20u)) {
                return ESP8266_RESPONSE_MALFORMED;
            }
        } else if (length != 19u) {
            return ESP8266_RESPONSE_MALFORMED;
        }
        return prefixes[i].kind;
    }
    return ESP8266_RESPONSE_INFORMATION;
}
#endif

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/* Exact length-delimited AT-port receipt, not a send completion. */
static esp8266_response_result_t esp8266_response_recv(const esp8266_const_buffer_t *line)
{
    esp8266_response_result_t result = {.kind = ESP8266_RESPONSE_INFORMATION};
    if (line->length < 5u || line->data[0] != (uint8_t)'R') {
        return result;
    }
    const esp8266_const_buffer_t prefix = {line->data, 5u};
    if (!esp8266_response_equal(&prefix, "Recv ", 5u)) {
        return result;
    }
    result.kind = ESP8266_RESPONSE_MALFORMED;
    if (line->length < 12u || line->length > 21u) {
        return result;
    }
    const size_t end = line->length - 6u;
    const esp8266_const_buffer_t suffix = {line->data + end, 6u};
    if (!esp8266_response_equal(&suffix, " bytes", 6u)) {
        return result;
    }
    uint32_t count = 0u;
    for (size_t i = 5u; i < end; ++i) {
        if (esp8266_parser_decimal_step(&count, UINT32_MAX, line->data[i]) !=
            ESP8266_DECIMAL_OK) {
            return result;
        }
    }
    result.kind = ESP8266_RESPONSE_RECV_BYTES;
    result.recv_bytes = count;
    return result;
}
#endif

#if ESP8266_ENABLE_TCP_SERVER
/* ESP-AT 2.3 server capacity report; count is not a socket identity. */
static esp8266_response_kind_t esp8266_response_server_full(
    const esp8266_const_buffer_t *line, const esp8266_response_policy_t *policy)
{
    if (policy->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 ||
        line->length < 5u || line->data[0] != (uint8_t)'H') {
        return ESP8266_RESPONSE_INFORMATION;
    }
    const esp8266_const_buffer_t prefix = {line->data, 5u};
    if (!esp8266_response_equal(&prefix, "Have ", 5u)) {
        return ESP8266_RESPONSE_INFORMATION;
    }
    if (line->length < 18u || line->length > 23u ||
        !policy->connection_mode_known || !policy->multiple) {
        return ESP8266_RESPONSE_MALFORMED;
    }
    const size_t end = line->length - 12u;
    const esp8266_const_buffer_t suffix = {line->data + end, 12u};
    if (!esp8266_response_equal(&suffix, " Connections", 12u)) {
        return ESP8266_RESPONSE_MALFORMED;
    }
    const uint32_t limit = (uint32_t)policy->max_link_id + 1u;
    uint32_t count = 0u;
    for (size_t i = 5u; i < end; ++i) {
        if (esp8266_parser_decimal_step(&count, limit, line->data[i]) != ESP8266_DECIMAL_OK) {
            return ESP8266_RESPONSE_MALFORMED;
        }
    }
    return count ? ESP8266_RESPONSE_SERVER_FULL : ESP8266_RESPONSE_MALFORMED;
}
#endif

/* Recognize exact connection suffix, with optional comma-delimited ID. */
static esp8266_response_kind_t esp8266_response_connection_suffix(
    const esp8266_const_buffer_t *line,
    size_t *digits
)
{
    static const esp8266_response_literal_t suffixes[] = {
        ESP8266_RESPONSE_LITERAL("CONNECT", ESP8266_RESPONSE_CONNECT),
        ESP8266_RESPONSE_LITERAL("CLOSED", ESP8266_RESPONSE_CLOSED)
    };

    if (!line->length || (line->data[0] != (uint8_t)'C' &&
        line->data[0] != (uint8_t)',' &&
        (line->data[0] < (uint8_t)'0' || line->data[0] > (uint8_t)'9'))) {
        return ESP8266_RESPONSE_INFORMATION;
    }

    for (size_t i = 0u; i < sizeof(suffixes) / sizeof(suffixes[0]); ++i) {
        const size_t length = suffixes[i].length;
        if (line->length < length) {
            continue;
        }

        const size_t start = line->length - length;
        const esp8266_const_buffer_t tail = {line->data + start, length};
        if (esp8266_response_equal(&tail, suffixes[i].text, length) &&
            (!start || (line->data[0] != (uint8_t)'C' &&
             line->data[start - 1u] == (uint8_t)','))) {
            *digits = start;
            return suffixes[i].kind;
        }
    }

    return ESP8266_RESPONSE_INFORMATION;
}

/* Validate connection mode and a bounded unsigned link ID. */
static esp8266_response_result_t esp8266_response_connection(
    const esp8266_const_buffer_t *line,
    const esp8266_response_policy_t *policy
)
{
    size_t prefix = 0u;
    esp8266_response_result_t result = {
        .kind = esp8266_response_connection_suffix(line, &prefix)
    };
    uint32_t id = 0u;

    if (result.kind == ESP8266_RESPONSE_INFORMATION || !policy->connection_mode_known) {
        result.kind = ESP8266_RESPONSE_INFORMATION;
        return result;
    }

    if ((!policy->multiple && prefix) || (policy->multiple && !prefix) ||
        (prefix && (prefix < 2u || prefix > 6u))) {
        result.kind = ESP8266_RESPONSE_MALFORMED;
        return result;
    }

    for (size_t i = 0u; prefix && i < prefix - 1u; ++i) {
        if (esp8266_parser_decimal_step(&id, policy->max_link_id, line->data[i]) !=
            ESP8266_DECIMAL_OK) {
            result.kind = ESP8266_RESPONSE_MALFORMED;
            return result;
        }
    }

    result.link_id = (esp8266_link_id_t)id;
    result.link_id_valid = true;
    return result;
}

/* =========================================================================
 * Internal T02: esp8266_response_classify
 * ========================================================================= */
esp8266_response_result_t esp8266_response_classify(
    const esp8266_const_buffer_t *line,
    const esp8266_response_policy_t *policy
)
{
    if (!line || !policy || (!line->data && line->length)) {
        return (esp8266_response_result_t){.status = ESP8266_ERROR_INVALID_ARG};
    }

    if (policy->grammar != ESP8266_GRAMMAR_ESP_AT_2_3 &&
        policy->grammar != ESP8266_GRAMMAR_ESP_AT_2_2) {
        return (esp8266_response_result_t){.status = ESP8266_ERROR_UNSUPPORTED};
    }

    const esp8266_response_kind_t kind = esp8266_response_fixed(line, policy);
    if (kind != ESP8266_RESPONSE_INFORMATION) {
        return (esp8266_response_result_t){.kind = kind};
    }

#if ESP8266_ENABLE_WIFI_AP
    const esp8266_response_kind_t ap = esp8266_response_ap(line);
    if (ap != ESP8266_RESPONSE_INFORMATION) {
        return (esp8266_response_result_t){.kind = ap};
    }
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    const esp8266_response_result_t recv = esp8266_response_recv(line);
    if (recv.kind != ESP8266_RESPONSE_INFORMATION) {
        return recv;
    }
#endif
#if ESP8266_ENABLE_TCP_SERVER
    const esp8266_response_kind_t full = esp8266_response_server_full(line, policy);
    if (full != ESP8266_RESPONSE_INFORMATION) {
        return (esp8266_response_result_t){.kind = full};
    }
#endif
    if (policy->grammar == ESP8266_GRAMMAR_ESP_AT_2_3) {
        const esp8266_response_result_t diagnostic = esp8266_response_error_code(line);
        if (diagnostic.kind != ESP8266_RESPONSE_INFORMATION) {
            return diagnostic;
        }
#if ESP8266_ENABLE_NETWORK
        if (line->length >= 11u && line->data[0] == (uint8_t)'+') {
            const esp8266_const_buffer_t prefix = {line->data, 11u};
            if (esp8266_response_equal(&prefix, "+LINK_CONN:", 11u)) {
                return (esp8266_response_result_t){.kind = ESP8266_RESPONSE_LINK_DETAIL};
            }
        }
#endif
    }
    return esp8266_response_connection(line, policy);
}
