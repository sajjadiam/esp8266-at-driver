/** @file owner_service.c
 * @brief Example cooperative scheduling, with independent terminal mailbox.
 */
#include "owner_service.h"

void esp8266_example_owner_step(esp8266_handle_t *driver,
                                esp8266_example_report_t *report)
{
    /* Illustrative RX/TX byte and transition budgets, no extra time budget.
     * Tune against measured target service gap and transport throughput. */
    const esp8266_budget_t budget = {64u, 32u, 4u, 0u};
    report->work = (esp8266_work_t){0};
    report->process_status = esp8266_process(driver, &budget, &report->work);
    /* Even a failed process pass can publish a terminal transaction result. */
    report->result_status = esp8266_take_result(driver, &report->result);
}
