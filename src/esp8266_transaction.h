/**
 * @file esp8266_transaction.h
 * @brief Internal command and normal-mode send execution primitives (T03/T04).
 * @note Serialized owner only; no public process executor.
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

/** @brief Clean RX boundary or drained, accepted partial command echo. */
bool esp8266_transaction_command_boundary(const esp8266_handle_t *handle);

/**
 * @brief Offer one bounded prefix of an admitted standard or qualified send command.
 * @param[in,out] handle Current READY session with reserved mailbox.
 * @param[in] now Fresh monotonic time, sampled after RX fault observation and parser guard.
 * @param[in] max_bytes Remaining TX byte budget.
 * @return Validated accepted prefix and status; OK may be partial, BUSY or NO_DATA
 *     indicates no progress. On complete positive acceptance enter WAIT_RESPONSE.
 * @details Accounts accepted bytes even on UART error. Preserves overall deadline,
 *     exposure and quiescence. Never offers bytes after cancellation or expiry.
 *     Retained RX or incomplete framing defers TX except a qualified partial
 *     command echo; caller drains/guards RX first.
 * @warning PROMPT_SEND requires a requalified TCP/TLS or fixed-peer UDP target. Caller must immediately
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

#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
/** @brief Resolve a unique open send target in the current qualified session.
 * @note Internal only; caller has validated handle/profile. No I/O, mutation or
 *     retained pointer across owner steps. Admission checks stream/datagram
 *     selection; execution rechecks the captured session and generation.
 */
const esp8266_connection_t *esp8266_transaction_send_target(
    const esp8266_handle_t *handle, uint32_t link);

#if ESP8266_ENABLE_UDP
/** @brief Shared fixed-peer UDP capability and active RX qualification. */
bool esp8266_udp_qualified(const esp8266_handle_t *h, const esp8266_connection_t *c);
#endif

/**
 * @brief Qualify one fresh classified line during a normal-mode send.
 * @param[in,out] handle Current READY session with reserved mailbox.
 * @param[in] response Fresh classified LINE from the dispatcher.
 * @param[in] now Fresh time after RX observation and guard.
 * @return PENDING after preliminary OK (enters WAIT_PROMPT) or ordinary information/URC;
 *     a final candidate or an error otherwise. No mailbox publication.
 * @warning Dispatch connection/session URCs before any further TX. Never retry an error.
 *     A failure candidate alone does not establish a safe command boundary.
 */
esp8266_transaction_decision_t esp8266_transaction_send_response(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
);
/**
 * @brief Compute one-shot parser permission from the qualified WAIT_PROMPT phase.
 * @param[in] handle Current owner instance.
 * @param[in] now Fresh time after RX observation and guard.
 * @return True only at a clean token boundary with a live target and unexpired operation.
 */
bool esp8266_transaction_prompt_expected(const esp8266_handle_t *handle, esp8266_time_t now);
/**
 * @brief Consume a fresh authorized PROMPT token, transitioning to PAYLOAD_TX.
 * @param[in,out] handle Current owner instance.
 * @param[in] now Fresh time after RX observation and guard.
 * @return OK on transition; error without transition otherwise.
 * @warning Only call for a fresh PROMPT token; not an independent proof of receipt.
 */
esp8266_status_t esp8266_transaction_prompt(esp8266_handle_t *handle, esp8266_time_t now);
/**
 * @brief Produce or offer one bounded payload prefix, never both in the same step.
 * @param[in,out] handle Current owner with reserved send in PAYLOAD_TX.
 * @param[in] now Fresh time after RX observation and guard.
 * @param[in] max_bytes Remaining TX byte budget.
 * @return PENDING/0 when stream staging was filled, OK with accepted bytes, BUSY or
 *     NO_DATA for no progress, or an error. On final successful acceptance enter
 *     WAIT_SEND_RESULT. No clock, waiting, publication or implicit retry.
 * @warning Reobserve faults/time before every invocation, especially after provider
 *     return. Preserve staging on BUSY. Never send new AT text on post-prompt errors.
 */
esp8266_io_tx_result_t esp8266_transaction_payload_step(
    esp8266_handle_t *handle,
    esp8266_time_t now,
    size_t max_bytes
);
#endif

/**
 * @brief Publish one terminal candidate, releasing all retained descriptors.
 * @param[in,out] handle Serialized owner with a reserved public transaction.
 * @param[in] decision Fresh candidate for this exact active request; never retained/replayed.
 * @param[in] now Completion observation time; no clock callback is performed.
 * @return OK on publication, error without mutation on rejection.
 * @details A qualified normal-mode SEND OK confirms the admitted payload to the stack,
 *     not peer delivery. Unknown outcomes and send failures invalidate synchronization;
 *     old TX quiescence and root fault are preserved. No new fault latch or recovery here.
 *     The optional completion hint cannot prevent mailbox publication. Log callbacks
 *     run only after descriptor release and publication. Caller must qualify the candidate
 *     with current RX, deadlines and phase before calling; never pass stale evidence.
 *     Response length is captured; response collection/truncation and firmware code
 *     extraction are not provided in this increment.
 */
esp8266_status_t esp8266_transaction_publish(
    esp8266_handle_t *handle,
    const esp8266_transaction_decision_t *decision,
    esp8266_time_t now
);

/**
 * @brief Resolve deferred cancellation or transaction deadline before further RX dispatch/TX.
 * @param[in,out] handle Serialized owner with a reserved public transaction.
 * @param[in] now Fresh time after port fault observation and parser guard.
 * @retval ESP8266_OK Terminal result published; inspect mailbox for operation status.
 * @retval ESP8266_PENDING No cancellation or expired deadline; no mutation.
 * @return Validation/publication error otherwise, with no mutation.
 * @details Expired deadline wins over a deferred cancellation at this observation;
 *     immediate pre-wire cancellation remains unchanged. Only the existing unexposed
 *     predicate permits NOT_EXECUTED. Otherwise publish UNKNOWN, invalidate the session
 *     boundary and discard retained RX indices (not backend bytes). No abort, retry,
 *     clock, provider or port callback; optional diagnostic callbacks may run.
 * @warning Executor handles newly observed transport/protocol faults first, then calls
 *     this before any normal response qualification or further TX. LOST is not recovery.
 */
esp8266_status_t esp8266_transaction_stop_step(
    esp8266_handle_t *handle,
    esp8266_time_t now
);

/**
 * @brief Quarantine a fresh unclaimed complete LINE in READY with no active transaction.
 * @param[in,out] handle Serialized qualified owner, idle or retaining a terminal result.
 * @param[in] response Fresh classifier result not handled by URC dispatch or qualified policy.
 * @param[in] now Fresh observation time.
 * @retval ESP8266_ERROR_PROTOCOL Boundary invalidated; existing mailbox preserved.
 * @return Validation error otherwise, without mutation.
 * @details Reject known URCs (route through URC dispatcher instead). Unknown information
 *     is not automatically harmless. Discard retained chunk indices, not backend bytes.
 *     Do not attribute any unclaimed line to a new transaction. No port I/O or clock.
 * @warning Only call after URC and any explicitly qualified idle-line policy; executor
 *     must still latch/escalate the error and establish a new trusted boundary before TX.
 */
esp8266_status_t esp8266_transaction_unclaimed_line(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
);

#endif /* ESP8266_TRANSACTION_H */
