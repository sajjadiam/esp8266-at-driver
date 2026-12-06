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

    return esp8266_response_connection(line, policy);
}
