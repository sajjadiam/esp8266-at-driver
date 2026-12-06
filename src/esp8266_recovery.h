/**
 * @file esp8266_recovery.h
 * @brief Internal fault containment and old-TX retirement (T08A).
 */
#ifndef ESP8266_RECOVERY_H
#define ESP8266_RECOVERY_H

#include "esp8266.h"

/** @brief Fresh causal observation, not an ordinary API rejection. */
typedef struct {
    uint32_t uart_faults; /**< Observed sticky UART bits. */
    esp8266_status_t status; /**< Fatal operational error. */
    esp8266_error_source_t source; /**< Origin of the observation. */
} esp8266_fault_observation_t;

/**
 * @brief Contain an operational fault and resolve any reserved transaction.
 * @param[in,out] handle Bound instance in serialized owner context.
 * @param[in] observation Fresh fatal observation; disjoint from handle.
 * @param[in] now Observation time.
 * @return OK on containment, or error on invalid input/failed terminal publication.
 * @details Preserve first latched cause, record latest operational error, invalidate
 *     parser/session/network trust and discard retained RX indices. Pending results,
 *     old TX uncertainty and caller RX buffers remain intact. Reserved transaction
 *     publishes UNKNOWN conservatively. Stops attach/recovery deadlines, no port I/O.
 *     If terminal publication fails, remain FAULT with reservation intact.
 */
esp8266_status_t esp8266_fault_latch(
    esp8266_handle_t *handle,
    const esp8266_fault_observation_t *observation,
    esp8266_time_t now
);

/**
 * @brief Request old-TX abort or observe retirement during admitted physical recovery.
 * @param[in,out] handle Recovering instance, empty mailbox, LOST parser.
 * @param[in] now Observation time; checked against overall recovery deadline.
 * @param[in] abort_request True requests abort, false queries retirement.
 * @return OK only when no old TX uncertainty remains, PENDING on accepted abort,
 *     ERROR_BUSY on backend BUSY, ERROR_TIMEOUT on expiry, or specific error.
 * @details At most one backend callback. Caller sequences optional abort then query;
 *     abort acceptance never clears uncertainty. No reset, RX drain or session commit.
 *     Caller handles failures before any further recovery action; sample clock again.
 */
esp8266_status_t esp8266_recovery_tx_step(
    esp8266_handle_t *handle,
    esp8266_time_t now,
    bool abort_request
);

/**
 * @brief Executes one bounded physical recovery step after old TX is retired.
 * @param[in,out] handle Recovering instance, parser LOST, empty terminal mailbox.
 * @param[in] now Fresh clock observation for each invocation.
 * @return OK on physical completion only; PENDING for progress; ERROR_BUSY for pending
 *     backend/old TX; specific fatal error otherwise.
 * @details At most one backend callback, no clock calls or session commit. Caller must
 *     contain nontransient errors immediately, never switch methods with uncertain control.
 */
esp8266_status_t esp8266_recovery_physical_step(
    esp8266_handle_t *handle,
    esp8266_time_t now
);

/**
 * @brief Qualify the physical boot boundary before any AT/GMR probe.
 * @param[in,out] handle Admitted physical recovery with PHYSICAL_DONE, empty mailbox.
 * @param[in] now Fresh clock observation for each step.
 * @return PENDING when boot guard armed, ERROR_BUSY while backend awaits evidence,
 *     OK once on qualified command boundary, or a fatal error.
 * @details Reuse the now-inactive physical guard deadline for boot_ms. Admission deadline
 *     remains unchanged. One callback at most; no TX, clock or session commit. OK restores
 *     an empty TEXT framing context for bootstrap only, not qualified normal dispatch.
 *     Stop calling on OK; on fatal error contain fault before any other operation.
 */
esp8266_status_t esp8266_recovery_boot_step(
    esp8266_handle_t *handle,
    esp8266_time_t now
);

#endif /* ESP8266_RECOVERY_H */
