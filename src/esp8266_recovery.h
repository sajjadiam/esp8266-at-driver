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

/** @brief Work accounting and fresh observation from one internal AT probe step. */
typedef struct {
    size_t rx_copied; /**< Bytes retired from the backend, including invalidated batches. */
    size_t rx_consumed; /**< Retained bytes consumed by bootstrap framing. */
    size_t tx_accepted; /**< Definitely accepted bootstrap command prefix, including on failure. */
    uint32_t uart_faults; /**< Sticky RX fault observation. */
    esp8266_status_t status; /**< PENDING, ERROR_BUSY, OK or fatal error. */
} esp8266_at_probe_result_t;

/**
 * @brief Execute bounded AT probe after a trusted clean attach or qualified physical boot.
 * @param[in,out] handle Serialized owner; no public transaction or unread result.
 * @param[in] max_rx Bound on RX copy and framing (each); zero means status-only.
 * @param[in] max_tx Bound on TX acceptance; zero never transmits.
 * @return OK once on exact complete OK; PENDING for progress; ERROR_BUSY for backend
 *     backpressure; fatal status otherwise. Caller latches fatal observation before more work.
 * @details Uses the qualified standard AT stem, exact AT CR/LF, strict bootstrap grammar:
 *     empty lines, at most one canonical AT echo, exact OK. Premature or unknown response,
 *     data header, prompt or malformed framing fails closed. No GMR or profile/session commit.
 *     At most one RX and one TX callback; fresh clock before/after I/O; no retry or blocking.
 *     No TX without a nonzero RX budget and a clean empty pre-TX observation. RX work is
 *     retained across calls. Preserve trailing bytes after terminal and TX retirement evidence.
 *     Caller must contain fatal errors and must not invoke this primitive again after OK.
 */
esp8266_at_probe_result_t esp8266_bootstrap_at_step(
    esp8266_handle_t *handle,
    size_t max_rx,
    size_t max_tx
);

/**
 * @brief Execute bounded GMR after successful AT probe in the same admission.
 * @details Shared AT transport engine, exact AT+GMR CR/LF, no deadline renewal.
 *     Retain identity in workspace.command (exclusively owned until qualification).
 *     Caller must provide capacity for all metadata lines including CR/LF and
 *     disjoint LINE/RX/command storage. At most one complete GMR metadata line
 *     processed per step. RX copy/parse each bounded by max_rx; line validation
 *     and copy cost O(line capacity). Reject any unowned pre-TX byte except a
 *     canonical accepted echo prefix. A preceding AT OK does not clear TX uncertainty;
 *     ordered backend acceptance permits the next command in the same epoch.
 *     OK only exposes recovery.gmr with DONE phase, never publishes firmware/profile
 *     or commits a session. Fatal errors invalidate the candidate; caller contains fault.
 */
esp8266_at_probe_result_t esp8266_bootstrap_gmr_step(
    esp8266_handle_t *handle,
    size_t max_rx,
    size_t max_tx
);

/** @brief Unpublished exact-profile match and directly observed capability evidence. */
typedef struct {
    const esp8266_profile_t *profile;
    esp8266_firmware_caps_t observed;
} esp8266_profile_candidate_t;

/**
 * @brief Match a complete current GMR candidate against the immutable registry.
 * @param[in] handle Admitted bootstrap owner, AT/GMR completed, not synchronized.
 * @param[in] now Fresh time; admission deadline must not have expired.
 * @param[out] candidate Disjoint result; unchanged on rejection.
 * @details Exact full metadata bytes and binary release version required.
 *     AUTO/ESP_AT select ESP_AT profiles; CUSTOM selects explicitly provisioned
 *     custom profiles reusing a compiled ESP-AT grammar. NONOS not qualified yet.
 *     Multiple eligible exact signatures are configuration errors even if identical
 *     pointers. No fabricated built-in release identities. Declared capabilities
 *     must include observed base AT, version query and normal mode; optional
 *     capabilities remain unverified. No I/O, clock, handle mutation or session commit.
 *     Caller must recheck time and RX trust before committing.
 * @return OK for one valid candidate, UNSUPPORTED for no eligible match,
 *     INVALID_CONFIG for ambiguous or inconsistent exact match, TIMEOUT on expiry.
 */
esp8266_status_t esp8266_bootstrap_profile_match(
    const esp8266_handle_t *handle,
    esp8266_time_t now,
    esp8266_profile_candidate_t *candidate
);

/**
 * @brief Final RX evidence gate and owner-serialized session publication.
 * @param[in,out] handle Current completed AT/GMR bootstrap, empty public mailbox.
 * @param[in] max_rx Available RX copy budget; at most one byte is offered.
 * @return OK once READY, PENDING on zero budget, ERROR_BUSY on backend BUSY,
 *     or a fatal/rejection status. Returns RX count and sticky faults for containment.
 * @details Recompute exact match; do not trust a cached/caller-supplied candidate.
 *     Check generation, overall deadline and configuration; take a fresh clock
 *     after matching and after RX. Require no retained tail and a successful
 *     positive-capacity empty RX read; never drop unexplained data to get READY.
 *     A zero-budget status-only observation cannot certify emptiness. No TX.
 *     Once all checks pass, publish profile/identity/observed caps, increment
 *     generation once, retire old connection records (restore initial RX policies
 *     without erasing payload memory), release bootstrap ownership, clear active
 *     fault latch but retain historical record, and notify READY after publication.
 *     Preserve TX uncertainty, public transaction ID/result history, event history
 *     and statistics. Failure never publishes a session; RX pump may update framing
 *     or retained bytes. Caller contains fatal errors before more work.
 * @note Logical atomicity in serialized owner context, not an ISR/thread lock.
 *     Work bounded by registry, line/identity and connection capacities; no heap.
 */
esp8266_at_probe_result_t esp8266_bootstrap_commit_step(
    esp8266_handle_t *handle, size_t max_rx
);

#endif /* ESP8266_RECOVERY_H */
