/**
 * @file esp8266_gmr.h
 * @brief Internal bounded GMR identity extraction (T08C3A).
 * @note Complete pre-profile LINE tokens only, not a public application API.
 */
#ifndef ESP8266_GMR_H
#define ESP8266_GMR_H

#include "esp8266.h"

/** @brief Lifetime of one response accumulator. */
typedef enum {
    ESP8266_GMR_IDLE = 0,
    ESP8266_GMR_COLLECTING,
    ESP8266_GMR_DONE,
    ESP8266_GMR_FAILED
} esp8266_gmr_phase_t;

/** @brief Observed fields; none of these bits qualify a firmware profile. */
#define ESP8266_GMR_AT_VERSION  (UINT8_C(1) << 0)
#define ESP8266_GMR_SDK_VERSION (UINT8_C(1) << 1)
#define ESP8266_GMR_COMPILE     (UINT8_C(1) << 2)
#define ESP8266_GMR_BIN_VERSION (UINT8_C(1) << 3)

/** @brief Private candidate; caller owns exact identity storage. */
typedef struct {
    esp8266_firmware_info_t info;
    esp8266_buffer_t identity; /**< Borrowed writable transcript buffer. */
    size_t used; /**< Complete identity lines including CR/LF, no NUL. */
    esp8266_gmr_phase_t phase;
    uint8_t seen;
    bool echo_seen;
    bool esp8266_marker; /**< Exact target marker in AT metadata, not hardware proof. */
} esp8266_gmr_context_t;

/**
 * @brief Bind disjoint caller-owned identity storage and start a fresh candidate.
 * @return OK or INVALID_ARG without mutation on rejection.
 * @details Does not erase storage. Caller must ensure context, storage and future LINE
 *     spans are mutually disjoint. No heap, callbacks or handle mutation.
 */
esp8266_status_t esp8266_gmr_begin(
    esp8266_gmr_context_t *context,
    const esp8266_buffer_t *identity
);

/**
 * @brief Consume one complete GMR LINE token (CR/LF excluded).
 * @return PENDING for recognized metadata/echo/empty, OK on terminal with mandatory
 *     fields, PROTOCOL for malformed, duplicate or unrecognized lines, BUFFER_OVERFLOW
 *     when exact identity cannot fit. Fatal wire errors make the candidate FAILED.
 * @details Preserve recognized metadata byte-for-byte, append canonical CR/LF,
 *     exclude optional leading echo, empty lines and terminal. Accept fields in any
 *     order once each. AT/SDK/compile mandatory; Bin optional for unqualified legacy
 *     diagnostics. Numeric versions are unsigned 16-bit components with 3..4
 *     components (SDK 2..4, optional v). Preserve suffixes verbatim. No truncation,
 *     fuzzy identity, inferred capabilities or profile selection. ESP-AT candidate
 *     family requires all four fields and an exact ESP8266 marker in AT metadata.
 *     Otherwise family UNKNOWN; even candidate family is not qualification.
 *     Caller must prove command ownership and terminal timing before calling.
 *     Only DONE exposes a complete candidate; partial candidates are never published.
 *     Rejected wire line does not alter prior metadata or transcript bytes.
 */
esp8266_status_t esp8266_gmr_line(
    esp8266_gmr_context_t *context,
    const esp8266_const_buffer_t *line
);

#endif
