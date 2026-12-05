#ifndef ESP8266_TIME_H
#define ESP8266_TIME_H
#include <stdbool.h>
#include <stdint.h>
#include "esp8266_config.h"

/* Internal helpers: intervals and observation gaps < 2^31 ms. */
static inline bool esp8266_interval_valid(uint32_t interval)
{
    return interval != 0u && interval <= ESP8266_INTERVAL_MAX;
}
static inline uint32_t esp8266_deadline(uint32_t now, uint32_t interval)
{
    return (uint32_t)(now + interval);
}
static inline bool esp8266_deadline_reached(uint32_t now, uint32_t deadline)
{
    return (uint32_t)(now - deadline) <= ESP8266_INTERVAL_MAX;
}
#endif
