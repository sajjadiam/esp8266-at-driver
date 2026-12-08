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
} esp8266_example_report_t;

/** @brief One periodic service pass; no blocking, retry or automatic recovery.
 * @pre Driver initialized, report valid/disjoint, owner serialized.
 * @details Inspect result only if result_status == ESP8266_OK. Consume it
 *     before the next call. The application owns admission, fault policy,
 *     recovery and optional event queue consumption. Do not call from ISR.
 */
void esp8266_example_owner_step(esp8266_handle_t *driver,
                                esp8266_example_report_t *report);

#endif
