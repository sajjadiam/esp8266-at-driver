/**
 * @file esp8266.h
 * @brief Public interface and caller-owned instance storage for the ESP8266 AT driver.
 *
 * @details Design-review draft; declarations specify intended contracts, not implemented support.
 *     Portable ISO C11, asynchronous, bounded and scheduler-independent. No heap ownership.
 *     Feature switches belong in esp8266_config.h. Review builds inject proposed switches;
 *     this draft is not source-compatible with the existing ESP-01 implementation.
 * @note All APIs and callbacks run in one serialized owner context unless explicitly stated.
 *     No reentry. The port owns ISR/DMA synchronization. All retained storage must be valid,
 *     disjoint, and accessible for its documented lifetime. Never copy a live handle.
 * @note Build configuration must be identical across all translation units. Natural alignment
 *     is used; neither object representation nor enum size is a wire format or a stable ABI.
 * @see esp8266_config.h, esp8266_port.h
 */
#ifndef ESP8266_H
#define ESP8266_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp8266_config.h"
#include "esp8266_port.h"

/** @brief Caller-owned, statically allocated instance. */
typedef struct esp8266_handle esp8266_handle_t;
/** @brief Monotonic modulo-2^32 milliseconds. */
typedef uint32_t esp8266_time_t;
/** @brief Transaction ID; zero is invalid. */
typedef uint32_t esp8266_transaction_id_t;
/** @brief Session generation; zero is invalid. */
typedef uint32_t esp8266_session_id_t;
/** @brief Connection generation; zero is invalid. */
typedef uint32_t esp8266_generation_t;
/** @brief Firmware link ID; zero is valid. */
typedef uint16_t esp8266_link_id_t;
/** @brief Synchronous completion, asynchronous acceptance or error. */
typedef enum {
    ESP8266_OK = 0, /**< Completed. */
    ESP8266_PENDING, /**< Accepted, not completed. */
    ESP8266_ERROR_INVALID_ARG, /**< Invalid argument. */
    ESP8266_ERROR_INVALID_CONFIG, /**< Invalid configuration. */
    ESP8266_ERROR_INVALID_STATE, /**< Invalid state. */
    ESP8266_ERROR_NOT_INITIALIZED, /**< Not initialized. */
    ESP8266_ERROR_UNSUPPORTED, /**< Unavailable capability. */
    ESP8266_ERROR_BUSY, /**< Not accepted. */
    ESP8266_ERROR_NO_DATA, /**< No record available. */
    ESP8266_ERROR_TIMEOUT, /**< Deadline expired. */
    ESP8266_ERROR_UART, /**< UART failure. */
    ESP8266_ERROR_PORT, /**< Port operation failed. */
    ESP8266_ERROR_BUFFER_OVERFLOW, /**< Insufficient capacity. */
    ESP8266_ERROR_DATA_LOSS, /**< Detected loss. */
    ESP8266_ERROR_PARSER, /**< Invalid framing. */
    ESP8266_ERROR_PROTOCOL, /**< Protocol violation. */
    ESP8266_ERROR_FIRMWARE, /**< Firmware rejection. */
    ESP8266_ERROR_SYNC_LOST, /**< Session no longer trusted. */
    ESP8266_ERROR_WIFI_DISCONNECTED, /**< Station disconnected. */
    ESP8266_ERROR_CONNECTION_LOST, /**< Connection lost. */
    ESP8266_ERROR_SEND_FAILED, /**< Firmware send failure. */
    ESP8266_ERROR_CANCELED, /**< Canceled. */
    ESP8266_ERROR_RECOVERY_FAILED, /**< Recovery failed. */
    ESP8266_ERROR_FAULT, /**< Fault latched. */
    ESP8266_ERROR_ID_EXHAUSTED /**< Identifier space exhausted. */
} esp8266_status_t;
/** @brief Driver lifecycle. */
typedef enum {
    ESP8266_STATE_UNINITIALIZED = 0, /**< No binding. */
    ESP8266_STATE_UNSYNCHRONIZED, /**< Session not trusted. */
    ESP8266_STATE_PROBING, /**< Identification in progress. */
    ESP8266_STATE_READY, /**< Eligible for supported operations. */
    ESP8266_STATE_RECOVERING, /**< Recovery in progress. */
    ESP8266_STATE_FAULT /**< Explicit action required. */
} esp8266_state_t;
/** @brief Certainty within the operation contract. */
typedef enum {
    ESP8266_OUTCOME_UNKNOWN = 0, /**< Outcome uncertain. */
    ESP8266_OUTCOME_NOT_EXECUTED, /**< Proven no execution. */
    ESP8266_OUTCOME_SUCCEEDED, /**< Operation contract satisfied. */
    ESP8266_OUTCOME_FAILED /**< Conclusive failure, not proof of no side effects. */
} esp8266_outcome_t;
/** @brief AT transaction phase. */
typedef enum {
    ESP8266_TRANSACTION_IDLE = 0, /**< No active transaction. */
    ESP8266_TRANSACTION_COMMAND_TX, /**< Command admission to UART. */
    ESP8266_TRANSACTION_WAIT_RESPONSE, /**< Await final response. */
    ESP8266_TRANSACTION_WAIT_PROMPT, /**< Await data prompt. */
    ESP8266_TRANSACTION_PAYLOAD_TX, /**< Payload admission to UART. */
    ESP8266_TRANSACTION_WAIT_SEND_RESULT, /**< Await send result. */
    ESP8266_TRANSACTION_CANCELING, /**< Cancellation being resolved. */
    ESP8266_TRANSACTION_TERMINAL /**< Result retained. */
} esp8266_transaction_state_t;
/** @brief Application-owned writable memory. */
typedef struct {
    uint8_t *data; /**< Writable address. */
    size_t capacity; /**< Capacity in bytes. */
} esp8266_buffer_t;
/** @brief Borrowed immutable byte sequence. */
typedef struct {
    const uint8_t *data; /**< Readable address. */
    size_t length; /**< Length in bytes, excluding any string terminator. */
} esp8266_const_buffer_t;
/** @brief Application-owned scratch storage; no overlapping live regions. */
typedef struct {
    esp8266_buffer_t line; /**< AT line storage. */
    esp8266_buffer_t command; /**< Command staging; exclusive exact GMR transcript storage during bootstrap. */
    esp8266_buffer_t rx_chunk; /**< Bounded UART read and retained RX chunk. */
#if ESP8266_ENABLE_TX_COPY || ESP8266_ENABLE_TX_STREAM
    esp8266_buffer_t tx_chunk; /**< Copy payload or streaming staging storage. */
#endif
} esp8266_workspace_t;
/** @brief Maximum work per pass; transitions must be positive. */
typedef struct {
    size_t max_rx_bytes; /**< Maximum RX bytes. */
    size_t max_tx_bytes; /**< Maximum TX bytes accepted. */
    size_t max_transitions; /**< Maximum executor steps (each includes mandatory containment). */
    size_t max_events; /**< Maximum optional event publications. */
} esp8266_budget_t;
/** @brief Work completed in one pass. */
typedef struct {
    size_t rx_bytes; /**< Actual RX bytes removed. */
    size_t tx_bytes; /**< Actual TX bytes accepted. */
    size_t transitions; /**< Executor steps serviced, including wait observations. */
    size_t events; /**< Actual optional events published. */
} esp8266_work_t;
/* Firmware and command definitions */
/** @brief Expected firmware family. */
typedef enum {
    ESP8266_PROFILE_AUTO = 0, /**< Identify safely. */
    ESP8266_PROFILE_ESP_AT, /**< Espressif ESP-AT. */
    ESP8266_PROFILE_NONOS_AT, /**< Legacy AT. */
    ESP8266_PROFILE_CUSTOM /**< Application profile. */
} esp8266_profile_selection_t;
/** @brief Observed firmware family. */
typedef enum {
    ESP8266_FIRMWARE_UNKNOWN = 0, /**< Unidentified. */
    ESP8266_FIRMWARE_ESP_AT, /**< ESP-AT. */
    ESP8266_FIRMWARE_NONOS_AT, /**< NONOS-AT. */
    ESP8266_FIRMWARE_CUSTOM /**< Custom firmware. */
} esp8266_firmware_family_t;
/** @brief Numeric firmware version components. */
typedef struct {
    uint16_t major; /**< Major component. */
    uint16_t minor; /**< Minor component. */
    uint16_t patch; /**< Patch component. */
    uint16_t revision; /**< Revision component. */
} esp8266_version_t;
/** @brief Observed firmware identity; validity flags qualify numeric versions. */
typedef struct {
    esp8266_version_t at_version; /**< AT library version. */
    esp8266_version_t sdk_version; /**< SDK version. */
    esp8266_version_t binary_version; /**< Binary version. */
    esp8266_firmware_family_t family; /**< Observed family. */
    bool at_version_valid; /**< AT version parsed. */
    bool sdk_version_valid; /**< SDK version parsed. */
    bool binary_version_valid; /**< Binary version parsed. */
} esp8266_firmware_info_t;
/** @brief Base at capability or policy bit. */
#define ESP8266_FW_BASE_AT (UINT32_C(1) << 0)
/** @brief Version query capability or policy bit. */
#define ESP8266_FW_VERSION_QUERY (UINT32_C(1) << 1)
/** @brief Command query capability or policy bit. */
#define ESP8266_FW_COMMAND_QUERY (UINT32_C(1) << 2)
/** @brief Normal mode capability or policy bit. */
#define ESP8266_FW_NORMAL_MODE (UINT32_C(1) << 3)
/** @brief Wifi sta capability or policy bit. */
#define ESP8266_FW_WIFI_STA (UINT32_C(1) << 4)
/** @brief Wifi ap capability or policy bit. */
#define ESP8266_FW_WIFI_AP (UINT32_C(1) << 5)
/** @brief Wifi sta ap capability or policy bit. */
#define ESP8266_FW_WIFI_STA_AP (UINT32_C(1) << 6)
/** @brief Wifi scan capability or policy bit. */
#define ESP8266_FW_WIFI_SCAN (UINT32_C(1) << 7)
/** @brief Tcp client capability or policy bit. */
#define ESP8266_FW_TCP_CLIENT (UINT32_C(1) << 8)
/** @brief Tcp server capability or policy bit. */
#define ESP8266_FW_TCP_SERVER (UINT32_C(1) << 9)
/** @brief Udp capability or policy bit. */
#define ESP8266_FW_UDP (UINT32_C(1) << 10)
/** @brief Tls client capability or policy bit. */
#define ESP8266_FW_TLS_CLIENT (UINT32_C(1) << 11)
/** @brief Tls server capability or policy bit. */
#define ESP8266_FW_TLS_SERVER (UINT32_C(1) << 12)
/** @brief Active rx capability or policy bit. */
#define ESP8266_FW_ACTIVE_RX (UINT32_C(1) << 13)
/** @brief Passive rx tcp capability or policy bit. */
#define ESP8266_FW_PASSIVE_RX_TCP (UINT32_C(1) << 14)
/** @brief Passive rx udp capability or policy bit. */
#define ESP8266_FW_PASSIVE_RX_UDP (UINT32_C(1) << 15)
/** @brief Multi connection capability or policy bit. */
#define ESP8266_FW_MULTI_CONNECTION (UINT32_C(1) << 16)
/** @brief Remote endpoint capability or policy bit. */
#define ESP8266_FW_REMOTE_ENDPOINT (UINT32_C(1) << 17)
/** @brief Ipv6 capability or policy bit. */
#define ESP8266_FW_IPV6 (UINT32_C(1) << 18)
/** @brief Dns capability or policy bit. */
#define ESP8266_FW_DNS (UINT32_C(1) << 19)
/** @brief Sntp capability or policy bit. */
#define ESP8266_FW_SNTP (UINT32_C(1) << 20)
/** @brief Ping capability or policy bit. */
#define ESP8266_FW_PING (UINT32_C(1) << 21)
/** @brief Uart cur capability or policy bit. */
#define ESP8266_FW_UART_CUR (UINT32_C(1) << 22)
/** @brief Uart def capability or policy bit. */
#define ESP8266_FW_UART_DEF (UINT32_C(1) << 23)
/** @brief Persistence capability or policy bit. */
#define ESP8266_FW_PERSISTENCE (UINT32_C(1) << 24)
/** @brief Sleep capability or policy bit. */
#define ESP8266_FW_SLEEP (UINT32_C(1) << 25)
/** @brief Deep sleep capability or policy bit. */
#define ESP8266_FW_DEEP_SLEEP (UINT32_C(1) << 26)
/** @brief Udp datagram capability or policy bit. */
#define ESP8266_FW_UDP_DATAGRAM (UINT32_C(1) << 27)
/** @brief Known and supported masks; supported must be a subset of known. */
typedef struct {
    uint32_t known; /**< Established bits. */
    uint32_t supported; /**< Established supported bits. */
} esp8266_firmware_caps_t;
/** @brief Wifi capability or policy bit. */
#define ESP8266_FEATURE_WIFI (UINT32_C(1) << 0)
/** @brief Tcp capability or policy bit. */
#define ESP8266_FEATURE_TCP (UINT32_C(1) << 1)
/** @brief Udp capability or policy bit. */
#define ESP8266_FEATURE_UDP (UINT32_C(1) << 2)
/** @brief Tls capability or policy bit. */
#define ESP8266_FEATURE_TLS (UINT32_C(1) << 3)
/** @brief Passive rx capability or policy bit. */
#define ESP8266_FEATURE_PASSIVE_RX (UINT32_C(1) << 4)
/** @brief Custom at capability or policy bit. */
#define ESP8266_FEATURE_CUSTOM_AT (UINT32_C(1) << 5)
/** @brief Statistics capability or policy bit. */
#define ESP8266_FEATURE_STATISTICS (UINT32_C(1) << 6)
/** @brief Boot capability or policy bit. */
#define ESP8266_FEATURE_BOOT (UINT32_C(1) << 7)
/** @brief Logging capability or policy bit. */
#define ESP8266_FEATURE_LOGGING (UINT32_C(1) << 8)
/** @brief Event queue capability or policy bit. */
#define ESP8266_FEATURE_EVENT_QUEUE (UINT32_C(1) << 9)
/** @brief Auto recovery capability or policy bit. */
#define ESP8266_FEATURE_AUTO_RECOVERY (UINT32_C(1) << 10)
/** @brief Ipv6 capability or policy bit. */
#define ESP8266_FEATURE_IPV6 (UINT32_C(1) << 11)
/** @brief Dns capability or policy bit. */
#define ESP8266_FEATURE_DNS (UINT32_C(1) << 12)
/** @brief Ping capability or policy bit. */
#define ESP8266_FEATURE_PING (UINT32_C(1) << 13)
/** @brief Sntp capability or policy bit. */
#define ESP8266_FEATURE_SNTP (UINT32_C(1) << 14)
/** @brief Wifi sta capability or policy bit. */
#define ESP8266_FEATURE_WIFI_STA (UINT32_C(1) << 15)
/** @brief Wifi ap capability or policy bit. */
#define ESP8266_FEATURE_WIFI_AP (UINT32_C(1) << 16)
/** @brief Wifi scan capability or policy bit. */
#define ESP8266_FEATURE_WIFI_SCAN (UINT32_C(1) << 17)
/** @brief Tcp server capability or policy bit. */
#define ESP8266_FEATURE_TCP_SERVER (UINT32_C(1) << 18)
/** @brief Rx linear capability or policy bit. */
#define ESP8266_FEATURE_RX_LINEAR (UINT32_C(1) << 19)
/** @brief Rx ring capability or policy bit. */
#define ESP8266_FEATURE_RX_RING (UINT32_C(1) << 20)
/** @brief Rx callback capability or policy bit. */
#define ESP8266_FEATURE_RX_CALLBACK (UINT32_C(1) << 21)
/** @brief Tx copy capability or policy bit. */
#define ESP8266_FEATURE_TX_COPY (UINT32_C(1) << 22)
/** @brief Tx stream capability or policy bit. */
#define ESP8266_FEATURE_TX_STREAM (UINT32_C(1) << 23)
/** @brief Uart reconfiguration capability or policy bit. */
#define ESP8266_FEATURE_UART_RECONFIGURATION (UINT32_C(1) << 24)
/** @brief Persistent config capability or policy bit. */
#define ESP8266_FEATURE_PERSISTENT_CONFIG (UINT32_C(1) << 25)
/** @brief Sleep capability or policy bit. */
#define ESP8266_FEATURE_SLEEP (UINT32_C(1) << 26)
/** @brief Stable logical command IDs; existence is not support. */
typedef enum {
    ESP8266_CMD_AT = 0, /**< AT. */
    ESP8266_CMD_RST, /**< AT+RST. */
    ESP8266_CMD_GMR, /**< AT+GMR. */
    ESP8266_CMD_CMD, /**< AT+CMD. */
    ESP8266_CMD_ATE, /**< ATE. */
    ESP8266_CMD_RESTORE, /**< AT+RESTORE. */
    ESP8266_CMD_UART_CUR, /**< AT+UART_CUR. */
    ESP8266_CMD_UART_DEF, /**< AT+UART_DEF. */
    ESP8266_CMD_SYSRAM, /**< AT+SYSRAM. */
    ESP8266_CMD_SYSSTORE, /**< AT+SYSSTORE. */
    ESP8266_CMD_SLEEP, /**< AT+SLEEP. */
    ESP8266_CMD_GSLP, /**< AT+GSLP. */
    ESP8266_CMD_CWMODE, /**< AT+CWMODE. */
    ESP8266_CMD_CWSTATE, /**< AT+CWSTATE. */
    ESP8266_CMD_CWJAP, /**< AT+CWJAP. */
    ESP8266_CMD_CWQAP, /**< AT+CWQAP. */
    ESP8266_CMD_CWLAP, /**< AT+CWLAP. */
    ESP8266_CMD_CWLAPOPT, /**< AT+CWLAPOPT. */
    ESP8266_CMD_CWSAP, /**< AT+CWSAP. */
    ESP8266_CMD_CWLIF, /**< AT+CWLIF. */
    ESP8266_CMD_CWQIF, /**< AT+CWQIF. */
    ESP8266_CMD_CWDHCP, /**< AT+CWDHCP. */
    ESP8266_CMD_CWDHCPS, /**< AT+CWDHCPS. */
    ESP8266_CMD_CWAUTOCONN, /**< AT+CWAUTOCONN. */
    ESP8266_CMD_CWRECONNCFG, /**< AT+CWRECONNCFG. */
    ESP8266_CMD_CWHOSTNAME, /**< AT+CWHOSTNAME. */
    ESP8266_CMD_CIPSTA, /**< AT+CIPSTA. */
    ESP8266_CMD_CIPAP, /**< AT+CIPAP. */
    ESP8266_CMD_CIPSTAMAC, /**< AT+CIPSTAMAC. */
    ESP8266_CMD_CIPAPMAC, /**< AT+CIPAPMAC. */
    ESP8266_CMD_CIPV6, /**< AT+CIPV6. */
    ESP8266_CMD_CIPSTATE, /**< AT+CIPSTATE. */
    ESP8266_CMD_CIPSTATUS, /**< AT+CIPSTATUS. */
    ESP8266_CMD_CIPSTART, /**< AT+CIPSTART. */
    ESP8266_CMD_CIPSTARTEX, /**< AT+CIPSTARTEX. */
    ESP8266_CMD_CIPCLOSE, /**< AT+CIPCLOSE. */
    ESP8266_CMD_CIPSEND, /**< AT+CIPSEND. */
    ESP8266_CMD_CIPSENDEX, /**< AT+CIPSENDEX. */
    ESP8266_CMD_CIPMUX, /**< AT+CIPMUX. */
    ESP8266_CMD_CIPMODE, /**< AT+CIPMODE. */
    ESP8266_CMD_CIPSERVER, /**< AT+CIPSERVER. */
    ESP8266_CMD_CIPSERVERMAXCONN, /**< AT+CIPSERVERMAXCONN. */
    ESP8266_CMD_CIPSTO, /**< AT+CIPSTO. */
    ESP8266_CMD_CIFSR, /**< AT+CIFSR. */
    ESP8266_CMD_CIPDINFO, /**< AT+CIPDINFO. */
    ESP8266_CMD_CIPRECVMODE, /**< AT+CIPRECVMODE. */
    ESP8266_CMD_CIPRECVDATA, /**< AT+CIPRECVDATA. */
    ESP8266_CMD_CIPRECVLEN, /**< AT+CIPRECVLEN. */
    ESP8266_CMD_CIPDOMAIN, /**< AT+CIPDOMAIN. */
    ESP8266_CMD_CIPDNS, /**< AT+CIPDNS. */
    ESP8266_CMD_PING, /**< AT+PING. */
    ESP8266_CMD_CIPSSLCCONF, /**< AT+CIPSSLCCONF. */
    ESP8266_CMD_CIPSSLCCN, /**< AT+CIPSSLCCN. */
    ESP8266_CMD_CIPSSLCSNI, /**< AT+CIPSSLCSNI. */
    ESP8266_CMD_CIPSSLCALPN, /**< AT+CIPSSLCALPN. */
    ESP8266_CMD_CIPSSLCPSK, /**< AT+CIPSSLCPSK. */
    ESP8266_CMD_CIPSNTPCFG, /**< AT+CIPSNTPCFG. */
    ESP8266_CMD_CIPSNTPTIME, /**< AT+CIPSNTPTIME. */
    ESP8266_CMD_COUNT /**< Table extent, not a command. */
} esp8266_command_id_t;
/** @brief Execute form capability. */
#define ESP8266_AT_FORM_EXECUTE (UINT32_C(1) << 0)
/** @brief Query form capability. */
#define ESP8266_AT_FORM_QUERY (UINT32_C(1) << 1)
/** @brief Set form capability. */
#define ESP8266_AT_FORM_SET (UINT32_C(1) << 2)
/** @brief Test form capability. */
#define ESP8266_AT_FORM_TEST (UINT32_C(1) << 3)
/** @brief AT command form. */
typedef enum {
    ESP8266_AT_EXECUTE = 0, /**< Execute. */
    ESP8266_AT_QUERY, /**< Query. */
    ESP8266_AT_SET, /**< Set. */
    ESP8266_AT_TEST, /**< Test. */
    ESP8266_AT_TYPE_COUNT /**< Form table extent. */
} esp8266_at_command_type_t;
/**
 * @brief Immutable command stem table; bounded NUL search and no per-entry fallback.
 * @details Use an explicit instance table, otherwise the selected profile table, otherwise a
 *     compatible built-in table (currently ESP-AT 2.3) when the default-table switch is enabled. Never
 *     mix missing entries from different tables. All strings and entries remain valid until
 *     deinit. Bootstrap AT/GMR require an explicitly qualified source before profile selection.
 */
typedef struct {
    const char *const *entries; /**< NUL-terminated command stems, no CR or LF. */
    size_t count; /**< Number of entries, not bytes. */
} esp8266_command_table_t;
/** @brief Expected completion sequence. */
typedef enum {
    ESP8266_COMPLETION_OK_ERROR = 0, /**< Standard final result. */
    ESP8266_COMPLETION_PROMPT_SEND, /**< Prompt then payload and final result. */
    ESP8266_COMPLETION_CUSTOM /**< Profile-specific completion. */
} esp8266_completion_mode_t;
/** @brief Command syntax policy. */
typedef enum {
    ESP8266_AT_SYNTAX_STANDARD = 0, /**< Standard form suffix. */
    ESP8266_AT_SYNTAX_SUFFIX, /**< Direct suffix, e.g. ATE0. */
    ESP8266_AT_SYNTAX_CUSTOM /**< Profile-specific builder. */
} esp8266_at_syntax_t;
/** @brief No known state change. */
#define ESP8266_AT_EFFECT_NONE UINT32_C(0)
/** @brief Wifi capability or policy bit. */
#define ESP8266_AT_EFFECT_WIFI (UINT32_C(1) << 0)
/** @brief Network capability or policy bit. */
#define ESP8266_AT_EFFECT_NETWORK (UINT32_C(1) << 1)
/** @brief Parser capability or policy bit. */
#define ESP8266_AT_EFFECT_PARSER (UINT32_C(1) << 2)
/** @brief Uart capability or policy bit. */
#define ESP8266_AT_EFFECT_UART (UINT32_C(1) << 3)
/** @brief Persistent capability or policy bit. */
#define ESP8266_AT_EFFECT_PERSISTENT (UINT32_C(1) << 4)
/** @brief Reset capability or policy bit. */
#define ESP8266_AT_EFFECT_RESET (UINT32_C(1) << 5)
/** @brief Rule for a specific command ID and form. */
typedef struct {
    uint32_t required_capabilities; /**< Required firmware mask. */
    uint32_t effects; /**< Declared state effects. */
    esp8266_completion_mode_t completion; /**< Expected final sequence. */
    esp8266_at_syntax_t syntax; /**< Parameter syntax. */
    bool supported; /**< Rule exists and form is supported. */
} esp8266_command_rule_t;
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
/** @brief One supported command/form in a sorted sparse rule table.
 * @details Sort strictly by command ID, then form. No duplicates or unsupported
 *     entries; omitted forms are unsupported. No packed or unaligned fields.
 */
typedef struct {
    uint16_t id; /**< Stable esp8266_command_id_t value. */
    uint8_t form; /**< Stable esp8266_at_command_type_t value. */
    esp8266_command_rule_t rule; /**< Same semantics as a dense rule. */
} esp8266_compact_rule_t;
#endif
/** @brief Protocol maxima in bytes or records; zero means unknown. */
typedef struct {
    uint32_t max_command_length; /**< Wire command including terminator. */
    uint32_t max_send_length; /**< Payload per operation. */
    uint32_t max_receive_length; /**< Passive read length. */
    uint32_t max_frame_length; /**< Maximum valid wire frame. */
    uint16_t max_connections; /**< Firmware link capacity. */
    uint16_t max_ap_stations; /**< SoftAP station capacity. */
} esp8266_firmware_limits_t;
/** @brief Firmware grammar selection. */
typedef enum {
    ESP8266_GRAMMAR_UNKNOWN = 0, /**< Not established. */
    ESP8266_GRAMMAR_ESP_AT_2_3, /**< ESP-AT 2.3 grammar. */
    ESP8266_GRAMMAR_ESP_AT_2_2, /**< ESP-AT 2.2 grammar. */
    ESP8266_GRAMMAR_NONOS_AT, /**< Version-qualified legacy grammar. */
    ESP8266_GRAMMAR_CUSTOM /**< Requires validated custom parser contract. */
} esp8266_grammar_t;
/**
 * @brief Immutable profile descriptor; matching must establish exact grammar identity.
 * @details A user profile may reuse a qualified built-in grammar with its own immutable rules.
 *     GRAMMAR_CUSTOM requires the future bounded parser extension contract; reject it until that
 *     contract is implemented. Version matching alone cannot prove grammar compatibility.
 *     With COMPACT_PROFILE_RULES enabled, choose either dense rules/rule_count or
 *     compact_rules/compact_rule_count, never both. Keep all storage immutable
 *     and alive through deinit. Rebuild every translation unit when changing the switch.
 */
typedef struct {
    esp8266_command_table_t commands; /**< Profile command stems. */
    const esp8266_command_rule_t (*rules)[ESP8266_AT_TYPE_COUNT]; /**< Per-form rules. */
    size_t rule_count; /**< Number of command rows. */
    esp8266_firmware_limits_t limits; /**< Qualified limits. */
    esp8266_version_t version; /**< Qualified binary release version (ESP-AT Bin version). */
    esp8266_const_buffer_t identity; /**< Exact profile-defined identity signature. */
    esp8266_firmware_caps_t capabilities; /**< Documented capabilities, subject to detection. */
    esp8266_firmware_family_t family; /**< Firmware family. */
    esp8266_grammar_t grammar; /**< Grammar selector. */
#if ESP8266_ENABLE_COMPACT_PROFILE_RULES
    const esp8266_compact_rule_t *compact_rules; /**< Alternative to dense rules. */
    size_t compact_rule_count; /**< Number of sorted entries, not rows. */
#endif
} esp8266_profile_t;
/** @brief Immutable profile registry retained through deinit. */
typedef struct {
    const esp8266_profile_t *const *profiles; /**< Profile pointers. */
    size_t count; /**< Number of profiles. */
} esp8266_profile_registry_t;
/* Network and Wi-Fi public types */
/** @brief Wi-Fi operating mode. */
typedef enum {
    ESP8266_WIFI_MODE_UNKNOWN = 0, /**< Not established. */
    ESP8266_WIFI_MODE_DISABLED, /**< Radio disabled. */
    ESP8266_WIFI_MODE_STATION, /**< Station. */
    ESP8266_WIFI_MODE_SOFTAP, /**< Access point. */
    ESP8266_WIFI_MODE_STA_AP /**< Both roles. */
} esp8266_wifi_mode_t;
/** @brief Station state. */
typedef enum {
    ESP8266_WIFI_STATE_UNKNOWN = 0, /**< Unknown. */
    ESP8266_WIFI_STATE_DISABLED, /**< Disabled. */
    ESP8266_WIFI_STATE_DISCONNECTED, /**< Disconnected. */
    ESP8266_WIFI_STATE_CONNECTING, /**< Joining. */
    ESP8266_WIFI_STATE_CONNECTED, /**< Associated. */
    ESP8266_WIFI_STATE_GOT_IP, /**< Address obtained. */
    ESP8266_WIFI_STATE_DISCONNECTING /**< Leaving. */
} esp8266_wifi_state_t;
/** @brief SoftAP lifecycle. */
typedef enum {
    ESP8266_AP_STATE_UNKNOWN = 0, /**< Unknown. */
    ESP8266_AP_STATE_DISABLED, /**< Disabled. */
    ESP8266_AP_STATE_STARTING, /**< Starting. */
    ESP8266_AP_STATE_ACTIVE, /**< Active. */
    ESP8266_AP_STATE_STOPPING /**< Stopping. */
} esp8266_ap_state_t;
/** @brief IPV4 address, bytes in canonical order. */
typedef struct {
    uint8_t bytes[4]; /**< Address octets. */
} esp8266_ipv4_t;
/** @brief IPV6 address, bytes in canonical order. */
typedef struct {
    uint8_t bytes[16]; /**< Address octets. */
} esp8266_ipv6_t;
/** @brief MAC address, bytes in canonical order. */
typedef struct {
    uint8_t bytes[6]; /**< Address octets. */
} esp8266_mac_t;
/** @brief IP family. */
typedef enum {
    ESP8266_IP_NONE = 0, /**< Unknown or absent. */
    ESP8266_IP_V4, /**< IPv4. */
    ESP8266_IP_V6 /**< IPv6. */
} esp8266_ip_family_t;
/** @brief Tagged IP address; read only the member selected by family. */
typedef struct {
    union {
        esp8266_ipv4_t v4; /**< IPv4. */
        esp8266_ipv6_t v6; /**< IPv6. */
    } address; /**< Address storage. */
    esp8266_ip_family_t family; /**< Active member. */
} esp8266_ip_address_t;
/** @brief Network endpoint; port in host numeric representation. */
typedef struct {
    esp8266_ip_address_t address; /**< IP address. */
    uint16_t port; /**< Port number. */
} esp8266_endpoint_t;
/** @brief Requested remote host; hostname may contain a textual IP literal. */
typedef struct {
    esp8266_const_buffer_t hostname; /**< Host name or IP text. */
    esp8266_ip_family_t family; /**< Requested family. */
    uint16_t port; /**< Port number. */
} esp8266_remote_host_t;
/** @brief Authentication modes; support is profile-specific. */
typedef enum {
    ESP8266_AUTH_UNKNOWN = 0, /**< UNKNOWN. */
    ESP8266_AUTH_OPEN, /**< OPEN. */
    ESP8266_AUTH_WEP, /**< WEP. */
    ESP8266_AUTH_WPA_PSK, /**< WPA PSK. */
    ESP8266_AUTH_WPA2_PSK, /**< WPA2 PSK. */
    ESP8266_AUTH_WPA_WPA2_PSK, /**< WPA WPA2 PSK. */
    ESP8266_AUTH_WPA2_ENTERPRISE, /**< WPA2 ENTERPRISE. */
    ESP8266_AUTH_WPA3_PSK, /**< WPA3 PSK. */
    ESP8266_AUTH_WPA2_WPA3_PSK /**< WPA2 WPA3 PSK. */
} esp8266_auth_mode_t;
/** @brief Join inputs; serialized into command staging before acceptance. */
typedef struct {
    esp8266_const_buffer_t ssid; /**< SSID bytes. */
    esp8266_const_buffer_t password; /**< Credential bytes. */
    esp8266_mac_t bssid; /**< Optional BSSID. */
    bool use_bssid; /**< Use BSSID constraint. */
} esp8266_station_config_t;
/** @brief SoftAP configuration, no automatic persistent writes. */
typedef struct {
    esp8266_const_buffer_t ssid; /**< SSID. */
    esp8266_const_buffer_t password; /**< Credential. */
    esp8266_auth_mode_t auth_mode; /**< Authentication. */
    uint16_t max_stations; /**< Requested limit. */
    uint8_t channel; /**< Channel. */
    bool hidden; /**< Hide SSID. */
} esp8266_softap_config_t;
/** @brief IPv4 assignment mode. */
typedef enum {
    ESP8266_IP_MODE_UNKNOWN = 0, /**< Not established. */
    ESP8266_IP_MODE_DHCP, /**< Dynamic address. */
    ESP8266_IP_MODE_STATIC /**< Static address. */
} esp8266_ip_mode_t;
/** @brief Static IPv4 interface. */
typedef struct {
    esp8266_ipv4_t address; /**< Local address. */
    esp8266_ipv4_t gateway; /**< Gateway. */
    esp8266_ipv4_t netmask; /**< Netmask. */
} esp8266_static_ipv4_config_t;
/** @brief Station IP request. */
typedef struct {
    esp8266_static_ipv4_config_t static_ip; /**< Static values. */
    esp8266_ip_mode_t mode; /**< Assignment mode. */
} esp8266_station_ipv4_config_t;
#if ESP8266_ENABLE_WIFI_STA
/** @brief Station hostname, length-delimited (no NUL required). */
typedef struct {
    uint8_t bytes[32]; /**< Hostname octets. */
    size_t length; /**< Valid octets. */
} esp8266_hostname_t;
#if ESP8266_ENABLE_DNS
/** @brief IPv4 DNS policy or observed DNS servers. */
typedef struct {
    esp8266_ipv4_t servers[3]; /**< Explicit or observed server addresses. */
    size_t server_count; /**< Number of addresses, 0..3. */
    bool manual; /**< Manual configuration selected. */
} esp8266_dns_config_t;
#endif
#endif
/** @brief SoftAP DHCP configuration. */
typedef struct {
    esp8266_ipv4_t start_address; /**< First lease address. */
    esp8266_ipv4_t end_address; /**< Last lease address. */
    uint32_t lease_time_s; /**< Lease duration in seconds. */
    bool enabled; /**< Server enabled. */
} esp8266_dhcp_server_config_t;
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
/** @brief One DHCP-visible SoftAP station, not an association census. */
typedef struct {
    esp8266_ipv4_t address; /**< Reported client IPv4 address. */
    esp8266_mac_t mac; /**< Reported station MAC. */
} esp8266_dhcp_station_t;
#endif
/** @brief Requested Wi-Fi initialization policy; init performs no AT I/O. */
typedef struct {
    esp8266_wifi_mode_t mode; /**< Desired mode; unknown leaves unchanged. */
} esp8266_wifi_config_t;
/** @brief One scan result; SSID stored separately by caller. */
typedef struct {
    esp8266_mac_t bssid; /**< AP address. */
    int16_t rssi_dbm; /**< Signal strength in dBm. */
    esp8266_auth_mode_t auth_mode; /**< Authentication. */
    uint8_t channel; /**< Channel. */
} esp8266_scan_result_t;
#if ESP8266_ENABLE_WIFI_SCAN
/** @brief Decoded scan row; SSID is a byte span, not a NUL-terminated string. */
typedef struct {
    esp8266_scan_result_t result; /**< AP metadata. */
    uint8_t ssid[32]; /**< Decoded SSID, including hidden/empty SSID. */
    size_t ssid_length; /**< Number of valid SSID octets. */
} esp8266_scan_entry_t;
#endif
/** @brief Network transport. */
typedef enum {
    ESP8266_TRANSPORT_UNKNOWN = 0, /**< Unknown. */
    ESP8266_TRANSPORT_TCP, /**< TCP stream. */
    ESP8266_TRANSPORT_UDP, /**< UDP socket. */
    ESP8266_TRANSPORT_TLS /**< TLS over TCP. */
} esp8266_transport_t;
/** @brief Network connection role. */
typedef enum {
    ESP8266_ROLE_UNKNOWN = 0, /**< Unknown. */
    ESP8266_ROLE_CLIENT, /**< Client. */
    ESP8266_ROLE_SERVER_ACCEPTED, /**< Accepted server connection. */
    ESP8266_ROLE_DATAGRAM /**< Datagram socket. */
} esp8266_connection_role_t;
/** @brief Network link lifecycle. */
typedef enum {
    ESP8266_CONNECTION_UNKNOWN = 0, /**< Unknown. */
    ESP8266_CONNECTION_CLOSED, /**< Closed. */
    ESP8266_CONNECTION_OPENING, /**< Opening. */
    ESP8266_CONNECTION_OPEN, /**< Socket open. */
    ESP8266_CONNECTION_CLOSING, /**< Closing. */
    ESP8266_CONNECTION_FAULT /**< Invalidated. */
} esp8266_connection_state_t;
/** @brief Firmware multiplexing mode. */
typedef enum {
    ESP8266_CONNECTION_MODE_UNKNOWN = 0, /**< Unknown. */
    ESP8266_CONNECTION_MODE_SINGLE, /**< Single link. */
    ESP8266_CONNECTION_MODE_MULTIPLE /**< Multiple links. */
} esp8266_connection_mode_t;
/** @brief Firmware receive mode. */
typedef enum {
    ESP8266_RX_MODE_UNKNOWN = 0, /**< Not established. */
    ESP8266_RX_MODE_ACTIVE, /**< Push receive. */
    ESP8266_RX_MODE_PASSIVE /**< Pull receive. */
} esp8266_rx_mode_t;
/** @brief Identity scoped to the issuing instance and initialization; discard on deinit. */
typedef struct {
    esp8266_session_id_t session_id; /**< Session generation. */
    esp8266_generation_t generation; /**< Link generation. */
    esp8266_link_id_t link_id; /**< Firmware link ID. */
} esp8266_connection_handle_t;
/** @brief Application receive storage. */
typedef enum {
    ESP8266_RX_STORAGE_NONE = 0, /**< No receive storage. */
    ESP8266_RX_STORAGE_LINEAR, /**< Linear buffer. */
    ESP8266_RX_STORAGE_RING, /**< Circular buffer. */
    ESP8266_RX_STORAGE_APPLICATION, /**< Synchronous sink. */
    ESP8266_RX_STORAGE_DATAGRAM /**< Complete UDP payload arena and descriptor queue. */
} esp8266_rx_storage_mode_t;
/** @brief Overflow handling; never silently lose bytes. */
typedef enum {
    ESP8266_RX_OVERFLOW_INVALIDATE = 0, /**< Invalidate affected stream. */
    ESP8266_RX_OVERFLOW_DROP_NEW, /**< Discard new data with loss indication. */
    ESP8266_RX_OVERFLOW_BACKPRESSURE /**< Use only when feasible. */
} esp8266_rx_overflow_policy_t;
/** @brief AT frame metadata; TCP frame boundaries are not application messages. */
typedef struct {
    esp8266_connection_handle_t connection; /**< Connection identity. */
    esp8266_endpoint_t remote; /**< Reported sender. */
    uint32_t frame_length; /**< Wire length. */
    uint32_t frame_offset; /**< Chunk offset. */
    esp8266_transport_t transport; /**< Transport. */
    bool remote_valid; /**< Remote known. */
    bool frame_start; /**< First chunk. */
    bool frame_end; /**< Final chunk. */
} esp8266_rx_info_t;
/** @brief All-or-nothing application chunk delivery. */
typedef enum {
    ESP8266_RX_ACCEPTED = 0, /**< All consumed. */
    ESP8266_RX_BUSY, /**< None consumed; retry only if retained. */
    ESP8266_RX_REJECTED /**< None consumed; apply loss policy. */
} esp8266_rx_status_t;
/**
 * @brief Receives a borrowed network chunk synchronously in process.
 * @param[in] user_context Application context, may be NULL.
 * @param[in] info Borrowed frame metadata.
 * @param[in] data Borrowed bytes, valid until return.
 * @param[in] length Chunk length in bytes.
 * @return All-or-nothing acceptance. No reentry or blocking.
 * @note UDP delivery through this callback requires complete, validated datagrams; chunked
 *     UDP publication is not allowed. BUSY retains the same chunk only if storage permits.
 */
typedef esp8266_rx_status_t (*esp8266_rx_callback_t)(
    void *user_context,
    const esp8266_rx_info_t *info,
    const uint8_t *data,
    size_t length
);
/** @brief Complete UDP datagram metadata; offset is internal to the payload store. */
typedef struct {
    size_t offset; /**< Payload offset. */
    size_t length; /**< Complete datagram length. */
    esp8266_endpoint_t remote; /**< Sender. */
    esp8266_time_t timestamp_ms; /**< Observation time. */
    bool remote_valid; /**< Sender known. */
} esp8266_datagram_t;
/** @brief Caller-owned UDP payload and descriptor queue. */
typedef struct {
    esp8266_buffer_t payload; /**< Payload arena. */
    esp8266_datagram_t *descriptors; /**< Typed descriptor array. */
    size_t descriptor_capacity; /**< Number of records. */
} esp8266_datagram_storage_t;
/**
 * @brief Per-link receive configuration; selected mode must be compiled and feasible.
 * @details Linear/ring modes serve byte streams; UDP uses complete datagram storage or a
 *     validated whole-datagram callback. Never publish partial UDP records. NONE does not
 *     authorize silently discarding data. Loss invalidates a TCP stream regardless of policy.
 */
typedef struct {
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER
    esp8266_buffer_t buffer; /**< Caller-owned stream storage. */
#endif
#if ESP8266_ENABLE_RX_CALLBACK
    esp8266_rx_callback_t callback; /**< Bounded sink. */
    void *user_context; /**< Sink context. */
#endif
#if ESP8266_ENABLE_UDP
    esp8266_datagram_storage_t datagrams; /**< Complete UDP storage. */
#endif
    esp8266_rx_storage_mode_t mode; /**< Storage policy. */
    esp8266_rx_overflow_policy_t overflow; /**< Loss policy. */
} esp8266_rx_config_t;
/** @brief Connection record; application may not mutate while bound. */
typedef struct {
    esp8266_connection_handle_t handle; /**< Identity. */
    esp8266_endpoint_t remote; /**< Observed peer. */
    esp8266_rx_config_t rx; /**< Receive configuration. */
    size_t buffered_rx_bytes; /**< Bytes retained at host. */
    uint32_t firmware_pending_rx_bytes; /**< Last module-reported count. */
#if ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER || ESP8266_ENABLE_UDP
    size_t rx_read_offset; /**< Private storage read offset. */
    size_t rx_write_offset; /**< Private storage write offset. */
#endif
#if ESP8266_ENABLE_UDP
    size_t datagram_head; /**< Private descriptor write position. */
    size_t datagram_tail; /**< Private descriptor read position. */
    size_t datagram_count; /**< Private committed datagram count. */
#endif
    esp8266_connection_state_t state; /**< Lifecycle. */
    esp8266_transport_t transport; /**< Transport. */
    esp8266_connection_role_t role; /**< Role. */
    uint16_t local_port; /**< Observed local port. */
    bool remote_valid; /**< Peer known. */
    bool pending_rx_valid; /**< Pending count valid. */
    bool rx_data_lost; /**< Loss latched. */
} esp8266_connection_t;
/** @brief Caller-owned connection records. */
typedef struct {
    esp8266_connection_t *data; /**< Typed record array. */
    size_t capacity; /**< Number of records. */
} esp8266_connection_storage_t;
/** @brief Requested network mode and host resources. */
typedef struct {
    esp8266_connection_storage_t connections; /**< Connection storage. */
    /** @brief Per-slot policies; one policy for multiple records selects shared RX
     * with SERVER_SHARED_RX enabled. Requires TCP_SERVER, TCP_CLIENT=0,
     * no instance UDP/TLS/PASSIVE_RX/CUSTOM_AT, and a single-client listener.
     * The caller owns one disjoint stream arena; never rebind it while initialized.
     */
    const esp8266_rx_config_t *initial_rx;
    size_t initial_rx_count; /**< Zero, capacity, or one for optional shared server RX. */
    size_t max_rx_chunk_size; /**< Host RX chunk bound. */
    size_t max_tx_chunk_size; /**< Host TX chunk bound. */
    esp8266_connection_mode_t connection_mode; /**< Requested multiplexing. */
    esp8266_rx_mode_t rx_mode; /**< Requested receive mode. */
} esp8266_network_config_t;
/** @brief Datagram destination; short destination does not consume packet. */
typedef struct {
    esp8266_buffer_t buffer; /**< Destination. */
    esp8266_datagram_t info; /**< Output metadata; offset relative to destination. */
} esp8266_datagram_read_t;
/* Transaction and recovery */
/** @brief Default timeouts; active values 1 through INT32_MAX ms. */
typedef struct {
    uint32_t tx_ms; /**< UART acceptance. */
    uint32_t command_ms; /**< Final response. */
    uint32_t prompt_ms; /**< Prompt. */
    uint32_t send_result_ms; /**< Send result. */
    uint32_t boot_ms; /**< Boot. */
    uint32_t recovery_ms; /**< Recovery. */
    uint32_t frame_ms; /**< Frame completion. */
    uint32_t overall_ms; /**< Overall transaction. */
} esp8266_timeout_config_t;
/** @brief Per-operation timeouts; zero inherits default. */
typedef struct {
    uint32_t tx_timeout_ms; /**< TX. */
    uint32_t response_timeout_ms; /**< Response. */
    uint32_t prompt_timeout_ms; /**< Prompt. */
    uint32_t send_timeout_ms; /**< Send result. */
    uint32_t overall_timeout_ms; /**< Overall operation. */
} esp8266_transaction_options_t;
/** @brief Payload ownership policy. */
typedef enum {
    ESP8266_TX_BORROWED = 0, /**< Immutable until terminal result. */
    ESP8266_TX_COPY, /**< Copy into caller-provided staging at admission. */
    ESP8266_TX_STREAM /**< Bounded pull from provider. */
} esp8266_tx_mode_t;
/**
 * @brief Fills a caller-provided TX staging slice at the requested payload offset.
 * @param[in] user_context Provider context.
 * @param[in] offset Total payload offset, in bytes.
 * @param[in,out] destination Writable slice; capacity is the maximum requested count.
 * @param[out] written Number of bytes produced, zero on BUSY/error.
 * @return OK with positive progress, ERROR_BUSY with zero progress, or an error.
 * @note No blocking, no reentry, no pointer retention. Total length is known at admission.
 */
typedef esp8266_status_t (*esp8266_tx_provider_t)(
    void *user_context,
    uint32_t offset,
    esp8266_buffer_t *destination,
    size_t *written
);
/** @brief Custom command descriptor; textual command copied at admission. */
typedef struct {
    esp8266_const_buffer_t command; /**< Text without CR/LF/NUL. */
    esp8266_const_buffer_t payload; /**< Borrowed/copied bytes, length at most UINT32_MAX. */
    esp8266_buffer_t response; /**< Borrowed writable response destination. */
    esp8266_transaction_options_t options; /**< Timeout overrides. */
#if ESP8266_ENABLE_TX_STREAM
    esp8266_tx_provider_t provider; /**< Streaming source. */
    void *provider_context; /**< Retained provider context. */
    uint32_t stream_length; /**< Exact streamed payload length; no implicit narrowing. */
#endif
    uint32_t effects; /**< Requested effects, checked against trusted profile. */
    esp8266_completion_mode_t completion; /**< Requested completion policy. */
    esp8266_tx_mode_t tx_mode; /**< Payload ownership. */
} esp8266_command_t;
/** @brief Command builder inputs; parameters are already profile-encoded. */
typedef struct {
    esp8266_const_buffer_t parameters; /**< Encoded parameters, not raw credentials. */
    esp8266_command_id_t id; /**< Logical command. */
    esp8266_at_command_type_t type; /**< Requested form. */
} esp8266_command_request_t;

/** @brief Command builder output; descriptors are borrowed for this call only. */
typedef struct {
    esp8266_buffer_t *destination; /**< Disjoint writable text buffer. */
    size_t *written; /**< Text length, unchanged on failure. */
} esp8266_command_output_t;
/** @brief Terminal result; confirmed bytes do not imply peer application delivery. */
typedef struct {
    uint32_t bytes_accepted; /**< Payload bytes accepted by UART backend. */
    uint32_t bytes_confirmed; /**< Firmware-confirmed bytes if valid. */
    size_t response_length; /**< Response bytes stored. */
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
    /** @brief Mutually exclusive query payloads.
     * @details Read only the member selected by its valid flag. At most one
     *     Wi-Fi query payload is valid per terminal result. Inactive members
     *     are unspecified, even when their storage overlaps a valid member.
     */
    union {
#if ESP8266_ENABLE_WIFI_STA
        esp8266_hostname_t hostname; /**< Observed station hostname. */
#if ESP8266_ENABLE_DNS
        esp8266_dns_config_t dns; /**< Observed DNS policy and addresses. */
#endif
#endif
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        esp8266_dhcp_server_config_t dhcp_pool; /**< Observed active DHCP range. */
        uint8_t dhcp_state; /**< Queried mask: bit 0 STA, bit 1 AP. */
#endif
        esp8266_static_ipv4_config_t interface_ipv4; /**< Qualified IPv4 query result. */
        esp8266_mac_t interface_mac; /**< Qualified MAC query result. */
    };
    esp8266_wifi_mode_t interface_mode; /**< STATION or SOFTAP for valid interface data. */
    bool interface_ipv4_valid; /**< IPv4 result belongs to this completed query. */
    bool interface_mac_valid; /**< MAC result belongs to this completed query. */
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    bool dhcp_state_valid; /**< Valid only on successful DHCP query. */
    bool dhcp_pool_valid; /**< Valid only on successful pool query. */
#endif
#if ESP8266_ENABLE_WIFI_STA
    bool hostname_valid; /**< Valid only on successful hostname query. */
#if ESP8266_ENABLE_DNS
    bool dns_valid; /**< Valid only on successful DNS query. */
#endif
#endif
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    esp8266_connection_handle_t connection; /**< New socket identity if valid. */
#endif
    esp8266_transaction_id_t transaction_id; /**< Accepted request ID. */
    esp8266_session_id_t session_id; /**< Admission session. */
    esp8266_time_t timestamp_ms; /**< Terminal observation time. */
    uint32_t firmware_error_code; /**< Firmware error if valid. */
    esp8266_status_t status; /**< Terminal status, never PENDING. */
    esp8266_outcome_t outcome; /**< Operation certainty. */
    esp8266_transaction_state_t phase; /**< Phase before termination. */
    bool bytes_confirmed_valid; /**< Confirmed byte count known. */
    bool firmware_error_valid; /**< Firmware code known. */
    bool response_truncated; /**< Response exceeded storage. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    bool connection_valid; /**< Terminal socket identity valid. */
#endif
} esp8266_transaction_result_t;
/** @brief Explicit recovery methods. */
typedef enum {
    ESP8266_RECOVERY_SOFTWARE = 0, /**< Only while synchronized. */
    ESP8266_RECOVERY_RESET, /**< Reset pin. */
    ESP8266_RECOVERY_ENABLE, /**< Enable control. */
    ESP8266_RECOVERY_POWER_CYCLE /**< Actual supply cycle. */
} esp8266_recovery_method_t;
/** @brief Bounded recovery policy; method list retained immutable. */
typedef struct {
    const esp8266_recovery_method_t *methods; /**< Ordered methods. */
    size_t method_count; /**< Method count. */
    uint32_t backoff_ms; /**< Delay between attempts. */
    uint8_t max_attempts; /**< Attempt limit. */
#if ESP8266_ENABLE_AUTO_RECOVERY
    bool automatic; /**< One bounded automatic admission per lost established session. */
#endif
} esp8266_recovery_config_t;
/** @brief Source of initial session trust. */
typedef enum {
    ESP8266_ATTACH_NONE = 0, /**< No clean-session assertion. */
    ESP8266_ATTACH_CLEAN_SESSION, /**< Application asserts clean command-mode boundary. */
    ESP8266_ATTACH_CONTROLLED_RESET /**< Driver establishes boundary by recovery. */
} esp8266_attach_mode_t;
/* Events and diagnostics */
/** @brief Event discriminant; terminal mailbox is authoritative. */
typedef enum {
    ESP8266_EVENT_STATE_CHANGED = 0, /**< State changed. */
    ESP8266_EVENT_MODULE_READY, /**< Module ready. */
    ESP8266_EVENT_MODULE_RESET, /**< Module reset. */
    ESP8266_EVENT_COMMAND_COMPLETED, /**< Command completed. */
    ESP8266_EVENT_WIFI_CONNECTED, /**< Wifi connected. */
    ESP8266_EVENT_WIFI_DISCONNECTED, /**< Wifi disconnected. */
    ESP8266_EVENT_WIFI_GOT_IP, /**< Wifi got ip. */
    ESP8266_EVENT_WIFI_SCAN_COMPLETED, /**< Wifi scan completed. */
    ESP8266_EVENT_AP_STATION_CONNECTED, /**< Ap station connected. */
    ESP8266_EVENT_AP_STATION_DISCONNECTED, /**< Ap station disconnected. */
    ESP8266_EVENT_CONNECTION_OPENED, /**< Connection opened. */
    ESP8266_EVENT_CONNECTION_CLOSED, /**< Connection closed. */
    ESP8266_EVENT_DATA_AVAILABLE, /**< Data available. */
    ESP8266_EVENT_RECOVERY_STARTED, /**< Recovery started. */
    ESP8266_EVENT_RECOVERY_COMPLETED, /**< Recovery completed. */
    ESP8266_EVENT_RECOVERY_FAILED, /**< Recovery failed. */
    ESP8266_EVENT_DATA_LOSS, /**< Data loss. */
    ESP8266_EVENT_QUEUE_OVERFLOW, /**< Queue overflow. */
    ESP8266_EVENT_ERROR /**< Error. */
} esp8266_event_type_t;
/** @brief Lifecycle transition. */
typedef struct {
    esp8266_state_t previous; /**< Old state. */
    esp8266_state_t current; /**< New state. */
} esp8266_state_event_t;
/** @brief Data availability notification, not ownership of payload. */
typedef struct {
    esp8266_connection_handle_t connection; /**< Connection. */
    size_t available_bytes; /**< Host-buffered byte count. */
} esp8266_data_event_t;
/** @brief Connection notification. */
typedef struct {
    esp8266_connection_handle_t connection; /**< Connection. */
    esp8266_connection_state_t state; /**< Observed state. */
} esp8266_connection_event_t;
/** @brief Error or loss notification. */
typedef struct {
    esp8266_status_t status; /**< Error. */
    uint32_t uart_faults; /**< UART fault flags. */
} esp8266_error_event_t;
/** @brief Station state notification. */
typedef struct {
    esp8266_wifi_state_t state; /**< Observed state. */
} esp8266_wifi_event_t;
/** @brief Recovery notification. */
typedef struct {
    esp8266_recovery_method_t method; /**< Method. */
    esp8266_status_t status; /**< Outcome. */
    uint8_t attempt; /**< Attempt number. */
} esp8266_recovery_event_t;
/** @brief Tagged event payload; mapping is documented in esp8266_event_t. */
typedef union {
    esp8266_state_event_t state; /**< Lifecycle transition. */
    esp8266_data_event_t data; /**< Data available. */
    esp8266_connection_event_t connection; /**< Link notification. */
    esp8266_error_event_t error; /**< Error/loss/overflow. */
    esp8266_wifi_event_t wifi; /**< Station state. */
    esp8266_mac_t station_mac; /**< SoftAP station notification. */
    esp8266_recovery_event_t recovery; /**< Recovery progress. */
    esp8266_transaction_id_t transaction_id; /**< Completion/scan notification. */
} esp8266_event_data_t;

/**
 * @brief Optional notification, no payload ownership.
 * @details STATE_CHANGED uses state; MODULE_READY/RESET have no payload; COMMAND_COMPLETED
 *     and WIFI_SCAN_COMPLETED use transaction_id; WIFI_CONNECTED/DISCONNECTED/GOT_IP use wifi;
 *     AP_STATION_CONNECTED/DISCONNECTED use station_mac; CONNECTION_OPENED/CLOSED use connection;
 *     DATA_AVAILABLE uses data; RECOVERY_* uses recovery; DATA_LOSS/QUEUE_OVERFLOW/ERROR use error.
 */
typedef struct {
    esp8266_event_data_t data; /**< Active member selected by type. */
    esp8266_time_t timestamp_ms; /**< Observation time. */
    esp8266_session_id_t session_id; /**< Associated session. */
    esp8266_event_type_t type; /**< Discriminant. */
} esp8266_event_t;
/** @brief Optional caller-owned event queue; NULL and zero disable. */
typedef struct {
    esp8266_event_t *data; /**< Typed storage. */
    size_t capacity; /**< Record count. */
} esp8266_event_storage_t;
/** @brief Error origin. */
typedef enum {
    ESP8266_ERROR_SOURCE_NONE = 0, /**< None. */
    ESP8266_ERROR_SOURCE_PORT, /**< Port. */
    ESP8266_ERROR_SOURCE_UART, /**< Uart. */
    ESP8266_ERROR_SOURCE_PARSER, /**< Parser. */
    ESP8266_ERROR_SOURCE_TRANSACTION, /**< Transaction. */
    ESP8266_ERROR_SOURCE_FIRMWARE, /**< Firmware. */
    ESP8266_ERROR_SOURCE_WIFI, /**< Wifi. */
    ESP8266_ERROR_SOURCE_NETWORK, /**< Network. */
    ESP8266_ERROR_SOURCE_RECOVERY, /**< Recovery. */
    ESP8266_ERROR_SOURCE_APPLICATION /**< Application. */
} esp8266_error_source_t;
/** @brief First fault context retained until explicit successful recovery. */
typedef struct {
    esp8266_time_t timestamp_ms; /**< Observation time. */
    esp8266_session_id_t session_id; /**< Session. */
    esp8266_transaction_id_t transaction_id; /**< Transaction or zero. */
    uint32_t uart_faults; /**< UART flags. */
    uint32_t firmware_error_code; /**< Firmware code. */
    esp8266_status_t status; /**< Root status. */
    esp8266_error_source_t source; /**< Origin. */
    esp8266_state_t driver_state; /**< State at observation. */
    esp8266_transaction_state_t transaction_state; /**< Phase at observation. */
    bool valid; /**< Record valid. */
    bool latched; /**< Fault active. */
    bool firmware_error_valid; /**< Code valid. */
} esp8266_fault_info_t;
/** @brief Uart statistics; counts saturate. */
typedef struct {
    uint32_t rx_bytes; /**< Rx bytes. */
    uint32_t tx_accepted_bytes; /**< Tx accepted bytes. */
    uint32_t rx_calls; /**< Rx calls. */
    uint32_t tx_calls; /**< Tx calls. */
    uint32_t rx_overruns; /**< Rx overruns. */
    uint32_t rx_errors; /**< Rx errors. */
    uint32_t tx_errors; /**< Tx errors. */
    uint32_t tx_busy_count; /**< Tx busy count. */
} esp8266_uart_stats_t;
/** @brief Transaction statistics; counts saturate. */
typedef struct {
    uint32_t accepted; /**< Accepted. */
    uint32_t completed; /**< Completed. */
    uint32_t succeeded; /**< Succeeded. */
    uint32_t failed; /**< Failed. */
    uint32_t timeouts; /**< Timeouts. */
    uint32_t canceled; /**< Canceled. */
    uint32_t unknown_outcomes; /**< Unknown outcomes. */
    uint32_t busy_rejections; /**< Busy rejections. */
    uint32_t firmware_errors; /**< Firmware errors. */
    uint32_t max_duration_ms; /**< Max duration ms. */
} esp8266_transaction_stats_t;
/** @brief Parser statistics; counts saturate. */
typedef struct {
    uint32_t lines_processed; /**< Lines processed. */
    uint32_t frames_processed; /**< Frames processed. */
    uint32_t malformed_headers; /**< Malformed headers. */
    uint32_t invalid_lengths; /**< Invalid lengths. */
    uint32_t line_overflows; /**< Line overflows. */
    uint32_t discarded_bytes; /**< Discarded bytes. */
    uint32_t unknown_messages; /**< Unknown messages. */
    uint32_t synchronization_losses; /**< Synchronization losses. */
} esp8266_parser_stats_t;
/** @brief Network statistics; counts saturate. */
typedef struct {
    uint32_t rx_payload_bytes; /**< Rx payload bytes. */
    uint32_t tx_payload_accepted_bytes; /**< Tx payload accepted bytes. */
    uint32_t rx_dropped_bytes; /**< Rx dropped bytes. */
    uint32_t rx_dropped_datagrams; /**< Rx dropped datagrams. */
    uint32_t connections_opened; /**< Connections opened. */
    uint32_t connections_closed; /**< Connections closed. */
    uint32_t wifi_disconnects; /**< Wifi disconnects. */
    uint32_t receive_overflows; /**< Receive overflows. */
} esp8266_network_stats_t;
/** @brief Recovery statistics; counts saturate. */
typedef struct {
    uint32_t attempts; /**< Attempts. */
    uint32_t succeeded; /**< Succeeded. */
    uint32_t failed; /**< Failed. */
    uint32_t software_resets; /**< Software resets. */
    uint32_t hardware_resets; /**< Hardware resets. */
    uint32_t enable_resets; /**< Enable resets. */
    uint32_t power_cycles; /**< Power cycles. */
    uint32_t unexpected_restarts; /**< Unexpected restarts. */
} esp8266_recovery_stats_t;
/** @brief Optional saturating counters, caller-owned. */
typedef struct {
    esp8266_uart_stats_t uart; /**< UART. */
    esp8266_transaction_stats_t transaction; /**< Transactions. */
    esp8266_parser_stats_t parser; /**< Parser. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    esp8266_network_stats_t network; /**< Network. */
#endif
    esp8266_recovery_stats_t recovery; /**< Recovery. */
    bool saturated; /**< Any counter saturated. */
} esp8266_statistics_t;
/** @brief Logging severity. */
typedef enum {
    ESP8266_LOG_NONE = 0, /**< Disabled. */
    ESP8266_LOG_ERROR, /**< Errors. */
    ESP8266_LOG_WARNING, /**< Warnings. */
    ESP8266_LOG_INFO, /**< Information. */
    ESP8266_LOG_DEBUG, /**< Debug. */
    ESP8266_LOG_TRACE /**< Trace. */
} esp8266_log_level_t;
/** @brief Structured logging record. */
typedef enum {
    ESP8266_LOG_CODE_STATE_CHANGED = 0, /**< State changed. */
    ESP8266_LOG_CODE_COMMAND_ACCEPTED, /**< Command accepted. */
    ESP8266_LOG_CODE_COMMAND_COMPLETED, /**< Command completed. */
    ESP8266_LOG_CODE_COMMAND_TIMEOUT, /**< Command timeout. */
    ESP8266_LOG_CODE_UART_ERROR, /**< Uart error. */
    ESP8266_LOG_CODE_RX_OVERFLOW, /**< Rx overflow. */
    ESP8266_LOG_CODE_PARSER_ERROR, /**< Parser error. */
    ESP8266_LOG_CODE_SYNC_LOST, /**< Sync lost. */
    ESP8266_LOG_CODE_FIRMWARE_IDENTIFIED, /**< Firmware identified. */
    ESP8266_LOG_CODE_RECOVERY_STARTED, /**< Recovery started. */
    ESP8266_LOG_CODE_RECOVERY_COMPLETED, /**< Recovery completed. */
    ESP8266_LOG_CODE_RECOVERY_FAILED, /**< Recovery failed. */
    ESP8266_LOG_CODE_EVENT_DROPPED /**< Event dropped. */
} esp8266_log_code_t;
/** @brief Structured log; no raw credentials, commands or payload. */
typedef struct {
    esp8266_time_t timestamp_ms; /**< Observation time. */
    esp8266_session_id_t session_id; /**< Session. */
    esp8266_transaction_id_t transaction_id; /**< Transaction or zero. */
    uint32_t value; /**< State for STATE_CHANGED, UART flags for UART_ERROR; otherwise zero. */
    esp8266_log_level_t level; /**< Severity. */
    esp8266_log_code_t code; /**< Record category. */
    esp8266_status_t status; /**< Associated status. */
} esp8266_log_record_t;
/**
 * @brief Receives a structured record synchronously; non-blocking, no reentry.
 * @param[in] user_context Application context.
 * @param[in] record Borrowed record, valid only until return.
 */
typedef void (*esp8266_log_callback_t)(void *user_context, const esp8266_log_record_t *record);
/** @brief Optional logging policy. */
typedef struct {
    esp8266_log_callback_t callback; /**< Log sink. */
    void *user_context; /**< Context. */
    esp8266_log_level_t level; /**< Maximum verbosity. */
} esp8266_log_config_t;
/** @brief Independent hardware, software and firmware domains. */
typedef struct {
    uint32_t hardware; /**< Declared hardware. */
    uint32_t software_compiled; /**< Build-selected features; not proof of implementation. */
    uint32_t software_enabled; /**< Enabled instance software. */
    esp8266_firmware_caps_t firmware; /**< Last established support; qualify with synchronization. */
} esp8266_capabilities_t;
/** @brief Read-only copy of transaction progress. */
typedef struct {
    size_t command_bytes_accepted; /**< Active command bytes; zero when inactive. */
    uint32_t payload_bytes_accepted; /**< Active or retained terminal payload bytes. */
    esp8266_transaction_id_t transaction_id; /**< Active or retained ID. */
    esp8266_time_t started_ms; /**< Active start time; zero when inactive. */
    esp8266_time_t deadline_ms; /**< Nearest active deadline. */
    esp8266_transaction_state_t state; /**< Phase. */
    bool active; /**< Transaction active. */
    bool deadline_valid; /**< Deadline valid. */
    bool result_pending; /**< Unread terminal result. */
} esp8266_transaction_snapshot_t;
/** @brief Last established network state. */
typedef struct {
    size_t open_connections; /**< Current-session OPEN records; zero if table invalid. */
    size_t tracked_connections; /**< Current-session allocated identities, including closed. */
    esp8266_wifi_mode_t wifi_mode; /**< Observed mode. */
    esp8266_wifi_state_t station_state; /**< Observed STA state. */
    esp8266_ap_state_t ap_state; /**< Observed AP state. */
    esp8266_connection_mode_t connection_mode; /**< Observed multiplexing. */
    esp8266_rx_mode_t rx_mode; /**< Observed receive mode. */
    bool configuration_valid; /**< Enabled domains have known observed modes in a trusted session. */
    bool connection_table_valid; /**< Link state known. */
} esp8266_network_snapshot_t;
/** @brief Coherent processed state; no hidden UART operation. */
typedef struct {
    esp8266_capabilities_t capabilities; /**< Capability domains. */
    esp8266_transaction_snapshot_t transaction; /**< Transaction. */
#if ESP8266_ENABLE_WIFI || ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    esp8266_network_snapshot_t network; /**< Network state. */
#endif
    esp8266_fault_info_t fault; /**< Root fault. */
    esp8266_time_t timestamp_ms; /**< Last process time; zero initially or at wrap. */
    esp8266_session_id_t session_id; /**< Session. */
    uint32_t dropped_events; /**< Saturating queue drops; disabled queue is not a drop. */
    esp8266_state_t state; /**< Lifecycle. */
    esp8266_status_t last_error; /**< Last operational error. */
    bool synchronized; /**< Trusted command session. */
    bool event_loss; /**< Event loss or continuity gap. */
} esp8266_snapshot_t;
/** @brief Module-reported heap; not host MCU RAM. */
typedef struct {
    uint32_t free_heap_bytes; /**< Current free heap. */
    uint32_t minimum_free_heap_bytes; /**< Minimum free heap. */
    esp8266_time_t timestamp_ms; /**< Observation time. */
    bool valid; /**< Measurement valid. */
} esp8266_module_memory_info_t;
/* Configuration and instance storage */
/** @brief Initial instance configuration; init has no port side effects. */
typedef struct {
    esp8266_uart_config_t uart; /**< Host UART configuration. */
    esp8266_workspace_t workspace; /**< Borrowed scratch storage. */
    esp8266_timeout_config_t timeouts; /**< Default deadlines. */
    esp8266_command_table_t command_table; /**< Explicit override; no per-entry fallback. */
    esp8266_profile_registry_t profile_registry; /**< Optional immutable registry. */
    esp8266_recovery_config_t recovery; /**< Manual policy; automatic is gated by build. */
#if ESP8266_ENABLE_STATISTICS
    esp8266_statistics_t *statistics; /**< Caller-owned counters; NULL disables. */
#endif
#if ESP8266_ENABLE_LOGGING
    esp8266_log_config_t logging; /**< Optional structured logging. */
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_storage_t event_storage; /**< Optional queue storage. */
#endif
#if ESP8266_ENABLE_WIFI
    esp8266_wifi_config_t wifi; /**< Requested Wi-Fi policy. */
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    esp8266_network_config_t network; /**< Requested network resources. */
#endif
    esp8266_profile_selection_t profile; /**< Expected family. */
    esp8266_attach_mode_t attach_mode; /**< Initial trust policy. */
    uint32_t features; /**< Enabled optional software bits. */
    bool disable_command_echo; /**< Opt in to verified ATE0 before READY (ESP-AT 2.3). */
} esp8266_config_t;
/** @brief Incremental parser phase. */
typedef enum {
    ESP8266_PARSER_TEXT = 0, /**< Text. */
    ESP8266_PARSER_HEADER, /**< Incremental header. */
    ESP8266_PARSER_BINARY, /**< Known-length payload. */
    ESP8266_PARSER_DISCARD_BINARY, /**< Discard exact known length. */
    ESP8266_PARSER_LOST /**< Untrusted framing. */
} esp8266_parser_state_t;
/** @brief Private-by-contract parser storage; layout provisional. */
typedef struct {
    size_t line_length; /**< Accumulated text bytes, excluding CR/LF. */
    size_t chunk_offset; /**< Retained chunk offset. */
    size_t chunk_length; /**< Retained chunk length. */
    uint32_t frame_length; /**< Wire length. */
    uint32_t frame_remaining; /**< Remaining bytes. */
    esp8266_time_t frame_deadline_ms; /**< Frame deadline. */
    esp8266_parser_state_t state; /**< Phase. */
    bool frame_deadline_valid; /**< Deadline armed. */
    bool cr_pending; /**< CR consumed; next text byte must be LF. */
    bool header_quoted; /**< Inside a quoted header field. */
} esp8266_parser_context_t;
/** @brief Private-by-contract active transaction storage. */
typedef struct {
    esp8266_command_t command; /**< Copied descriptor. */
    size_t command_offset; /**< Command progress. */
#if ESP8266_ENABLE_TX_STREAM
    size_t tx_chunk_offset; /**< Retained streaming chunk position. */
    size_t tx_chunk_length; /**< Retained streaming chunk length. */
#endif
    size_t command_length; /**< Staged wire length, including CR/LF. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    esp8266_connection_handle_t target; /**< Captured send target; zero generation if absent. */
#endif
    uint32_t payload_offset; /**< Payload progress. */
    size_t response_length; /**< Stored response. */
    esp8266_transaction_id_t id; /**< Request ID. */
    esp8266_session_id_t session_id; /**< Admission session. */
    esp8266_time_t started_ms; /**< Start. */
    esp8266_time_t phase_deadline_ms; /**< Phase deadline. */
    esp8266_time_t overall_deadline_ms; /**< Overall deadline. */
    esp8266_transaction_state_t state; /**< Phase. */
    /** @brief Any possible wire exposure during this public operation.
     * @details Arm before write_tx; restore previous value only on guaranteed no-effect return.
     *     Never clear on TX idle, or between internal commands of a composite operation.
     */
    bool wire_exposed;
    uint32_t firmware_error_code; /**< Staged SYSLOG detail; zero means absent. */
    bool echo_seen; /**< One exact command echo after complete TX. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS || ESP8266_ENABLE_UDP
    bool recv_seen; /**< Optional exact AT-port receipt, once per send. */
#endif
#if ESP8266_ENABLE_TCP_SERVER
    bool server_child; /**< Internal child; never a public result. */
#endif
#if ESP8266_ENABLE_WIFI
    uint8_t wifi_observation; /**< Typed Wi-Fi command kind, zero if none. */
    esp8266_wifi_mode_t wifi_mode; /**< Candidate mode; publish only after terminal OK. */
#if ESP8266_ENABLE_WIFI_STA || ESP8266_ENABLE_WIFI_AP
    /* One observation owns the candidate until terminal publication.
     * IPv4 is the first member for aggregate initialization; other members
     * read before their first complete assignment are initialized at admission. */
    union {
        esp8266_static_ipv4_config_t ipv4_candidate; /**< Staged interface query. */
        esp8266_mac_t mac_candidate; /**< Staged MAC query. */
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
        esp8266_dhcp_server_config_t dhcp_pool_candidate; /**< Staged pool query. */
        uint8_t dhcp_candidate; /**< Observed mask plus one; zero means absent. */
#endif
#if ESP8266_ENABLE_WIFI_STA
        esp8266_hostname_t hostname_candidate; /**< Staged hostname response. */
#if ESP8266_ENABLE_DNS
        esp8266_dns_config_t dns_candidate; /**< Staged DNS response. */
#endif
#endif
    };
    uint8_t ipv4_seen; /**< Three distinct IPv4 fields. */
    bool ipv4_conflict; /**< Concurrent station association/address observation. */
    bool mac_seen; /**< Exactly one MAC response. */
#endif
#if ESP8266_ENABLE_WIFI_SCAN || ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
    bool scan_truncated; /**< Whole-row prefix storage exhausted (scan or CWLIF). */
#endif
#if ESP8266_ENABLE_WIFI_STA
    uint8_t wifi_evidence; /**< Ordered association and IPv4 evidence. */
    bool wifi_error_seen; /**< One CWJAP failure detail. */
#if ESP8266_ENABLE_DNS
    bool dns_seen; /**< Exactly one DNS response. */
#endif
#endif
#endif
#if ESP8266_ENABLE_NETWORK
    uint8_t network_observation; /**< Exact qualified network command kind, zero if none. */
    uint8_t network_value; /**< Candidate wire value; published only after qualified OK. */
    bool network_seen; /**< Exactly one expected mode response observed. */
    bool network_conflict; /**< Unsolicited report or nonempty socket census. */
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP
    size_t network_slot; /**< Reserved link slot, for typed lifecycle operation. */
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
    uint32_t pull_requested; /**< Maximum bytes reserved for passive pull. */
    uint32_t pull_actual; /**< Parsed exact binary response length. */
    uint32_t pull_written; /**< Staged bytes, not yet published to reader. */
    bool pull_pending_refresh; /**< New absolute IPD observation after header. */
#endif
#endif
#endif
    bool cancel_requested; /**< Cancellation pending. */
    bool phase_deadline_valid; /**< Phase armed. */
    bool overall_deadline_valid; /**< Overall armed. */
} esp8266_transaction_context_t;
/** @brief Terminal mailbox ownership. */
typedef enum {
    ESP8266_MAILBOX_EMPTY = 0, /**< No reservation. */
    ESP8266_MAILBOX_RESERVED, /**< Active request owns slot. */
    ESP8266_MAILBOX_PENDING /**< Unread terminal result. */
} esp8266_mailbox_state_t;
/** @brief Mandatory terminal storage. */
typedef struct {
    esp8266_transaction_result_t result; /**< Retained result. */
    esp8266_mailbox_state_t state; /**< Exclusive ownership state. */
} esp8266_terminal_mailbox_t;
/** @brief Owner-only circular queue indices. */
typedef struct {
    size_t head; /**< Write index. */
    size_t tail; /**< Read index. */
    size_t count; /**< Occupied records. */
} esp8266_event_queue_context_t;
/** @brief Private Wi-Fi state; no credential duplication. */
typedef struct {
    esp8266_wifi_mode_t mode; /**< Observed mode. */
    esp8266_wifi_state_t station; /**< Station state. */
    esp8266_ap_state_t ap; /**< AP state. */
    bool volatile_config; /**< SYSSTORE=0 acknowledged in the current session. */
#if ESP8266_ENABLE_WIFI_AP
    esp8266_static_ipv4_config_t ap_ipv4; /**< Qualified AP IPv4 interface. */
    bool ap_ipv4_known; /**< Current subnet evidence. */
    bool ap_dhcp_known; /**< Acknowledged service state. */
    bool ap_dhcp_enabled; /**< Valid only when ap_dhcp_known. */
    bool ap_lease_known; /**< Custom lease settings acknowledged. */
#endif
#if ESP8266_ENABLE_WIFI_SCAN
    bool scan_prepared; /**< Five-field CWLAPOPT acknowledged in this mode/session. */
#endif
#if ESP8266_ENABLE_WIFI_STA
    esp8266_ip_mode_t ip_mode; /**< Acknowledged address policy, not a live lease. */
#endif
} esp8266_wifi_context_t;
#if ESP8266_ENABLE_TCP_SERVER
typedef struct {
    uint8_t data[32];
    size_t length;
} esp8266_server_text_t;

typedef struct {
    esp8266_server_text_t query;
    esp8266_server_text_t limit;
    esp8266_server_text_t start;
    esp8266_server_text_t timeout;
    esp8266_server_text_t stop;
} esp8266_server_plan_t;

typedef enum {
    ESP8266_SERVER_IDLE = 0,
    ESP8266_SERVER_QUERY,
    ESP8266_SERVER_LIMIT,
    ESP8266_SERVER_START,
    ESP8266_SERVER_TIMEOUT,
    ESP8266_SERVER_LISTENING,
    ESP8266_SERVER_STOP,
    ESP8266_SERVER_STOPPED,
    ESP8266_SERVER_BLOCKED,
    ESP8266_SERVER_UNKNOWN
} esp8266_server_phase_t;

typedef enum {
    ESP8266_LISTENER_UNKNOWN = 0,
    ESP8266_LISTENER_ABSENT,
    ESP8266_LISTENER_POSSIBLE,
    ESP8266_LISTENER_ACTIVE
} esp8266_listener_state_t;

typedef enum {
    ESP8266_SERVER_EVIDENCE_NONE = 0,
    ESP8266_SERVER_EVIDENCE_ABSENT,
    ESP8266_SERVER_EVIDENCE_PRESENT,
    ESP8266_SERVER_EVIDENCE_INVALID
} esp8266_server_evidence_t;

/* The executor owns the immutable plan and the serialized driver session.
 * The ownership flag means route/contain possible inbound links; it does
 * not authorize publishing a socket without separately validating its ID.
 */
typedef struct {
    esp8266_session_id_t session_id;
    esp8266_transaction_id_t last_id;
    esp8266_transaction_id_t active_id;
    esp8266_server_phase_t phase;
    esp8266_listener_state_t listener;
    esp8266_server_evidence_t evidence;
    uint16_t port; /**< Executor-owned immutable local port. */
    uint16_t max_connections; /**< Executor-owned concurrent limit. */
    esp8266_server_plan_t plan; /**< Immutable preflighted command spans. */
    esp8266_time_t started_ms; /**< Parent clock origin. */
    uint32_t interval_ms; /**< Non-renewable parent interval. */
    esp8266_status_t executor_status; /**< Private setup completion. */
    bool executor_active; /**< Exclusive setup owner between children. */
    bool inbound_owned;
    bool limit_confirmed;
    bool timeout_confirmed;
} esp8266_server_state_t;

/** @brief Retained server parent result; survives network/session invalidation. */
typedef struct {
    esp8266_session_id_t session_id;
    esp8266_transaction_id_t parent_id; /**< Consumed on parent admission, never reused. */
    esp8266_transaction_id_t first_child_id; /**< First possible private child ID. */
    esp8266_status_t status;
    esp8266_outcome_t outcome;
    bool stopping; /**< STOP rather than START. */
    bool pending; /**< Retained terminal record; true on successful take. */
} esp8266_server_result_t;
#endif
/** @brief Private network state. */
typedef struct {
    esp8266_connection_mode_t mode; /**< Observed multiplexing. */
    esp8266_rx_mode_t rx_mode; /**< Observed RX mode. */
    bool table_valid; /**< Connection table valid. */
    bool remote_info_known; /**< Observed CIPDINFO setting, not a requested default. */
    bool remote_info; /**< Observed CIPDINFO=1. */
    esp8266_connection_handle_t rx_target; /**< Current binary frame owner. */
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_server_state_t server; /**< Private listener ownership and progress. */
#endif
#if ESP8266_ENABLE_UDP
    esp8266_datagram_t udp_stage; /**< Unpublished datagram metadata. */
    size_t udp_written; /**< Unpublished bytes in free payload arena. */
#endif
} esp8266_network_context_t;
/** @brief Private physical recovery progress. */
typedef enum {
    ESP8266_PHYSICAL_IDLE = 0, /**< No physical transition accepted. */
    ESP8266_PHYSICAL_ARM_HOLD, /**< Await fresh post-assert clock sample. */
    ESP8266_PHYSICAL_HOLD, /**< Board-qualified inactive guard. */
    ESP8266_PHYSICAL_RETIRE_RX, /**< Inactive; establish new RX epoch. */
    ESP8266_PHYSICAL_RELEASE, /**< RX retired; restore active control. */
    ESP8266_PHYSICAL_ARM_SETTLE, /**< Await fresh post-power-on clock sample. */
    ESP8266_PHYSICAL_SETTLE, /**< Supply settling guard. */
    ESP8266_PHYSICAL_DONE, /**< Physical primitive complete, not synchronized. */
    ESP8266_PHYSICAL_CONTROL_UNKNOWN /**< Actuator state cannot be proven. */
} esp8266_physical_phase_t;
/** @brief Pre-probe boot qualification progress, private by contract. */
typedef enum {
    ESP8266_BOOT_IDLE = 0, /**< Boot guard not armed. */
    ESP8266_BOOT_WAIT, /**< Await current boot evidence. */
    ESP8266_BOOT_QUALIFIED, /**< Boundary proven; profile/session still unqualified. */
    ESP8266_BOOT_FAILED /**< Qualification failed; fault containment required. */
} esp8266_boot_phase_t;
/** @brief Old TX retirement policy before physical recovery. */
typedef enum {
    ESP8266_RETIRE_QUERY = 0, /**< Observe idle before requesting abort. */
    ESP8266_RETIRE_ABORT, /**< One abort request eligible after BUSY query. */
    ESP8266_RETIRE_ABORT_ACCEPTED /**< Request accepted; only idle queries allowed. */
} esp8266_retire_phase_t;
/** @brief Software reset transport, independent of physical actuator ownership. */
typedef enum {
    ESP8266_SOFT_RESET_IDLE = 0,
    ESP8266_SOFT_RESET_ARM,
    ESP8266_SOFT_RESET_TX,
    ESP8266_SOFT_RESET_RETIRE_TX,
    ESP8266_SOFT_RESET_DONE,
    ESP8266_SOFT_RESET_FAILED
} esp8266_soft_reset_phase_t;
/** @brief Internal AT bootstrap probe phases; not a public transaction. */
typedef enum {
    ESP8266_AT_PROBE_IDLE = 0, /**< Await admission to the probe. */
    ESP8266_AT_PROBE_TX, /**< Accept the exact AT command prefix. */
    ESP8266_AT_PROBE_WAIT, /**< Await a complete terminal line. */
    ESP8266_AT_PROBE_DONE, /**< AT accepted; identity remains unqualified. */
    ESP8266_AT_PROBE_FAILED /**< Fatal observation; contain before further work. */
} esp8266_at_probe_phase_t;
/** @brief Lifetime of one response accumulator. */
typedef enum {
    ESP8266_GMR_IDLE = 0,
    ESP8266_GMR_COLLECTING,
    ESP8266_GMR_DONE,
    ESP8266_GMR_FAILED
} esp8266_gmr_phase_t;

/** @brief Observed fields; none of these bits qualify a firmware profile. */
#define ESP8266_GMR_AT_VERSION  (UINT8_C(1) << 0)
#define ESP8266_GMR_SDK_VERSION (UINT8_C(1) << 1)
#define ESP8266_GMR_COMPILE     (UINT8_C(1) << 2)
#define ESP8266_GMR_BIN_VERSION (UINT8_C(1) << 3)

/** @brief Private candidate; caller owns exact identity storage. */
typedef struct {
    esp8266_firmware_info_t info;
    esp8266_buffer_t identity; /**< Borrowed writable transcript buffer. */
    size_t used; /**< Complete identity lines including CR/LF, no NUL. */
    esp8266_gmr_phase_t phase;
    uint8_t seen;
    bool echo_seen;
    bool esp8266_marker; /**< Exact target marker in AT metadata, not hardware proof. */
} esp8266_gmr_context_t;

/** @brief Manual recovery progress; automatic scheduling is optional. */
typedef struct {
    size_t method_index; /**< Current method. */
    esp8266_time_t deadline_ms; /**< Overall manual recovery deadline. */
    esp8266_time_t physical_deadline_ms; /**< Mutually exclusive physical/boot/probe/backoff guard. */
    esp8266_physical_phase_t physical_phase; /**< Physical execution phase. */
    esp8266_retire_phase_t retire_phase; /**< Old TX retirement/abort policy. */
    esp8266_boot_phase_t boot_phase; /**< Pre-probe qualification phase. */
    esp8266_soft_reset_phase_t software_phase; /**< Software reset transport. */
    uint8_t software_offset; /**< Definitely accepted reset prefix, 0..8. */
    uint8_t software_echo_offset; /**< Matched reset echo prefix before TX completion. */
    esp8266_at_probe_phase_t at_probe_phase; /**< Internal AT probe phase. */
    uint8_t at_probe_offset; /**< Definitely accepted AT prefix, 0..4. */
    bool at_probe_echo_seen; /**< At most one canonical AT echo. */
    esp8266_at_probe_phase_t gmr_probe_phase; /**< GMR transport uses the same phase machine. */
    uint8_t gmr_probe_offset; /**< Definitely accepted GMR prefix, 0..8. */
    esp8266_at_probe_phase_t echo_probe_phase; /**< Optional post-identity ATE0. */
    uint8_t echo_probe_offset; /**< Definitely accepted ATE0 prefix, 0..6. */
    bool echo_probe_seen; /**< At most one canonical ATE0 echo. */
    esp8266_gmr_context_t gmr; /**< Current unpublished identity candidate. */
    uint8_t attempt; /**< Started first attempt or reserved subsequent attempt number. */
    bool retry_wait; /**< Backoff owns physical_deadline_ms; no hardware work. */
    bool deadline_valid; /**< Deadline armed. */
} esp8266_recovery_context_t;
/** @brief Initial attach request lifetime, private by contract. */
typedef enum {
    ESP8266_START_NOT_REQUESTED = 0, /**< Initial assertion not consumed. */
    ESP8266_START_QUEUED, /**< Accepted; process has not begun attach. */
    ESP8266_START_ACTIVE, /**< Process owns the initial attach. */
    ESP8266_START_FINISHED /**< Initial assertion spent, even on failure. */
} esp8266_start_phase_t;
/** @brief Caller-owned instance; private fields, zero-initialize before first init. */
struct esp8266_handle {
    const esp8266_port_t *port; /**< Borrowed immutable port. */
    const esp8266_profile_t *profile; /**< Selected qualified profile. */
    esp8266_config_t config; /**< Copied configuration. */
    esp8266_parser_context_t parser; /**< Incremental parser. */
    esp8266_transaction_context_t transaction; /**< Active transaction. */
    esp8266_terminal_mailbox_t terminal; /**< Reserved result. */
    esp8266_firmware_info_t firmware; /**< Observed identity. */
    esp8266_firmware_caps_t firmware_caps; /**< Established support. */
    esp8266_fault_info_t fault; /**< Root cause. */
    esp8266_recovery_context_t recovery; /**< Manual recovery context. */
#if ESP8266_ENABLE_WIFI
    esp8266_wifi_context_t wifi; /**< Wi-Fi state. */
#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
    esp8266_network_context_t network; /**< Network state. */
#endif
#if ESP8266_ENABLE_TCP_SERVER
    esp8266_server_result_t server_result; /**< Private parent result, independent of network state. */
#endif
#if ESP8266_ENABLE_EVENT_QUEUE
    esp8266_event_queue_context_t event_queue; /**< Queue indices. */
    size_t process_events_remaining; /**< Optional event allowance during READY executor. */
    bool process_event_budget_active; /**< Scoped to serialized process invocation. */
#endif
#if ESP8266_ENABLE_AUTO_RECOVERY
    esp8266_time_t auto_recovery_due_ms; /**< Retry deadline. */
#endif
    esp8266_session_id_t session_id; /**< Current session, zero if absent. */
    esp8266_transaction_id_t next_transaction_id; /**< Non-reused ID within initialization. */
    esp8266_time_t last_process_ms; /**< Last processing time. */
    esp8266_time_t start_deadline_ms; /**< Initial stage deadline while queued/active. */
    uint32_t dropped_events; /**< Saturating lost-event count. */
    esp8266_status_t last_error; /**< Last operational error. */
    esp8266_state_t state; /**< Lifecycle. */
    esp8266_start_phase_t start_phase; /**< Initial attach ownership. */
    bool event_loss; /**< Notification continuity lost. */
#if ESP8266_ENABLE_AUTO_RECOVERY
    bool auto_recovery_due_valid; /**< Automatic admission timer armed. */
    bool auto_recovery_wait_result; /**< Wait for retained result, then arm timer. */
#endif
    bool synchronized; /**< Trusted session. */
    /** @brief Old driver TX may still reach the module.
     * @details Arm before offering TX; BUSY or OK with zero acceptance may preserve the
     *     prior value if no side effects are guaranteed. ERROR retains uncertainty even
     *     at zero acceptance. Clear only on proven retirement of all old driver TX, not
     *     merely transaction termination, timeout, cancellation or module reset.
     */
    bool tx_quiescence_required;
};
/** @brief Connection request; desired link may be selected by profile. */
typedef struct {
    esp8266_remote_host_t remote; /**< Remote host. */
    esp8266_transport_t transport; /**< Transport. */
    uint16_t local_port; /**< Requested local port; zero means profile default. */
} esp8266_connect_request_t;
/** @brief Network send input; payload ownership follows selected TX mode. */
typedef struct {
    const esp8266_connection_handle_t *connection; /**< Target identity, read during admission only. */
    esp8266_const_buffer_t payload; /**< Payload, length at most UINT32_MAX. */
    esp8266_transaction_options_t options; /**< Timeouts. */
#if ESP8266_ENABLE_TX_STREAM
    esp8266_tx_provider_t provider; /**< Streaming source. */
    void *provider_context; /**< Provider context. */
    uint32_t stream_length; /**< Exact stream length. */
#endif
    esp8266_tx_mode_t tx_mode; /**< Ownership policy. */
} esp8266_send_request_t;

/** @brief Synchronous stream read input; no descriptor is retained. */
typedef struct {
    const esp8266_connection_handle_t *connection; /**< Current connection identity. */
    esp8266_buffer_t *destination; /**< Writable destination descriptor. */
} esp8266_read_request_t;

/** @brief Passive receive admission; no descriptor is retained. */
typedef struct {
    const esp8266_connection_handle_t *connection; /**< Current connection identity. */
    uint32_t maximum; /**< Nonzero upper bound on requested bytes. */
} esp8266_pull_request_t;

/** @brief UDP send input. */
typedef struct {
    esp8266_send_request_t send; /**< Payload request. */
    esp8266_endpoint_t remote; /**< Optional peer override. */
    bool remote_valid; /**< Override provided. */
} esp8266_datagram_send_t;
/** @brief Server request. */
typedef struct {
    uint16_t port; /**< Local port. */
    uint16_t max_connections; /**< Requested connection limit. */
    esp8266_transport_t transport; /**< Server transport. */
} esp8266_server_config_t;

/** @brief Complete listener setup request, consumed during admission. */
typedef struct {
    esp8266_server_config_t config; /**< Listener configuration. */
    uint16_t timeout_s; /**< Firmware idle connection timeout, seconds. */
    uint32_t overall_ms; /**< Non-renewable parent deadline, milliseconds. */
} esp8266_server_start_request_t;

/* Public API declarations. */
#if ESP8266_ENABLE_TCP_SERVER
/**
 * @brief Admits exclusive normal-mode TCP listener setup.
 * @details Requires a qualified empty multi-link active-RX table, prebound
 *     stream storage and ESP8266_FEATURE_TCP_SERVER. Shared RX requires
 *     max_connections=1; a new CONNECT with any prior unread RX invalidates
 *     network trust without replacing or overwriting the old record.
 *     Executes QUERY, LIMIT,
 *     START and TIMEOUT through process; no UART transmission on admission.
 *     The overall deadline is non-renewable; timeout_s is the firmware
 *     idle-connection timeout in seconds (0..7200). No implicit recovery.
 * @param[in,out] handle Initialized serialized owner.
 * @param[in] request Complete start request; read only during admission, never retained.
 * @param[out] transaction_id Reserved parent ID, unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an applicable error.
 * @pre Output storage is writable and disjoint from all driver storage.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_server_start(
    esp8266_handle_t *handle,
    const esp8266_server_start_request_t *request,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Admits graceful listener deletion without closing accepted sockets.
 * @details An unread parent result blocks another start or stop. Existing
 *     accepted identities and buffered RX survive confirmed stop.
 * @param[out] transaction_id Reserved parent ID, unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an applicable error.
 * @pre Output storage is writable and disjoint from all driver storage.
 * @note Serialized owner only.
 */
esp8266_status_t esp8266_server_stop(
    esp8266_handle_t *handle, uint32_t overall_ms,
    esp8266_transaction_id_t *transaction_id);

/**
 * @brief Cancels only the matching active server parent.
 * @details Cancellation is not rollback. A wire-exposed operation may have
 *     an UNKNOWN outcome. No private child ID is a valid cancellation target.
 * @return ESP8266_PENDING for an accepted request, or an applicable error.
 * @note Serialized owner only.
 */
esp8266_status_t esp8266_server_cancel(
    esp8266_handle_t *handle, esp8266_transaction_id_t transaction_id);

/**
 * @brief Consumes one retained server parent result, including after recovery.
 * @details Independent of esp8266_take_result. The result describes the
 *     original operation, not the current listener. first_child_id is
 *     diagnostic only. Failure leaves the destination unchanged.
 * @pre Output storage is writable and disjoint from all driver storage.
 * @note Serialized owner only; no UART I/O.
 */
esp8266_status_t esp8266_server_take_result(
    esp8266_handle_t *handle, esp8266_server_result_t *result);

/**
 * @brief Copies the locally observed server lifecycle phase.
 * @details IDLE means no owned server operation in the current session,
 *     not proof of remote listener absence. UNKNOWN indicates lost
 *     synchronization or invalidated owned observations. No UART I/O.
 * @pre Output storage is writable and disjoint from all driver storage.
 * @note Serialized owner only; failure leaves the destination unchanged.
 */
esp8266_status_t esp8266_server_get_state(
    const esp8266_handle_t *handle, esp8266_server_phase_t *phase);
#endif
/**
 * @brief Initializes software only.
 *
 * @details Validate all required descriptors and build dependencies before mutation. No
 *     UART/GPIO calls.
 *     On rejection the instance remains unchanged.
 * @param[in,out] handle Fresh typed zero-initialized instance.
 * @param[in] config Configuration copied; pointed-to storage retained.
 * @param[in] port Immutable port retained through deinit.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_init(
    esp8266_handle_t *handle,
    const esp8266_config_t *config,
    const esp8266_port_t *port
);

/**
 * @brief Releases an idle instance.
 *
 * @details Reject while a normal or server parent terminal result, active operation
 *     or unsafe outstanding TX exists.
 *     If old driver TX may remain, query the authorized quiescence callback once. Never
 *     wait, abort, reset, flush RX, or close remote connections implicitly. On success,
 *     invalidate the instance and its IDs; release all borrowed storage without clearing it.
 *     Pending optional events and scheduled (not active) auto recovery are discarded.
 *     On failure the handle and caller storage remain unchanged. The application owns
 *     backend shutdown and must establish a new trusted session before later AT use.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @retval ESP8266_OK Detached; all instance-scoped identifiers invalid.
 * @retval ESP8266_ERROR_INVALID_ARG NULL handle.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Already detached or never initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Invalid binding or lifecycle.
 * @retval ESP8266_ERROR_BUSY Active operation, unread result or pending TX.
 * @retval ESP8266_ERROR_UNSUPPORTED TX uncertain and no authorized quiescence observation.
 * @retval ESP8266_ERROR_PORT Quiescence observation failed or required callback missing.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_deinit(esp8266_handle_t *handle);

/**
 * @brief Starts bounded synchronization and identification.
 *
 * @details Admission only, once per initialized instance. CLEAN_SESSION asserts that the
 *     application has established normal command mode, retired old TX and stale RX, and
 *     excluded outstanding operations/responses and ambiguous binary framing. CONTROLLED_RESET
 *     selects the first physical method; process must establish TX quiescence, retire stale RX
 *     and verify the boot/command-mode boundary before sending any AT. Never send AT+RST into an
 *     untrusted stream. Reject ATTACH_NONE. A reset is not proof of normal command mode.
 *     Require a candidate profile, space for AT+GMR plus CR/LF, and qualified bootstrap stems
 *     (explicit table AT/GMR or enabled standard built-in source; CUSTOM requires explicit).
 *     On acceptance sample clock once; initial deadline is overall_ms for clean attach or
 *     recovery_ms for controlled reset. After reset process arms a separate probe deadline.
 *     All initial-stage work and deadlines are owned by process; no UART/GPIO operation here.
 *     Optional state event and INFO log are published at admission, without waiting for space.
 *     No public transaction ID or mailbox result: lifecycle/fault report attach completion.
 *     Rejection leaves handle and caller storage unchanged and invokes no callbacks.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @retval ESP8266_PENDING Accepted, not synchronized or ready.
 * @retval ESP8266_ERROR_INVALID_ARG NULL handle.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Unbound instance.
 * @retval ESP8266_ERROR_BUSY Active operation or unread result.
 * @retval ESP8266_ERROR_INVALID_STATE Not initial unsynchronized state or assertion spent.
 * @retval ESP8266_ERROR_INVALID_CONFIG Missing trust assertion or invalid explicit bootstrap.
 * @retval ESP8266_ERROR_UNSUPPORTED No candidate profile or qualified bootstrap source.
 * @retval ESP8266_ERROR_BUFFER_OVERFLOW Command scratch cannot hold AT+GMR with CR/LF.
 * @note Serialized owner only; never from an ISR or a driver callback. Subsequent recover
 *     must retire any unused initial assertion before acting; start cannot reassert trust.
 */
esp8266_status_t esp8266_start(esp8266_handle_t *handle);

/**
 * @brief Requests explicit recovery.
 *
 * @details Admission only in READY, FAULT or UNSYNCHRONIZED. Reject active operations and
 *     unread terminal results. Select the first eligible method in the immutable policy.
 *     Software reset requires a previously synchronized READY command boundary, retired TX,
 *     a qualified AT+RST execute rule and exact stem, independent TX retirement,
 *     software-reset epoch preparation and boot qualification callbacks. Physical recovery requires its declared
 *     actuator, TX quiescence, RX retirement and boot qualification capabilities.
 *     Require an available bootstrap and profile.
 *     A held or uncertain actuator after fault requires explicit board restoration before reinit;
 *     recover rejects this state and deinit never drives GPIO.
 *     Acceptance retires initial attach, invalidates session trust and connection-table validity,
 *     preserves session generation, fault, TX uncertainty, buffers and existing result history,
 *     and supersedes scheduled auto recovery. Physical recovery marks the parser LOST.
 *     Software recovery retains parser/profile state solely for revalidation and reset execution.
 *     Process must check pending RX faults and revalidate the boundary before issuing AT+RST.
 *     The overall recovery deadline starts at admission and includes attempts, backoff and probe;
 *     never extend it on retries. Attempt zero means first execution not started;
 *     subsequent attempts are counted when reserved for backoff. No public mailbox
 *     reservation, UART/GPIO operation or replay. State event and optional INFO log at admission.
 *     All old network/firmware observations are non-authoritative until requalified; process must
 *     retire old connection records and advance the non-reused session generation before READY.
 *     Manual recovery remains available without auto recovery. SOFTWARE requires
 *     ESP8266_ENABLE_SOFTWARE_RESET; POWER_CYCLE requires ESP8266_ENABLE_POWER_CYCLE.
 *     init rejects disabled policy entries.
 *     Rejection changes nothing and calls no callback.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @retval ESP8266_PENDING Accepted, not recovered.
 * @retval ESP8266_ERROR_INVALID_ARG NULL handle.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Unbound instance.
 * @retval ESP8266_ERROR_BUSY Active operation or unread result.
 * @retval ESP8266_ERROR_INVALID_STATE Invalid lifecycle or binding.
 * @retval ESP8266_ERROR_ID_EXHAUSTED No next session generation.
 * @retval ESP8266_ERROR_UNSUPPORTED No eligible method, profile or bootstrap.
 * @retval ESP8266_ERROR_INVALID_CONFIG Invalid explicit bootstrap.
 * @retval ESP8266_ERROR_BUFFER_OVERFLOW Insufficient command scratch.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_recover(esp8266_handle_t *handle);

/**
 * @brief Builds command text without transmitting.
 *
 * @details Requires a synchronized READY instance with selected profile and established rule
 *     capabilities. Construction is not execution authorization; submit must validate effects
 *     and command-specific parameter semantics. Parameters must already be profile-encoded,
 *     with no literal ASCII controls or DEL. STANDARD SET requires nonempty parameters;
 *     STANDARD EXECUTE/QUERY/TEST require none. ATE is EXECUTE/SUFFIX with one byte 0 or 1.
 *     CUSTOM syntax is unsupported. No NUL or CR/LF is appended; submit adds CR/LF. The profile
 *     wire limit includes both terminator bytes. No output or written update on any failure.
 *     With CUSTOM_AT disabled, the built-in table omits disabled feature stems.
 *     Explicit instance/profile tables retain their original selection semantics.
 * @pre Destination bytes, written, descriptors, input spans and live driver storage are disjoint;
 *     the selected table contains readable NUL-terminated strings. No overlap checks are made.
 * @param[in] handle Initialized owner instance.
 * @param[in] request Logical ID, form and encoded parameters.
 * @param[in] output Writable destination and length pointers; neither retained.
 *     The length excludes CR/LF and is unchanged on failure.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_build_command(
    const esp8266_handle_t *handle,
    const esp8266_command_request_t *request,
    const esp8266_command_output_t *output
);

#if ESP8266_ENABLE_CUSTOM_AT
/**
 * @brief Admits one custom transaction.
 *
 * @details Copies text, appends CR/LF and reserves terminal slot before returning. Rejects
 *     unknown effects or grammar. This increment admits only qualified read-only AT forms and
 *     fixed-length TCP/TLS CIPSEND in normal mode. With network compiled/enabled,
 *     exact CIPMUX?, CIPRECVMODE?, CIPSTATE? qualify observations; CIPDINFO=0
 *     with parser effect is allowed only after a pristine empty socket census.
 *     All forms require matching profile rules and exact canonical stems. Evidence
 *     commits only after terminal OK; ambiguous URCs or nonempty census invalidate
 *     the table, and no existing socket is adopted. Other raw mutations, UDP sends,
 *     passthrough and custom completion are unsupported. For sends, process must revalidate the captured target
 *     generation, pending UART faults and the command boundary before the first TX. Timeout
 *     overrides are resolved at admission; TX and overall deadlines start at admission.
 *     The earlier deadline expires first.
 *     Borrowed buffers are released at terminal publication; response remains caller-owned.
 * @pre All input spans, output ID, descriptors and live storage are disjoint, except that
 *     command text may start at the command workspace address. Partial overlap is forbidden.
 *     Rejection preserves caller storage and handle, except optional busy-rejection statistics.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] command Descriptor; pointed-to payload/response retained per policy.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, ERROR_BUSY if active or unread result, or another error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_submit(
    esp8266_handle_t *handle,
    const esp8266_command_t *command,
    esp8266_transaction_id_t *transaction_id
);

#endif
/**
 * @brief Requests cancellation.
 *
 * @details Before any possible wire exposure, publishes CANCELED/NOT_EXECUTED immediately,
 *     releases borrowed descriptors and retains the result until take_result. Otherwise sets
 *     cancel_requested without changing the phase, counters or deadlines. Process must resolve
 *     cancellation before further transaction TX/provider calls; no rollback is implied.
 *     Repeating a deferred request for the same active ID is idempotent. Cancellation of an
 *     already published result is rejected. An unobserved deadline does not defeat pre-wire
 *     cancellation. A result already published by process always wins.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] transaction_id Nonzero accepted request ID in this instance.
 * @retval ESP8266_PENDING Accepted, including immediate publication or repeated request.
 * @retval ESP8266_ERROR_INVALID_ARG NULL handle or zero ID.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Unbound instance.
 * @retval ESP8266_ERROR_INVALID_STATE Invalid binding, phase or mailbox ownership.
 * @retval ESP8266_ERROR_NO_DATA No matching active transaction.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_cancel(esp8266_handle_t *handle, esp8266_transaction_id_t transaction_id);

/**
 * @brief Consumes one retained terminal result.
 *
 * @details Copies the retained result exactly once, clears the mailbox, and returns the
 *     transaction context to IDLE. Does not change lifecycle, synchronization, TX quiescence,
 *     fault, session, event queue, or response bytes. No callbacks are invoked.
 * @param[in,out] handle Initialized owner instance, including unsynchronized or faulted instances.
 * @param[out] result Terminal result, unchanged on any rejected call.
 * @retval ESP8266_OK Result consumed; the operation status is in result->status.
 * @retval ESP8266_ERROR_NO_DATA Mailbox empty or reserved; no terminal result available.
 * @retval ESP8266_ERROR_INVALID_ARG NULL argument or direct mailbox output alias.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port binding, invalid mailbox state,
 *     or pending mailbox without terminal transaction phase.
 * @pre Output storage is writable, correctly aligned and disjoint from all live driver storage.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_take_result(
    esp8266_handle_t *handle,
    esp8266_transaction_result_t *result
);

#if ESP8266_ENABLE_EVENT_QUEUE
/**
 * @brief Consumes one optional notification.
 *
 * @details Copies the oldest retained record and advances the read index. Does not erase
 *     storage, clear event loss, change the write index, or consume a terminal result.
 *     Old-session records are retained notifications, not proof of current state.
 *     No callbacks are invoked. Queue loss is separately observable in snapshot.
 * @param[in,out] handle Initialized owner instance, including unsynchronized or faulted instances.
 * @param[out] event Next event; unchanged on any rejected call.
 * @retval ESP8266_OK One record consumed.
 * @retval ESP8266_ERROR_NO_DATA Enabled queue is empty.
 * @retval ESP8266_ERROR_UNSUPPORTED Queue not enabled for this instance.
 * @retval ESP8266_ERROR_INVALID_ARG NULL argument or direct alias of the next queue record.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port binding or inconsistent queue geometry/storage.
 * @pre Output storage is writable, correctly aligned and disjoint from all live driver storage.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_take_event(esp8266_handle_t *handle, esp8266_event_t *event);

#endif
/**
 * @brief Copies processed state.
 *
 * @details No I/O or state mutation. Timestamp is last_process_ms, not the current time.
 *     Active deadlines use modular half-range ordering. Terminal progress uses retained
 *     result ID and payload bytes; command offset and start time are no longer available.
 *     Firmware masks and observed modes are retained observations, not live verification.
 *     Network configuration validity covers observed modes only, not IP or DHCP settings.
 *     Tracked count includes allocated identities in the current session, even closed;
 *     open count is zero unless the connection table is trusted. Disabled domains remain
 *     unknown. Connection count extraction scans caller-owned records once when enabled.
 *     On error, output is unchanged. Output must be writable and disjoint from all
 *     driver-owned and bound storage. No general pointer/overlap validation is attempted.
 * @param[in] handle Initialized owner instance.
 * @param[out] snapshot Destination record.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_get_snapshot(const esp8266_handle_t *handle, esp8266_snapshot_t *snapshot);

/**
 * @brief Copies retained root fault without consuming it.
 *
 * @details No I/O or state mutation. A successful read does not imply a fault exists.
 *     Check valid before interpreting the record, latched for active fault status, and
 *     firmware_error_valid before interpreting the firmware error code. Historical session,
 *     timestamp, origin and phase are preserved. Repeated reads do not acknowledge a fault.
 * @param[in] handle Initialized owner instance, including unsynchronized or fault state.
 * @param[out] fault Writable destination disjoint from the handle and bound storage.
 * @retval ESP8266_OK Record copied, including an invalid (no fault) record.
 * @retval ESP8266_ERROR_INVALID_ARG NULL argument or direct alias of the retained record.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port binding.
 * @note Output is unchanged on rejection.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_get_fault(const esp8266_handle_t *handle, esp8266_fault_info_t *fault);

/**
 * @brief Copies the retained observed firmware identity without refreshing it.
 *
 * @details No I/O or state mutation. OK does not imply identification is complete.
 *     Family and each version validity flag are independent. Numeric fields are meaningful
 *     only when their corresponding validity flag is true. Retained identity may be historical
 *     during loss of synchronization or recovery; it does not prove current firmware support.
 * @param[in] handle Initialized owner instance, including unsynchronized or fault state.
 * @param[out] info Writable destination disjoint from the handle and bound storage.
 * @retval ESP8266_OK Record copied, including an unknown identity.
 * @retval ESP8266_ERROR_INVALID_ARG NULL argument or direct alias of the retained record.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port binding.
 * @note Output is unchanged on rejection.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_get_firmware_info(
    const esp8266_handle_t *handle,
    esp8266_firmware_info_t *info
);

#if ESP8266_ENABLE_STATISTICS
/**
 * @brief Copies optional cumulative statistics without consuming or refreshing them.
 *
 * @details Requires the instance statistics feature and configured caller-owned storage.
 *     No I/O, callbacks or state mutation. All counters and the saturation flag are copied
 *     as retained, including in FAULT. The getter does not repair or reset counters.
 * @param[in] handle Initialized owner instance.
 * @param[out] statistics Writable destination disjoint from handle and bound storage.
 * @retval ESP8266_OK Record copied.
 * @retval ESP8266_ERROR_INVALID_ARG NULL argument or direct source alias.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port or enabled statistics storage.
 * @retval ESP8266_ERROR_UNSUPPORTED Statistics disabled for this instance.
 * @note Output is unchanged on rejection.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_get_statistics(
    const esp8266_handle_t *handle,
    esp8266_statistics_t *statistics
);

/**
 * @brief Clears all optional statistics, including maxima and saturation.
 *
 * @details No I/O. Does not clear fault, session, loss flags or transaction state.
 *     Allowed during an active transaction; counters after reset may include
 *     completions of operations admitted before reset. Not an accounting epoch.
 * @param[in,out] handle Initialized owner instance.
 * @retval ESP8266_OK Statistics reset.
 * @retval ESP8266_ERROR_INVALID_ARG NULL handle.
 * @retval ESP8266_ERROR_NOT_INITIALIZED Instance not initialized.
 * @retval ESP8266_ERROR_UNSUPPORTED Statistics disabled for this instance.
 * @retval ESP8266_ERROR_INVALID_STATE Missing port or statistics storage.
 * @note Rejection preserves state and statistics.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_reset_statistics(esp8266_handle_t *handle);

#endif
#if ESP8266_ENABLE_WIFI
/** @brief Establish volatile AT configuration (SYSSTORE=0) for this session.
 * @details Explicit operation; never restores SYSSTORE=1 or writes credentials.
 *     Required before typed persistent-capable Wi-Fi set commands. Consuming OK
 *     establishes the policy; recovery or uncertain execution revokes it.
 */
esp8266_status_t esp8266_wifi_prepare_volatile(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/**
 * @brief Requests Wi-Fi mode change.
 *
 * @details Requires acknowledged SYSSTORE=0, matching profile and instance role.
 *     Station-capable modes disable automatic association on mode change.
 *     No implicit disposal of socket identities; a mode mutation invalidates the
 *     socket table. Association state remains unknown until wire observation.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] mode Requested mode.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_set_mode(
    esp8266_handle_t *handle,
    esp8266_wifi_mode_t mode,
    esp8266_transaction_id_t *transaction_id
);

#endif
#if ESP8266_ENABLE_WIFI_STA
/**
 * @brief Requests station association.
 *
 * @details No automatic persistent writes; profile validates and escapes credentials.
 *     Reject any credential that cannot be represented losslessly in the selected grammar.
 *     Requires volatile policy and known station-capable mode; SSID 1..32 bytes,
 *     password 0..64 printable ASCII bytes. CONNECTED, GOT IP and OK required.
 *     Driver-owned command staging is erased on terminal publication. Caller
 *     owns erasure of original credentials and port/firmware copies.
 *     Configure command/overall deadlines for the firmware's association timeout.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] config Join inputs copied into command staging.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_join(
    esp8266_handle_t *handle,
    const esp8266_station_config_t *config,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Requests station disconnection.
 *
 * @details Does not stop SoftAP implicitly. Requires volatile policy and known
 *     station-capable mode. Join/leave reject previously used socket slots and
 *     invalidate the socket census after execution.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_leave(
    esp8266_handle_t *handle,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Requests station IPv4 configuration.
 *
 * @details Requires acknowledged SYSSTORE=0 and known station-capable mode.
 *     DHCP uses station-only CWDHCP; static uses one CIPSTA (disables DHCP).
 *     DHCP ignores static_ip. Static requires a contiguous /1..30 netmask,
 *     distinct on-link unicast address and gateway, neither network nor broadcast.
 *     No implicit persistence. OK confirms policy, not address availability.
 *     Executed commands invalidate the socket census and association evidence.
 *     Previously used socket slots reject admission.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] config Requested IP policy.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_configure_ipv4(
    esp8266_handle_t *handle,
    const esp8266_station_ipv4_config_t *config,
    esp8266_transaction_id_t *transaction_id
);

/** @brief Query station IPv4 using CIPSTA?.
 * @details Requires qualified station mode and the existing Wi-Fi admission guards.
 *     Returns a historical observation in terminal interface_ipv4 when valid;
 *     no IPv6, lease/reachability inference or implicit policy change.
 */
esp8266_status_t esp8266_wifi_qualify_sta_ipv4(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/** @brief Query station MAC; terminal interface_mac_valid qualifies the result. */
esp8266_status_t esp8266_wifi_query_sta_mac(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/** @brief Set volatile station hostname (1..32 ASCII letters/digits/hyphens).
 * @details No leading/trailing hyphen; no automatic reconnect or DHCP renewal.
 *     Requires current station-capable mode and existing Wi-Fi admission guards.
 */
esp8266_status_t esp8266_wifi_set_hostname(
    esp8266_handle_t *handle, const esp8266_const_buffer_t *name,
    esp8266_transaction_id_t *transaction_id);

/** @brief Query hostname; inspect hostname_valid and hostname in terminal result. */
esp8266_status_t esp8266_wifi_query_hostname(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

#if ESP8266_ENABLE_DNS
/** @brief Configure IPv4 DNS policy for the device resolver.
 * @details Manual requires 1..3 distinct unicast IPv4 addresses; auto requires
 *     zero addresses. Requires STA and DNS features, profile attestation and
 *     SYSSTORE=0. Omitted manual slots are firmware-defined. No implicit DHCP
 *     renewal; OK does not prove DNS reachability or future server selection.
 */
esp8266_status_t esp8266_wifi_configure_dns(
    esp8266_handle_t *handle, const esp8266_dns_config_t *config,
    esp8266_transaction_id_t *transaction_id);

/** @brief Query IPv4 DNS policy; inspect dns_valid and dns in terminal result.
 * @details Auto policy can report addresses; IPv6 or malformed response faults.
 */
esp8266_status_t esp8266_wifi_query_dns(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);
#endif
#endif
#if ESP8266_ENABLE_WIFI_AP
/**
 * @brief Requests SoftAP configuration.
 *
 * @details Requires acknowledged SYSSTORE=0, AP-capable mode, exact profile
 *     rule and unused socket slots. SSID 1..32 bytes; channel 1..11
 *     (caller must obey local regulatory domain); stations 1..10.
 *     OPEN requires empty password; WPA/WPA2/mixed requires 8..63 printable
 *     ASCII bytes or 64 hexadecimal digits. Never downgrades authentication.
 *     Command staging is erased on terminal publication. OK acknowledges
 *     AP configuration, not client association, reachability or DHCP.
 *     Executed commands invalidate the socket census.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] config AP inputs copied before acceptance.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_configure_ap(
    esp8266_handle_t *handle,
    const esp8266_softap_config_t *config,
    esp8266_transaction_id_t *transaction_id
);

/** @brief Enable or disable only SoftAP DHCP; leaves STA DHCP untouched.
 * @details Requires volatile policy and AP-capable mode. Enabling may use
 *     the firmware's existing/default lease range. Requalify AP IPv4 afterward.
 */
esp8266_status_t esp8266_wifi_set_dhcp_server_enabled(
    esp8266_handle_t *handle, bool enabled, esp8266_transaction_id_t *transaction_id);

#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
/** @brief Read DHCP enable mask via CWDHCP? and terminal OK.
 * @details Requires SoftAP mode, volatile policy and an authorized QUERY rule.
 *     No firmware configuration change. Read terminal dhcp_state when valid.
 *     A changed or previously unknown AP bit invalidates cached subnet/pool evidence.
 *     A successful query does not prove a client lease or network reachability.
 */
esp8266_status_t esp8266_wifi_query_dhcp_server(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/** @brief Read the active SoftAP DHCP pool via CWDHCPS?.
 * @details Requires acknowledged/queried enabled DHCP and qualified AP IPv4.
 *     Exact pool evidence and terminal OK are required. No settings are changed.
 *     Read dhcp_pool only when dhcp_pool_valid is true in the owned result.
 */
esp8266_status_t esp8266_wifi_query_dhcp_pool(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/** @brief List DHCP-visible SoftAP stations via CWLIF.
 * @details Requires enabled AP DHCP, volatile policy, pristine socket ownership
 *     and an authorized EXECUTE rule. Static-IP stations are not reported.
 *     Retains a contiguous prefix of complete validated CRLF rows; drains and
 *     validates remaining rows after truncation. An empty successful result
 *     does not prove that no stations are associated. Caller owns disjoint
 *     storage until terminal result consumption. Decode only on successful
 *     result, using response_length and response_truncated.
 */
esp8266_status_t esp8266_wifi_list_dhcp_stations(
    esp8266_handle_t *handle, esp8266_buffer_t *response,
    esp8266_transaction_id_t *transaction_id);

/** @brief Decode one retained CWLIF row without instance or UART access.
 * @details Advance offset and write station only on OK; start offset at zero.
 *     NO_DATA at end, PROTOCOL for malformed rows, INVALID_ARG for invalid
 *     descriptors. Inputs and outputs must not overlap.
 */
esp8266_status_t esp8266_wifi_station_next(
    const esp8266_const_buffer_t *response, size_t *offset,
    esp8266_dhcp_station_t *station);

#endif

/** @brief Qualify actual SoftAP subnet via CIPAP? and terminal OK.
 * @details Supports IPv4-only response grammar; no default address assumption.
 *     Returns qualified terminal interface_ipv4 as well as internal subnet evidence.
 */
esp8266_status_t esp8266_wifi_qualify_ap_ipv4(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/** @brief Query SoftAP MAC; terminal interface_mac_valid qualifies the result. */
esp8266_status_t esp8266_wifi_query_ap_mac(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/**
 * @brief Requests DHCP server configuration.
 *
 * @details enabled=false disables service with CWDHCP=0,2; other fields ignored.
 *     enabled=true requires previously enabled service and qualified IPv4 subnet.
 *     Lease time in seconds must be a whole minute in 60..172800. Both endpoints
 *     must be ordered usable on-link hosts; AP/gateway cannot be leased.
 *     CWDHCPS sets the custom pool only. No implicit enable, retry or persistence.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] config Lease policy.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_configure_dhcp_server(
    esp8266_handle_t *handle,
    const esp8266_dhcp_server_config_t *config,
    esp8266_transaction_id_t *transaction_id
);

#endif
#if ESP8266_ENABLE_WIFI_SCAN
/** @brief Establish five-field scan grammar and reset scan filters.
 * @details Requires volatile policy, station-capable mode, scan and STA features,
 *     profile attestation and pristine socket slots. ACK required before scan.
 */
esp8266_status_t esp8266_wifi_prepare_scan(
    esp8266_handle_t *handle, esp8266_transaction_id_t *transaction_id);

/**
 * @brief Requests a Wi-Fi scan.
 *
 * @details Requires successful prepare_scan in the current mode/session.
 *     Retains a contiguous prefix of complete validated CRLF rows. Continues
 *     validating after storage exhaustion; OK with response_truncated reports
 *     incomplete storage, not a protocol fault. Use response_length, not capacity,
 *     with scan_next after a successful terminal result. Caller owns storage and
 *     must keep it disjoint from all other live driver storage.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in,out] response Caller-owned bounded scan response storage.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_wifi_scan(
    esp8266_handle_t *handle,
    esp8266_buffer_t *response,
    esp8266_transaction_id_t *transaction_id
);

/** @brief Decode one complete retained CRLF row; no UART or instance access.
 * @details Start offset at zero. Advance offset and write entry only on OK.
 *     Returns NO_DATA at end, PROTOCOL for malformed rows, INVALID_ARG for
 *     invalid descriptors. Inputs and outputs must not overlap.
 */
esp8266_status_t esp8266_wifi_scan_next(
    const esp8266_const_buffer_t *response, size_t *offset, esp8266_scan_entry_t *entry);

#endif
#if ESP8266_ENABLE_TCP_CLIENT || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
/**
 * @brief Requests a network socket.
 *
 * @details Successful socket identity is returned in the terminal result, even without the
 *     event queue. ESP-04B2 supports TCP client, DNS/IPv4 text, default local port,
 *     active RX with prebound linear/ring storage, known mux and CIPDINFO=0, and a
 *     qualified empty table. Requires matching profile
 *     rules. CONNECT then OK required; data before terminal qualification fails closed.
 *     Closed slots may be reused only after all buffered bytes are drained; generation
 *     increments without wrap. TCP passive opening is supported with qualified pull
 *     capability and storage. UDP requires an explicitly qualified datagram profile,
 *     active RX, prebound DATAGRAM storage and fixed peer (mode 0). TLS remains unsupported.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] request Connection request.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_connect(
    esp8266_handle_t *handle,
    const esp8266_connect_request_t *request,
    esp8266_transaction_id_t *transaction_id
);

#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS
/**
 * @brief Requests socket close.
 *
 * @details Reject stale identities; closed data disposition must be explicit.
 *     TCP/UDP close requires matching CLOSED then OK. Host-buffered data remains readable.
 *     Socket lifecycle operations do not infer remote IP/local port from the request.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] connection Current identity from the same instance and initialization.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_disconnect(
    esp8266_handle_t *handle,
    const esp8266_connection_handle_t *connection,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Copies the current identity at a host connection-table slot.
 * @param[in] handle Initialized owner instance.
 * @param[in] slot Host table index, not firmware link ID.
 * @param[out] connection Valid current identity, unchanged if slot is unused.
 * @return ESP8266_OK, ERROR_NO_DATA, or an applicable error.
 * @note No UART I/O; works without an event queue. Serialized owner only.
 */
esp8266_status_t esp8266_get_connection_at(
    const esp8266_handle_t *handle,
    size_t slot,
    esp8266_connection_handle_t *connection
);

/**
 * @brief Copies connection record.
 *
 * @details No UART I/O; reject stale identities.
 * @param[in] handle Initialized owner instance.
 * @param[in] connection Current identity from the same instance and initialization.
 * @param[out] record Destination record; contained storage pointers remain borrowed.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_get_connection(
    const esp8266_handle_t *handle,
    const esp8266_connection_handle_t *connection,
    esp8266_connection_t *record
);

/**
 * @brief Binds receive storage.
 *
 * @details Only while link and parser permit replacement; no silent discard.
 *     Requires idle transaction, retired TX, clean parser boundary and zero retained
 *     host/firmware bytes. Storage must remain disjoint from all other live buffers.
 *     Shared server RX cannot be rebound through this API (UNSUPPORTED).
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] connection Current identity from the same instance and initialization.
 * @param[in] config Receive storage and delivery policy.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_configure_rx(
    esp8266_handle_t *handle,
    const esp8266_connection_handle_t *connection,
    const esp8266_rx_config_t *config
);

/** @brief One typed network qualification transaction. */
typedef enum {
    ESP8266_NETWORK_PROBE_MUX = 0,
    ESP8266_NETWORK_PROBE_RX_MODE,
    ESP8266_NETWORK_PROBE_EMPTY_TABLE,
    ESP8266_NETWORK_PROBE_DINFO_OFF,
    ESP8266_NETWORK_PROBE_DINFO_ON
} esp8266_network_probe_t;

/** @brief Probe one network setting or establish an empty table/CIPDINFO mode.
 * @details DINFO_ON requires UDP, active RX and a pristine empty table.
 * @details Requires matching profile rule; no raw CUSTOM_AT feature required.
 *     Consume each terminal result and retire TX before the next request.
 */
esp8266_status_t esp8266_qualify_network(
    esp8266_handle_t *handle, esp8266_network_probe_t probe,
    esp8266_transaction_id_t *transaction_id);

/**
 * @brief Requests receive grammar change.
 *
 * @details Only at a profile-proven boundary and pristine empty socket table.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] mode Requested firmware receive mode.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_set_receive_mode(
    esp8266_handle_t *handle,
    esp8266_rx_mode_t mode,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Requests multiplexing change.
 *
 * @details Requires a pristine qualified empty socket table and clean boundary.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] mode Requested multiplexing mode.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_set_connection_mode(
    esp8266_handle_t *handle,
    esp8266_connection_mode_t mode,
    esp8266_transaction_id_t *transaction_id
);

#endif
#if ESP8266_ENABLE_TCP || ESP8266_ENABLE_TLS
/**
 * @brief Requests stream transmission.
 *
 * @details SEND OK is not remote delivery; no ambiguous replay.
 *     BUSY may indicate a temporary RX boundary, pending operation/result or
 *     supported TX retirement. Continue process and retry only unadmitted requests.
 *     Lost framing, invalid session and stale connection are not made retryable.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] request Target identity, payload and ownership policy.
 *     The request and its connection pointer are not retained; payload and
 *     provider lifetimes still follow the selected TX mode.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_send(
    esp8266_handle_t *handle,
    const esp8266_send_request_t *request,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Consumes buffered stream bytes.
 *
 * @details Reject invalidated streams; no hidden UART I/O. Linear and ring storage
 *     supported when compiled and enabled. A clean closed stream may be drained.
 *     Linear storage reuses its prefix only when fully drained; ring reuses consumed
 *     space immediately. Destination and output count must not alias driver storage.
 *     On failure the output count and destination are unchanged.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] request Current identity and writable destination descriptor.
 *     The request and its pointers are used only during this call.
 * @param[out] received Consumed byte count, unchanged on failure.
 * @return ESP8266_OK, ERROR_NO_DATA, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_read(
    esp8266_handle_t *handle,
    const esp8266_read_request_t *request,
    size_t *received
);

#endif
#if ESP8266_ENABLE_TCP && ESP8266_ENABLE_PASSIVE_RX && (ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER)
/** @brief Admit one bounded TCP passive pull into prebound host RX storage.
 * @details Clamp to available storage, last pending count and profile limit.
 *     No UART I/O at admission. New bytes become readable only after terminal OK.
 *     Reading the target returns BUSY while the pull is reserved. A zero or short
 *     response is allowed; pending counts are observations, not exact live totals.
 *     Serialized owner only; consume terminal result before the next operation.
 */
esp8266_status_t esp8266_pull_rx(
    esp8266_handle_t *handle,
    const esp8266_pull_request_t *request,
    esp8266_transaction_id_t *transaction_id
);
#endif
#if ESP8266_ENABLE_UDP
/**
 * @brief Requests one UDP datagram.
 *
 * @details Fixed peer only: remote_valid must be false. Requires the exact profile
 *     to attest UDP datagram semantics, current active RX and an open UDP identity.
 *     Nonzero payload within the profile limit; one CIPSEND, no segmentation or replay.
 *     SEND OK confirms firmware acceptance, not delivery to the peer.
 *     BUSY may indicate a temporary RX boundary, pending operation/result or
 *     supported TX retirement. Continue process; retry only unadmitted requests.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] request UDP target identity (send.connection), payload and destination.
 *     The request and its connection pointer are not retained; payload and
 *     provider lifetimes still follow the selected TX mode.
 * @param[out] transaction_id Accepted ID; unchanged on rejection.
 * @return ESP8266_PENDING on admission, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_send_datagram(
    esp8266_handle_t *handle,
    const esp8266_datagram_send_t *request,
    esp8266_transaction_id_t *transaction_id
);

/**
 * @brief Consumes one complete datagram.
 *
 * @details On short buffer report required length in info.length and do not consume.
 *     Active RX requires explicitly qualified UDP datagram boundaries, and a prebound
 *     DATAGRAM arena. A zero-length packet can be consumed with an empty destination.
 *     A pending frame blocks reads of its target; remote IPv4 metadata is optional.
 *     Destination must be disjoint from bound storage. No UART I/O.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] connection Current identity from the same instance and initialization.
 * @param[in,out] datagram Destination and metadata.
 * @return ESP8266_OK on completion, or an applicable error status.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_receive_datagram(
    esp8266_handle_t *handle,
    const esp8266_connection_handle_t *connection,
    esp8266_datagram_read_t *datagram
);

#endif
/* TCP server lifecycle APIs are reserved until inbound link ownership,
 * admission, receive routing and shutdown have a complete implementation.
 * See docs/COMMAND_COVERAGE.md. Do not expose unresolved declarations.
 */
/**
 * @brief Reports immediate service needs.
 *
 * @details Reports retained RX, queued TX/cancellation, due deadlines and authorized RX hint.
 *     Active probe/recovery conservatively require service. READY with outstanding TX
 *     retirement and a declared idle-query callback requires service even without RX.
 *     Unread results/events alone do not require process. May sample clock once and call the
 *     non-consuming RX hint once; never reads RX or writes TX. A false result does not permit
 *     indefinite sleep. Periodic service and race-safe wake scheduling remain required.
 *     A true result is not proof of progress (backend may be busy).
 * @param[in] handle Initialized owner instance.
 * @return True when immediate work is known; false otherwise or invalid.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
bool esp8266_has_pending(const esp8266_handle_t *handle);

/**
 * @brief Returns nearest active deadline.
 *
 * @details Orders armed deadlines relative to one clock sample, oldest overdue first,
 *     then earliest future. Each deadline must be strictly within half-range of now.
 *     Includes initial attach, recovery, parser, reserved transaction and optional retry.
 *     No clock call if no deadline exists. No RX/TX or state mutation. Zero is valid.
 *     Output must be disjoint from handle and bound storage. False pending or absent
 *     deadline does not permit indefinite sleep; periodic service remains necessary.
 * @param[in] handle Initialized owner instance.
 * @param[out] deadline_ms Nearest absolute deadline, unchanged if absent.
 * @return ESP8266_OK, ERROR_NO_DATA, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_next_deadline(const esp8266_handle_t *handle, esp8266_time_t *deadline_ms);

/**
 * @brief Advances bounded cooperative processing.
 *
 * @details Services admitted clean attach, physical recovery and READY, at most
 *     one executor step per pass, including mandatory fault containment. RX copy and
 *     framing each independently bounded by max_rx_bytes; work.rx_bytes counts copied
 *     bytes. Zero byte budgets still service deadlines and eligible status observations.
 *     Optional state events beyond max_events are dropped with loss accounting.
 *     T08C6B services READY text responses, qualified URCs, command/prompt/payload
 *     TX and terminal publication; at most one token per step. Qualified TCP/TLS active
 *     RX and passive notifications are routed; unknown grammar, UDP, remote endpoint
 *     headers and application sinks fail closed; owned TCP passive pull is supported. Any stream overflow
 *     invalidates the link and session in this increment, irrespective of requested
 *     overflow policy. Canonical command echo during partial or complete TX is
 *     supported. After a drained, dispatched token, an exposed command or a
 *     prompt-owned payload may make one bounded TX offer. Retained RX still
 *     defers TX; sustained backlog can starve admission or execution.
 *     Optional disable_command_echo sends ATE0 after exact ESP-AT 2.3 identity
 *     qualification and requires OK before READY, including recovery.
 *     Information lines of a waiting
 *     standard command are stored as exact bytes plus CR/LF when a response buffer
 *     is supplied; overflow is fatal. Idle TX retirement requires independent port
 *     evidence; UART-only ports without this capability retain uncertainty and cannot
 *     admit another public command under the existing admission contract.
 *     Software reset uses a fresh backend epoch, bounded AT+RST TX and retirement,
 *     then boot/AT/GMR qualification and optional ATE0. Before full reset TX,
 *     only the matching accepted echo prefix is consumed; other RX fails closed.
 *     The armed backend owns the unread echo suffix and reset/boot traffic after
 *     full acceptance. No automatic reset retry or RX flush.
 *     Before physical recovery, observe old TX idle; on BUSY, a declared abort
 *     capability permits a request on a later pass. Accepted abort is never repeated
 *     within the admission and cannot prove idle. BUSY abort is followed by a fresh
 *     idle query before another request. Explicit recovery retries recoverable stream
 *     failures or phase timeout only after a started attempt, with safe actuator and
 *     remaining attempt/time budget. Retry uses physical methods in cyclic configured
 *     order (skipping software), with nonblocking backoff and unchanged overall deadline.
 *     Initial attach remains single-attempt. When enabled in build and instance,
 *     automatic recovery schedules one physical admission per lost established
 *     session, using backoff_ms before admission and the existing bounded retries.
 *     Wait for terminal result consumption before arming the timer; no I/O while
 *     waiting. Final recovery failure never re-arms automatic recovery.
 *     Invalid arguments/lifecycle leave work unchanged. Backend clock/callbacks and
 *     configured profile/line/connection bounds must satisfy the service contract.
 * @param[in,out] handle Initialized owner instance unless specified.
 * @param[in] budget Maximum bounded work; transitions positive.
 * @param[out] work Actual performed work.
 * @return ESP8266_OK for completed pass, PENDING for outstanding work, or an error.
 * @note Serialized owner only; never from an ISR or a driver callback.
 */
esp8266_status_t esp8266_process(
    esp8266_handle_t *handle,
    const esp8266_budget_t *budget,
    esp8266_work_t *work
);

#endif /* ESP8266_H */
