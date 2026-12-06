/**
 * @file esp8266_transaction.h
 * @brief Internal standard command execution primitives (T03).
 * @note Serialized owner only; no terminal publication or public process executor.
 */
#ifndef ESP8266_TRANSACTION_H
#define ESP8266_TRANSACTION_H

#include "esp8266_io.h"
#include "esp8266_response.h"

/** @brief Validated completion candidate; PENDING means no terminal candidate. */
typedef struct {
    esp8266_status_t status; /**< Candidate status or execution error. */
    esp8266_outcome_t outcome; /**< Known only for qualified OK/ERROR/FAIL. */
} esp8266_transaction_decision_t;

/**
 * @brief Offer one bounded prefix of an admitted standard command.
 * @param[in,out] handle Current READY session with reserved mailbox.
 * @param[in] now Fresh monotonic time, sampled after RX fault observation and parser guard.
 * @param[in] max_bytes Remaining TX byte budget.
 * @return Validated accepted prefix and status; OK may be partial, BUSY or NO_DATA
 *     indicates no progress. On complete positive acceptance enter WAIT_RESPONSE.
 * @details Accounts accepted bytes even on UART error. Preserves overall deadline,
 *     exposure and quiescence. Never offers bytes after cancellation or expiry.
 *     Retained RX or incomplete framing defers TX; caller drains/guards RX first.
 * @warning Only OK_ERROR completion is supported here. Caller must immediately
 *     handle errors other than BUSY/NO_DATA; no automatic retry after errors.
 *     Check time and faults again after callback before further protocol work.
 */
esp8266_io_tx_result_t esp8266_transaction_command_step(
    esp8266_handle_t *handle,
    esp8266_time_t now,
    size_t max_bytes
);

/**
 * @brief Qualify a classified LINE as a standard command completion candidate.
 * @param[in] handle Current READY session, reserved mailbox, WAIT_RESPONSE.
 * @param[in] response Fresh, profile-qualified classification from T02.
 * @param[in] now Fresh monotonic time after RX observation and parser guard.
 * @return OK/SUCCEEDED or ERROR_FIRMWARE/FAILED for qualified final responses;
 *     PENDING/UNKNOWN for information or ordinary URCs, error/UNKNOWN otherwise.
 * @note Pure decision; caller must dispatch URCs/information separately and publish
 *     terminal candidate exactly once before processing more input. No quiescence
 *     proof, response storage, fault publication or cancellation resolution here.
 */
esp8266_transaction_decision_t esp8266_transaction_response(
    const esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
);

#endif /* ESP8266_TRANSACTION_H */
