/**
 * @file esp8266_parser.h
 * @brief Internal streaming parser contract (P01 text framing and P02 prompt recognition).
 * @note Not an application API. Owner context only; no ISR calls or reentry.
 */
#ifndef ESP8266_PARSER_H
#define ESP8266_PARSER_H

#include "esp8266.h"

/** @brief Result of offering one octet to the text framer. */
typedef enum {
    ESP8266_PARSE_MORE = 0, /**< Consumed; no complete token. */
    ESP8266_PARSE_LINE, /**< Consumed; complete nonempty CR/LF-delimited line. */
    ESP8266_PARSE_HEADER, /**< Consumed prefix; stop until header handling exists. */
    ESP8266_PARSE_BLOCKED, /**< Not consumed; parser is outside TEXT. */
    ESP8266_PARSE_INVALID_ARG, /**< Not consumed; invalid storage or context. */
    ESP8266_PARSE_FRAMING_ERROR, /**< Consumed offending byte; now LOST. */
    ESP8266_PARSE_LINE_OVERFLOW, /**< Consumed offending byte; now LOST. */
    ESP8266_PARSE_PROMPT /**< Consumed one expected leading prompt; no line bytes. */
} esp8266_parse_kind_t;

/** @brief Text framer step result; data resides in the supplied line buffer. */
typedef struct {
    size_t length; /**< LINE or HEADER bytes; zero otherwise. */
    esp8266_parse_kind_t kind; /**< Step result. */
} esp8266_parse_result_t;

/**
 * @brief Consume at most one byte of a trusted normal-mode text stream.
 * @details Strict CR/LF framing; empty lines are skipped, CR/LF not stored. HT and
 *     non-ASCII bytes are opaque text; other control bytes are rejected. A leading
 *     prompt is emitted only when prompt_expected is true; otherwise causes LOST.
 *     No whitespace or CR/LF following the prompt is consumed implicitly. Known data
 *     prefixes (+IPD and +CIPRECVDATA) transfer ownership to HEADER before any delimiter or
 *     payload is consumed, including passive +IPD notifications. This recognition
 *     is mandatory even in network-disabled builds. No recovery or header execution.
 * @param[in,out] parser Private parser context; initialized at a trusted boundary.
 * @param[in] line Valid, disjoint, writable line buffer with positive capacity.
 * @param[in] byte Next stream octet.
 * @param[in] prompt_expected Permission from the transaction dispatcher for this byte.
 *     Requires qualified grammar, valid synchronized boundary, and an eligible send phase.
 *     The caller must revoke permission after dispatching a PROMPT token, before feeding
 *     another byte. The framer does not authenticate a transaction or authorize payload TX.
 * @return Result by value. LINE and HEADER expose line->data[0..length); no NUL.
 *     LINE resets line_length; view valid until the next parser mutation. HEADER
 *     retains line_length and blocks further text input. PROMPT has zero length,
 *     leaves TEXT at an empty boundary, and must be dispatched immediately.
 *     BLOCKED/INVALID_ARG do not consume the byte. All other results consume exactly one byte.
 * @note Requires a qualified text grammar with no other data-bearing reports.
 *     Do not feed arbitrary/unsynchronized UART, boot logs, or passthrough data.
 *     Caller must account for consumed bytes, handle LOST and dispatch tokens
 *     before continuing. This primitive does not modify lifecycle, fault, timers,
 *     statistics, or retained RX chunk indices. No automatic resynchronization.
 */
esp8266_parse_result_t esp8266_parser_text_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    uint8_t byte,
    bool prompt_expected
);

/** @brief Result of appending one decimal digit. */
typedef enum {
    ESP8266_DECIMAL_OK = 0, /**< Digit accepted. */
    ESP8266_DECIMAL_INVALID, /**< Not a decimal digit or invalid arguments. */
    ESP8266_DECIMAL_OVERFLOW /**< Numeric limit exceeded. */
} esp8266_decimal_result_t;

/**
 * @brief Append one ASCII decimal digit without arithmetic overflow.
 * @param[in,out] value Accumulator initialized to zero by the caller.
 * @param[in] maximum Inclusive field limit.
 * @param[in] byte Next ASCII digit.
 * @return Result; accumulator unchanged on rejection.
 * @note Caller must enforce a nonempty field, digit count, and delimiters.
 */
esp8266_decimal_result_t esp8266_parser_decimal_step(
    uint32_t *value,
    uint32_t maximum,
    uint8_t byte
);

#endif
