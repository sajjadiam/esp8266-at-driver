#ifndef ESP8266_H
#define ESP8266_H
#include "esp8266_config.h"
#include "esp8266_port.h"

typedef enum {
    ESP8266_OK, ESP8266_INVALID_ARGUMENT, ESP8266_INVALID_CONFIGURATION,
    ESP8266_INVALID_STATE, ESP8266_UNSUPPORTED, ESP8266_BUSY,
    ESP8266_UART_ERROR, ESP8266_BUFFER_OVERFLOW, ESP8266_FAULT
} esp8266_status_t;
typedef enum {
    ESP8266_UNINITIALIZED, ESP8266_UNSYNCHRONIZED, ESP8266_STATE_FAULT
} esp8266_state_t;
typedef enum { ESP8266_PROFILE_AUTO, ESP8266_PROFILE_ESP_AT_2_3 } esp8266_profile_selection_t;
typedef struct {
    esp8266_uart_config_t uart;
    esp8266_profile_selection_t profile;
    uint32_t features;
    uint32_t command_timeout_ms;
    uint8_t *line_buffer;
    size_t line_capacity;
    uint8_t *command_buffer;
    size_t command_capacity;
} esp8266_config_t;
typedef struct {
    size_t max_rx_bytes, max_tx_bytes, max_transitions, max_events;
} esp8266_budget_t;
typedef struct {
    size_t rx_bytes, tx_bytes, transitions, events;
} esp8266_work_t;
typedef struct {
    esp8266_state_t state;
    esp8266_status_t last_error;
    uint32_t hardware_capabilities, firmware_capabilities, software_features;
    uint32_t uart_faults;
#if ESP8266_ENABLE_DIAGNOSTICS
    uint32_t uart_fault_count;
#endif
} esp8266_snapshot_t;
/* Caller-allocated typed storage, private-by-contract fields; never copy live. */
typedef struct {
    const esp8266_port_t *port;
    esp8266_config_t config;
    esp8266_snapshot_t snapshot;
} esp8266_t;

/* All APIs owner-only, non-reentrant. Fresh storage must be initialized with {0}. */
/* init copies config; borrows port and disjoint workspace. No hardware calls. */
esp8266_status_t esp8266_init(esp8266_t *dev, const esp8266_config_t *cfg,
                              const esp8266_port_t *port);
/* ESP-01 only: one status-only RX poll; never consumes bytes or sends AT. */
esp8266_status_t esp8266_process(esp8266_t *dev, const esp8266_budget_t *budget,
                                 esp8266_work_t *work);
esp8266_status_t esp8266_get_state(const esp8266_t *dev, esp8266_snapshot_t *state);
/* ESP-01 has no outstanding TX; unbinds without hardware side effects. */
esp8266_status_t esp8266_deinit(esp8266_t *dev);
#endif
