/**
 * @file esp8266_urc.h
 * @brief Internal READY-session unsolicited report dispatch (T06).
 * @note Serialized owner only. Bootstrap and recovery are separate protocols.
 */
#ifndef ESP8266_URC_H
#define ESP8266_URC_H

#include "esp8266_response.h"

/**
 * @brief Apply one freshly classified complete LINE report before transaction evaluation.
 * @param[in,out] handle Live, qualified READY session; no application mutation or reentry.
 * @param[in] response Fresh classifier result for this session and its observed mode.
 * @param[in] now Monotonic observation time.
 * @retval ESP8266_OK Report handled (including optional disabled observations).
 * @retval ESP8266_ERROR_NO_DATA Not a report handled here; route to command policy.
 * @retval ESP8266_ERROR_CONNECTION_LOST Active send no longer has a trusted target.
 * @retval ESP8266_ERROR_SYNC_LOST Unexpected ready/restart or already untrusted session.
 * @retval ESP8266_ERROR_PROTOCOL Malformed report; executor must invalidate and stop.
 * @retval ESP8266_ERROR_INVALID_ARG Invalid pointer or classification result.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Uninitialized handle.
 * @retval ESP8266_ERROR_INVALID_STATE Invalid binding, lifecycle or token boundary.
 * @retval ESP8266_ERROR_UNSUPPORTED Unqualified grammar.
 * @details Never completes a transaction or clears TX quiescence. Caller must resolve
 *     fatal results before any more TX, preserving the admission session for publication.
 *     No new connection identity is established. Unknown/reused link observations
 *     invalidate the table; known close preserves host-buffered data and RX storage.
 *     Station disconnect invalidates the table without claiming SoftAP sockets closed.
 *     IPv6 reports are consumed without asserting IPv4 readiness. No clock or port I/O.
 */
esp8266_status_t esp8266_urc_dispatch(
    esp8266_handle_t *handle,
    const esp8266_response_result_t *response,
    esp8266_time_t now
);

#endif
