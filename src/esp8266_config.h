/**
 * @file esp8266_config.h
 * @brief Compile-time feature configuration for the portable ESP8266 AT driver.
 *
 * @details Design-review draft for the approved esp8266.h. Switches select the intended
 *     final build composition; they do not certify that a feature is implemented or supported
 *     by connected firmware. This file is not compatible with the earlier ESP-01 core.
 *     Edit defaults or supply numeric 0/1 compiler definitions. Parent-dependent defaults
 *     follow the selected parent unless explicitly overridden. No allocation sizes are imposed.
 * @warning Use the same switch values and ABI options in every translation unit, including
 *     application code and any precompiled library. Rebuild everything after changing a switch.
 * @see esp8266.h, esp8266_port.h
 */
#ifndef ESP8266_CONFIG_H
#define ESP8266_CONFIG_H

#include <stdint.h>

/* Wi-Fi management */
/** @brief Wi-Fi management support. */
#ifndef ESP8266_ENABLE_WIFI
#define ESP8266_ENABLE_WIFI 1
#endif

/** @brief Station operations. */
#ifndef ESP8266_ENABLE_WIFI_STA
#define ESP8266_ENABLE_WIFI_STA ESP8266_ENABLE_WIFI
#endif

/** @brief SoftAP operations. */
#ifndef ESP8266_ENABLE_WIFI_AP
#define ESP8266_ENABLE_WIFI_AP 0
#endif

/** @brief Optional typed SoftAP DHCP readback and station diagnostics. */
#ifndef ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS
#define ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS ESP8266_ENABLE_WIFI_AP
#endif

/** @brief Network scanning. */
#ifndef ESP8266_ENABLE_WIFI_SCAN
#define ESP8266_ENABLE_WIFI_SCAN 0
#endif

/* Network transports */
/** @brief TCP stream operations. */
#ifndef ESP8266_ENABLE_TCP
#define ESP8266_ENABLE_TCP 1
#endif

/** @brief Outbound typed TCP client operations. */
#ifndef ESP8266_ENABLE_TCP_CLIENT
#define ESP8266_ENABLE_TCP_CLIENT ESP8266_ENABLE_TCP
#endif

/** @brief Optional exclusive normal-mode TCP server; qualified ESP-AT 2.3 only. */
#ifndef ESP8266_ENABLE_TCP_SERVER
#define ESP8266_ENABLE_TCP_SERVER 0
#endif

/** @brief UDP operations; datagram semantics require profile evidence. */
#ifndef ESP8266_ENABLE_UDP
#define ESP8266_ENABLE_UDP 0
#endif

/** @brief TLS transport; requires qualified firmware and security policy. */
#ifndef ESP8266_ENABLE_TLS
#define ESP8266_ENABLE_TLS 0
#endif

/** @brief Derived network subsystem switch; do not override. */
#ifdef ESP8266_ENABLE_NETWORK
#error "ESP8266_ENABLE_NETWORK is derived; select TCP, UDP or TLS instead."
#endif
#define ESP8266_ENABLE_NETWORK \
    (ESP8266_ENABLE_TCP || ESP8266_ENABLE_UDP || ESP8266_ENABLE_TLS)

/** @brief Optional single-buffer RX policy for an exclusive TCP server. */
#ifndef ESP8266_ENABLE_SERVER_SHARED_RX
#define ESP8266_ENABLE_SERVER_SHARED_RX 0
#endif

/* Network services */
/** @brief IPv6-specific operations. */
#ifndef ESP8266_ENABLE_IPV6
#define ESP8266_ENABLE_IPV6 0
#endif

/** @brief DNS operations. */
#ifndef ESP8266_ENABLE_DNS
#define ESP8266_ENABLE_DNS 0
#endif

/** @brief Ping operations. */
#ifndef ESP8266_ENABLE_PING
#define ESP8266_ENABLE_PING 0
#endif

/** @brief SNTP operations. */
#ifndef ESP8266_ENABLE_SNTP
#define ESP8266_ENABLE_SNTP 0
#endif

/* Payload management */
/** @brief Passive network receive. */
#ifndef ESP8266_ENABLE_PASSIVE_RX
#define ESP8266_ENABLE_PASSIVE_RX ESP8266_ENABLE_NETWORK
#endif

/** @brief Linear network receive storage. */
#ifndef ESP8266_ENABLE_RX_LINEAR_BUFFER
#define ESP8266_ENABLE_RX_LINEAR_BUFFER ESP8266_ENABLE_NETWORK
#endif

/** @brief Circular network receive storage. */
#ifndef ESP8266_ENABLE_RX_RING_BUFFER
#define ESP8266_ENABLE_RX_RING_BUFFER 0
#endif

/** @brief Application network receive callback. */
#ifndef ESP8266_ENABLE_RX_CALLBACK
#define ESP8266_ENABLE_RX_CALLBACK 0
#endif

/** @brief Copy payload to application-provided workspace. */
#ifndef ESP8266_ENABLE_TX_COPY
#define ESP8266_ENABLE_TX_COPY 0
#endif

/** @brief Incremental application payload provider. */
#ifndef ESP8266_ENABLE_TX_STREAM
#define ESP8266_ENABLE_TX_STREAM 0
#endif

/* Commands and firmware profiles */
/** @brief Application-submitted AT transactions. */
#ifndef ESP8266_ENABLE_CUSTOM_AT
#define ESP8266_ENABLE_CUSTOM_AT 1
#endif

/** @brief Built-in command string table; typed-only builds omit disabled feature stems. */
#ifndef ESP8266_ENABLE_DEFAULT_COMMAND_TABLE
#define ESP8266_ENABLE_DEFAULT_COMMAND_TABLE 1
#endif

/** @brief ESP-AT 2.3 profile resource. */
#ifndef ESP8266_ENABLE_PROFILE_ESP_AT_2_3
#define ESP8266_ENABLE_PROFILE_ESP_AT_2_3 1
#endif

/** @brief ESP-AT 2.2 profile resource. */
#ifndef ESP8266_ENABLE_PROFILE_ESP_AT_2_2
#define ESP8266_ENABLE_PROFILE_ESP_AT_2_2 0
#endif

/** @brief Legacy NONOS-AT profile resource. */
#ifndef ESP8266_ENABLE_PROFILE_NONOS_AT
#define ESP8266_ENABLE_PROFILE_NONOS_AT 0
#endif

/** @brief Application-defined firmware profile support. */
#ifndef ESP8266_ENABLE_CUSTOM_PROFILE
#define ESP8266_ENABLE_CUSTOM_PROFILE 0
#endif

/** @brief Optional sparse per-form profile rule representation. */
#ifndef ESP8266_ENABLE_COMPACT_PROFILE_RULES
#define ESP8266_ENABLE_COMPACT_PROFILE_RULES 0
#endif

/* Diagnostics and notifications */
/** @brief Optional caller-owned diagnostic counters. */
#ifndef ESP8266_ENABLE_STATISTICS
#define ESP8266_ENABLE_STATISTICS 0
#endif

/** @brief Structured diagnostic callback. */
#ifndef ESP8266_ENABLE_LOGGING
#define ESP8266_ENABLE_LOGGING 0
#endif

/** @brief Optional caller-owned asynchronous event queue. */
#ifndef ESP8266_ENABLE_EVENT_QUEUE
#define ESP8266_ENABLE_EVENT_QUEUE 0
#endif

/* Module management */
/** @brief Qualified typed software reset recovery (AT+RST). */
#ifndef ESP8266_ENABLE_SOFTWARE_RESET
#define ESP8266_ENABLE_SOFTWARE_RESET 1
#endif

/** @brief Physical supply-cycle recovery. */
#ifndef ESP8266_ENABLE_POWER_CYCLE
#define ESP8266_ENABLE_POWER_CYCLE 1
#endif

/** @brief Automatic recovery policy; manual recovery remains in core. */
#ifndef ESP8266_ENABLE_AUTO_RECOVERY
#define ESP8266_ENABLE_AUTO_RECOVERY 0
#endif

/** @brief Coordinated runtime UART reconfiguration. */
#ifndef ESP8266_ENABLE_UART_RECONFIGURATION
#define ESP8266_ENABLE_UART_RECONFIGURATION 0
#endif

/** @brief Explicitly authorized persistent firmware changes. */
#ifndef ESP8266_ENABLE_PERSISTENT_CONFIG
#define ESP8266_ENABLE_PERSISTENT_CONFIG 0
#endif

/** @brief Explicit boot-mode management. */
#ifndef ESP8266_ENABLE_BOOT_MANAGEMENT
#define ESP8266_ENABLE_BOOT_MANAGEMENT 0
#endif

/** @brief Firmware sleep operations. */
#ifndef ESP8266_ENABLE_SLEEP
#define ESP8266_ENABLE_SLEEP 0
#endif

/* Validate numeric preprocessing switches before they affect public layouts. */
#if (ESP8266_ENABLE_WIFI != 0) && (ESP8266_ENABLE_WIFI != 1)
#error "ESP8266_ENABLE_WIFI must be 0 or 1."
#endif
#if (ESP8266_ENABLE_WIFI_STA != 0) && (ESP8266_ENABLE_WIFI_STA != 1)
#error "ESP8266_ENABLE_WIFI_STA must be 0 or 1."
#endif
#if (ESP8266_ENABLE_WIFI_AP != 0) && (ESP8266_ENABLE_WIFI_AP != 1)
#error "ESP8266_ENABLE_WIFI_AP must be 0 or 1."
#endif
#if (ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS != 0) && (ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS != 1)
#error "ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS must be 0 or 1."
#endif
#if (ESP8266_ENABLE_WIFI_SCAN != 0) && (ESP8266_ENABLE_WIFI_SCAN != 1)
#error "ESP8266_ENABLE_WIFI_SCAN must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TCP != 0) && (ESP8266_ENABLE_TCP != 1)
#error "ESP8266_ENABLE_TCP must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TCP_CLIENT != 0) && (ESP8266_ENABLE_TCP_CLIENT != 1)
#error "ESP8266_ENABLE_TCP_CLIENT must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TCP_SERVER != 0) && (ESP8266_ENABLE_TCP_SERVER != 1)
#error "ESP8266_ENABLE_TCP_SERVER must be 0 or 1."
#endif
#if (ESP8266_ENABLE_SERVER_SHARED_RX != 0) && (ESP8266_ENABLE_SERVER_SHARED_RX != 1)
#error "ESP8266_ENABLE_SERVER_SHARED_RX must be 0 or 1."
#endif
#if (ESP8266_ENABLE_UDP != 0) && (ESP8266_ENABLE_UDP != 1)
#error "ESP8266_ENABLE_UDP must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TLS != 0) && (ESP8266_ENABLE_TLS != 1)
#error "ESP8266_ENABLE_TLS must be 0 or 1."
#endif
#if (ESP8266_ENABLE_IPV6 != 0) && (ESP8266_ENABLE_IPV6 != 1)
#error "ESP8266_ENABLE_IPV6 must be 0 or 1."
#endif
#if (ESP8266_ENABLE_DNS != 0) && (ESP8266_ENABLE_DNS != 1)
#error "ESP8266_ENABLE_DNS must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PING != 0) && (ESP8266_ENABLE_PING != 1)
#error "ESP8266_ENABLE_PING must be 0 or 1."
#endif
#if (ESP8266_ENABLE_SNTP != 0) && (ESP8266_ENABLE_SNTP != 1)
#error "ESP8266_ENABLE_SNTP must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PASSIVE_RX != 0) && (ESP8266_ENABLE_PASSIVE_RX != 1)
#error "ESP8266_ENABLE_PASSIVE_RX must be 0 or 1."
#endif
#if (ESP8266_ENABLE_RX_LINEAR_BUFFER != 0) && (ESP8266_ENABLE_RX_LINEAR_BUFFER != 1)
#error "ESP8266_ENABLE_RX_LINEAR_BUFFER must be 0 or 1."
#endif
#if (ESP8266_ENABLE_RX_RING_BUFFER != 0) && (ESP8266_ENABLE_RX_RING_BUFFER != 1)
#error "ESP8266_ENABLE_RX_RING_BUFFER must be 0 or 1."
#endif
#if (ESP8266_ENABLE_RX_CALLBACK != 0) && (ESP8266_ENABLE_RX_CALLBACK != 1)
#error "ESP8266_ENABLE_RX_CALLBACK must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TX_COPY != 0) && (ESP8266_ENABLE_TX_COPY != 1)
#error "ESP8266_ENABLE_TX_COPY must be 0 or 1."
#endif
#if (ESP8266_ENABLE_TX_STREAM != 0) && (ESP8266_ENABLE_TX_STREAM != 1)
#error "ESP8266_ENABLE_TX_STREAM must be 0 or 1."
#endif
#if (ESP8266_ENABLE_CUSTOM_AT != 0) && (ESP8266_ENABLE_CUSTOM_AT != 1)
#error "ESP8266_ENABLE_CUSTOM_AT must be 0 or 1."
#endif
#if (ESP8266_ENABLE_DEFAULT_COMMAND_TABLE != 0) && (ESP8266_ENABLE_DEFAULT_COMMAND_TABLE != 1)
#error "ESP8266_ENABLE_DEFAULT_COMMAND_TABLE must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PROFILE_ESP_AT_2_3 != 0) && (ESP8266_ENABLE_PROFILE_ESP_AT_2_3 != 1)
#error "ESP8266_ENABLE_PROFILE_ESP_AT_2_3 must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PROFILE_ESP_AT_2_2 != 0) && (ESP8266_ENABLE_PROFILE_ESP_AT_2_2 != 1)
#error "ESP8266_ENABLE_PROFILE_ESP_AT_2_2 must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PROFILE_NONOS_AT != 0) && (ESP8266_ENABLE_PROFILE_NONOS_AT != 1)
#error "ESP8266_ENABLE_PROFILE_NONOS_AT must be 0 or 1."
#endif
#if (ESP8266_ENABLE_CUSTOM_PROFILE != 0) && (ESP8266_ENABLE_CUSTOM_PROFILE != 1)
#error "ESP8266_ENABLE_CUSTOM_PROFILE must be 0 or 1."
#endif
#if (ESP8266_ENABLE_COMPACT_PROFILE_RULES != 0) && (ESP8266_ENABLE_COMPACT_PROFILE_RULES != 1)
#error "ESP8266_ENABLE_COMPACT_PROFILE_RULES must be 0 or 1."
#endif
#if (ESP8266_ENABLE_STATISTICS != 0) && (ESP8266_ENABLE_STATISTICS != 1)
#error "ESP8266_ENABLE_STATISTICS must be 0 or 1."
#endif
#if (ESP8266_ENABLE_LOGGING != 0) && (ESP8266_ENABLE_LOGGING != 1)
#error "ESP8266_ENABLE_LOGGING must be 0 or 1."
#endif
#if (ESP8266_ENABLE_EVENT_QUEUE != 0) && (ESP8266_ENABLE_EVENT_QUEUE != 1)
#error "ESP8266_ENABLE_EVENT_QUEUE must be 0 or 1."
#endif
#if (ESP8266_ENABLE_SOFTWARE_RESET != 0) && (ESP8266_ENABLE_SOFTWARE_RESET != 1)
#error "ESP8266_ENABLE_SOFTWARE_RESET must be 0 or 1."
#endif
#if (ESP8266_ENABLE_POWER_CYCLE != 0) && (ESP8266_ENABLE_POWER_CYCLE != 1)
#error "ESP8266_ENABLE_POWER_CYCLE must be 0 or 1."
#endif
#if (ESP8266_ENABLE_AUTO_RECOVERY != 0) && (ESP8266_ENABLE_AUTO_RECOVERY != 1)
#error "ESP8266_ENABLE_AUTO_RECOVERY must be 0 or 1."
#endif
#if (ESP8266_ENABLE_UART_RECONFIGURATION != 0) && (ESP8266_ENABLE_UART_RECONFIGURATION != 1)
#error "ESP8266_ENABLE_UART_RECONFIGURATION must be 0 or 1."
#endif
#if (ESP8266_ENABLE_PERSISTENT_CONFIG != 0) && (ESP8266_ENABLE_PERSISTENT_CONFIG != 1)
#error "ESP8266_ENABLE_PERSISTENT_CONFIG must be 0 or 1."
#endif
#if (ESP8266_ENABLE_BOOT_MANAGEMENT != 0) && (ESP8266_ENABLE_BOOT_MANAGEMENT != 1)
#error "ESP8266_ENABLE_BOOT_MANAGEMENT must be 0 or 1."
#endif
#if (ESP8266_ENABLE_SLEEP != 0) && (ESP8266_ENABLE_SLEEP != 1)
#error "ESP8266_ENABLE_SLEEP must be 0 or 1."
#endif

/* Reject inconsistent explicitly selected dependencies. */
#if ESP8266_ENABLE_WIFI_STA && !ESP8266_ENABLE_WIFI
#error "WIFI_STA requires WIFI support."
#endif
#if ESP8266_ENABLE_WIFI_AP && !ESP8266_ENABLE_WIFI
#error "WIFI_AP requires WIFI support."
#endif
#if ESP8266_ENABLE_WIFI_AP_DHCP_DIAGNOSTICS && !ESP8266_ENABLE_WIFI_AP
#error "WIFI_AP_DHCP_DIAGNOSTICS requires WIFI_AP."
#endif
#if ESP8266_ENABLE_WIFI_SCAN && !ESP8266_ENABLE_WIFI
#error "WIFI_SCAN requires WIFI support."
#endif
#if ESP8266_ENABLE_TCP_CLIENT && !ESP8266_ENABLE_TCP
#error "TCP_CLIENT requires TCP support."
#endif
#if ESP8266_ENABLE_TCP_SERVER && !ESP8266_ENABLE_TCP
#error "TCP_SERVER requires TCP support."
#endif
#if ESP8266_ENABLE_SERVER_SHARED_RX && (!ESP8266_ENABLE_TCP_SERVER || \
    !(ESP8266_ENABLE_RX_LINEAR_BUFFER || ESP8266_ENABLE_RX_RING_BUFFER))
#error "SERVER_SHARED_RX requires TCP_SERVER and stream storage."
#endif
#if ESP8266_ENABLE_PASSIVE_RX && !ESP8266_ENABLE_NETWORK
#error "PASSIVE_RX requires NETWORK support."
#endif
#if ESP8266_ENABLE_RX_LINEAR_BUFFER && !ESP8266_ENABLE_NETWORK
#error "RX_LINEAR_BUFFER requires NETWORK support."
#endif
#if ESP8266_ENABLE_RX_RING_BUFFER && !ESP8266_ENABLE_NETWORK
#error "RX_RING_BUFFER requires NETWORK support."
#endif
#if ESP8266_ENABLE_RX_CALLBACK && !ESP8266_ENABLE_NETWORK
#error "RX_CALLBACK requires NETWORK support."
#endif

/** @brief Maximum nonzero relative deadline in milliseconds (half-range contract). */
#define ESP8266_INTERVAL_MAX UINT32_C(0x7fffffff)

/**
 * @brief Software capability mask selected by the build.
 *
 * @details Expand only after including esp8266.h, which defines the stable feature bit names.
 *     This avoids duplicating their numeric values in this file. This mask is not the active
 *     instance mask, a firmware capability mask or a proof of implemented functionality.
 *     Command tables and profile resources are build choices, not instance feature bits.
 */
#define ESP8266_SW_COMPILED ( \
    (ESP8266_ENABLE_WIFI ? ESP8266_FEATURE_WIFI : UINT32_C(0)) | \
    (ESP8266_ENABLE_TCP ? ESP8266_FEATURE_TCP : UINT32_C(0)) | \
    (ESP8266_ENABLE_UDP ? ESP8266_FEATURE_UDP : UINT32_C(0)) | \
    (ESP8266_ENABLE_TLS ? ESP8266_FEATURE_TLS : UINT32_C(0)) | \
    (ESP8266_ENABLE_PASSIVE_RX ? ESP8266_FEATURE_PASSIVE_RX : UINT32_C(0)) | \
    (ESP8266_ENABLE_CUSTOM_AT ? ESP8266_FEATURE_CUSTOM_AT : UINT32_C(0)) | \
    (ESP8266_ENABLE_STATISTICS ? ESP8266_FEATURE_STATISTICS : UINT32_C(0)) | \
    (ESP8266_ENABLE_BOOT_MANAGEMENT ? ESP8266_FEATURE_BOOT : UINT32_C(0)) | \
    (ESP8266_ENABLE_LOGGING ? ESP8266_FEATURE_LOGGING : UINT32_C(0)) | \
    (ESP8266_ENABLE_EVENT_QUEUE ? ESP8266_FEATURE_EVENT_QUEUE : UINT32_C(0)) | \
    (ESP8266_ENABLE_AUTO_RECOVERY ? ESP8266_FEATURE_AUTO_RECOVERY : UINT32_C(0)) | \
    (ESP8266_ENABLE_IPV6 ? ESP8266_FEATURE_IPV6 : UINT32_C(0)) | \
    (ESP8266_ENABLE_DNS ? ESP8266_FEATURE_DNS : UINT32_C(0)) | \
    (ESP8266_ENABLE_PING ? ESP8266_FEATURE_PING : UINT32_C(0)) | \
    (ESP8266_ENABLE_SNTP ? ESP8266_FEATURE_SNTP : UINT32_C(0)) | \
    (ESP8266_ENABLE_WIFI_STA ? ESP8266_FEATURE_WIFI_STA : UINT32_C(0)) | \
    (ESP8266_ENABLE_WIFI_AP ? ESP8266_FEATURE_WIFI_AP : UINT32_C(0)) | \
    (ESP8266_ENABLE_WIFI_SCAN ? ESP8266_FEATURE_WIFI_SCAN : UINT32_C(0)) | \
    (ESP8266_ENABLE_TCP_SERVER ? ESP8266_FEATURE_TCP_SERVER : UINT32_C(0)) | \
    (ESP8266_ENABLE_RX_LINEAR_BUFFER ? ESP8266_FEATURE_RX_LINEAR : UINT32_C(0)) | \
    (ESP8266_ENABLE_RX_RING_BUFFER ? ESP8266_FEATURE_RX_RING : UINT32_C(0)) | \
    (ESP8266_ENABLE_RX_CALLBACK ? ESP8266_FEATURE_RX_CALLBACK : UINT32_C(0)) | \
    (ESP8266_ENABLE_TX_COPY ? ESP8266_FEATURE_TX_COPY : UINT32_C(0)) | \
    (ESP8266_ENABLE_TX_STREAM ? ESP8266_FEATURE_TX_STREAM : UINT32_C(0)) | \
    (ESP8266_ENABLE_UART_RECONFIGURATION ? ESP8266_FEATURE_UART_RECONFIGURATION : UINT32_C(0)) | \
    (ESP8266_ENABLE_PERSISTENT_CONFIG ? ESP8266_FEATURE_PERSISTENT_CONFIG : UINT32_C(0)) | \
    (ESP8266_ENABLE_SLEEP ? ESP8266_FEATURE_SLEEP : UINT32_C(0)) \
)

#endif /* ESP8266_CONFIG_H */
