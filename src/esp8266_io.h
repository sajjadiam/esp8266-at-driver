/**
 * @file esp8266_io.h
 * @brief Internal bounded UART port operations (T01).
 * @note Serialized owner only. Not a public application API.
 */
#ifndef ESP8266_IO_H
#define ESP8266_IO_H

#include "esp8266.h"

/** @brief Validated RX observation, including bytes retired but not usable on fault. */
typedef struct {
    size_t count; /**< Copied bytes, even when discarded; zero on invalid backend result. */
    uint32_t faults; /**< Reported sticky bits, including unknown bits. */
    esp8266_status_t status; /**< Observation result. */
} esp8266_io_rx_result_t;

/** @brief Validated TX copy-accept result. */
typedef struct {
    size_t accepted; /**< Definitely accepted prefix; zero on invalid backend result. */
    esp8266_status_t status; /**< Observation result, not a transaction outcome. */
} esp8266_io_tx_result_t;

/**
 * @brief Observe faults and optionally refill the exhausted retained RX chunk once.
 * @param[in,out] handle Bound instance; RX workspace must be valid.
 * @param[in] max_bytes Maximum bytes to remove from backend, not parser work.
 * @return OK for a clean observation (including zero bytes), ERROR_BUSY for backend BUSY,
 *     SYNC_LOST for an already LOST parser on clean observation, or a specific error.
 * @details Retained bytes, zero budget or LOST force a NULL/zero status-only call.
 *     Valid error/fault results report copied count for work accounting, discard the entire
 *     retained chunk and enter sticky LOST. Invalid backend results report no trusted count.
 *     BUSY is not a fault; retained bytes remain available to the parser.
 *     Does not publish fault, invalidate session, sample time or change lifecycle.
 * @warning Caller must stop normal processing on failure other than BUSY, and propagate
 *     failure immediately.
 */
esp8266_io_rx_result_t esp8266_io_rx(
    esp8266_handle_t *handle,
    size_t max_bytes
);

/**
 * @brief Offer a bounded prefix once, without changing transaction offsets or phase.
 * @param[in,out] handle Bound instance.
 * @param[in] source Valid borrowed span, disjoint from mutable driver/backend storage
 *     except designated command/payload staging; NULL data allowed only for empty span.
 * @param[in] max_bytes Maximum newly accepted bytes.
 * @param[in] transaction_owned True for a reserved public transaction in a TX phase; false
 *     requires an empty mailbox and independently authorized internal work.
 * @return OK for valid positive acceptance, ERROR_NO_DATA for empty offer, ERROR_BUSY
 *     for zero progress, ERROR_UART for backend ERROR, ERROR_PORT for invalid result.
 * @details Arms quiescence and, if transaction_owned, wire exposure before the callback.
 *     Only valid BUSY restores prior flags; OK/0 has no explicit no-side-effect guarantee
 *     in the port contract, so conservatively retains uncertainty. Valid ERROR reports
 *     accepted prefix; invalid results have no trusted count. No callback for empty offer.
 * @warning Caller authorizes TX phase, checks deadlines, cancellation and RX faults before
 *     calling, accounts accepted prefix even on ERROR, and handles faults before further TX.
 *     Not a retry or wire-completion primitive. No clock or lifecycle changes.
 */
esp8266_io_tx_result_t esp8266_io_tx(
    esp8266_handle_t *handle,
    const esp8266_const_buffer_t *source,
    size_t max_bytes,
    bool transaction_owned
);

/**
 * @brief Observe retirement of old TX, at most one optional callback.
 * @param[in,out] handle Bound instance.
 * @return OK if no uncertainty or backend proves quiescence, ERROR_BUSY while pending,
 *     ERROR_UNSUPPORTED if proof is unavailable, ERROR_PORT on backend error.
 * @note Only clears tx_quiescence_required on proof; never clears transaction.wire_exposed.
 *     No abort, clock, lifecycle or transaction transition.
 */
esp8266_status_t esp8266_io_tx_quiesce(esp8266_handle_t *handle);

#endif /* ESP8266_IO_H */
