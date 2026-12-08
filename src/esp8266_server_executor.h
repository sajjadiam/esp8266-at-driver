/** @file esp8266_server_executor.h
 * @brief Internal testable setup admission; not a public server API.
 */
#ifndef ESP8266_SERVER_EXECUTOR_H
#define ESP8266_SERVER_EXECUTOR_H

#include "esp8266_server_state.h"

#if ESP8266_ENABLE_TCP_SERVER
/* Process owns all child commands after this admission. Serialized owner only.
 * Parent ID is reserved in server_result at admission. Public wrappers enforce runtime opt-in.
 */
esp8266_status_t esp8266_server_execute_start(
    esp8266_handle_t *h, const esp8266_server_config_t *config,
    uint16_t timeout_s, uint32_t overall_ms);
/* Stop accepting new sockets; preserve existing accepted identities and RX. */
esp8266_status_t esp8266_server_execute_stop(
    esp8266_handle_t *h, uint32_t overall_ms);
/* Cancel the sole active parent, never a public socket transaction.
 * Between children cancellation completes locally; an admitted child
 * is resolved by process using its existing wire-exposure evidence.
 */
esp8266_status_t esp8266_server_execute_cancel(
    esp8266_handle_t *h, esp8266_transaction_id_t parent_id);

/* Consume once, even in FAULT or a later session. Failed reads leave output intact. */
static inline esp8266_status_t esp8266_server_take_parent_result(
    esp8266_handle_t *h, esp8266_server_result_t *result)
{
    if (!h || !result || result == &h->server_result) {
        return ESP8266_ERROR_INVALID_ARG;
    }
    if (h->state == ESP8266_STATE_UNINITIALIZED) {
        return ESP8266_ERROR_NOT_INITIALIZED;
    }
    if (!h->server_result.pending) {
        return ESP8266_ERROR_NO_DATA;
    }
    *result = h->server_result;
    h->server_result = (esp8266_server_result_t){0};
    return ESP8266_OK;
}
#endif

#endif /* ESP8266_SERVER_EXECUTOR_H */
