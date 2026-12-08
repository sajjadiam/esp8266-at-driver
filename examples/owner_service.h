/** @file owner_service.h
 * @brief Example of a bounded, single-owner service pass (not a board driver).
 */
#ifndef ESP8266_EXAMPLE_OWNER_SERVICE_H
#define ESP8266_EXAMPLE_OWNER_SERVICE_H

#include "esp8266.h"

typedef struct {
    esp8266_work_t work;
    esp8266_status_t process_status;
    esp8266_status_t result_status;
    esp8266_transaction_result_t result;
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_status_t server_result_status;
    esp8266_server_result_t server_result;
    esp8266_status_t server_state_status;
    esp8266_server_phase_t server_phase;
#endif
} esp8266_example_report_t;

/** @brief One periodic service pass; no blocking, retry or automatic recovery.
 * @pre Driver initialized, report valid/disjoint, owner serialized.
 * @details Inspect result only if result_status == ESP8266_OK. Consume it
 *     before the next call. The application owns admission, fault policy,
 *     recovery and optional event queue consumption. If server support is
 *     compiled, consume the independent parent result only on OK; its
 *     session and parent ID identify the historical operation. The phase
 *     is valid only on server_state_status == ESP8266_OK. Do not call from ISR.
 */
void esp8266_example_owner_step(esp8266_handle_t *driver,
                                esp8266_example_report_t *report);

#endif
