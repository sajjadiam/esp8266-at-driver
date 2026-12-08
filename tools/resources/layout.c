/** @file layout.c
 * @brief Native ABI instance inventory; not linked into the library.
 */
#include "esp8266.h"
#include "esp8266_buffered_port.h"
#include "esp8266_irq_port.h"
#include "esp8266_dma_port.h"
#include "esp8266_recovery_port.h"

#include <stdio.h>

int main(void)
{
    printf("{\"pointer\":%zu,\"size_t\":%zu,"
           "\"handle\":%zu,\"config\":%zu,\"port\":%zu,"
           "\"parser\":%zu,\"transaction\":%zu,\"transaction_result\":%zu,"
           "\"buffered_port\":%zu,\"irq_port\":%zu,"
           "\"dma_port\":%zu,\"recovery_port\":%zu",
           sizeof(void *), sizeof(size_t),
           sizeof(esp8266_handle_t), sizeof(esp8266_config_t),
           sizeof(esp8266_port_t), sizeof(esp8266_parser_context_t),
           sizeof(esp8266_transaction_context_t), sizeof(esp8266_transaction_result_t),
           sizeof(esp8266_buffered_port_t), sizeof(esp8266_irq_port_t),
           sizeof(esp8266_dma_port_t), sizeof(esp8266_recovery_port_t));
#if ESP8266_ENABLE_TCP_SERVER
    printf(",\"server_state\":%zu,\"server_plan\":%zu,\"server_result\":%zu",
           sizeof(esp8266_server_state_t), sizeof(esp8266_server_plan_t),
           sizeof(esp8266_server_result_t));
#endif
    puts("}");
    return 0;
}
