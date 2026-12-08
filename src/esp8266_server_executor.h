/** @file esp8266_server_executor.h
 * @brief Internal testable setup admission; not a public server API.
 */
#ifndef ESP8266_SERVER_EXECUTOR_H
#define ESP8266_SERVER_EXECUTOR_H

#include "esp8266_server_state.h"

#if ESP8266_ENABLE_TCP_SERVER
/* Process owns all child commands after this admission. Serialized owner only.
 * No public transaction ID is returned. Runtime capability remains reserved.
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
esp8266_status_t esp8266_server_execute_cancel(esp8266_handle_t *h);
#endif

#endif /* ESP8266_SERVER_EXECUTOR_H */
