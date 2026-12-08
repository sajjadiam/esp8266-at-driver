# AT command coverage — current implementation boundaries

Review baseline 190ee8f804e1cb6cce47267a6f78790e08299d27. Source authority: esp8266.h command IDs and
esp8266.c admission/execution paths. This is coverage of the driver's
catalog, not a complete list of all ESP-AT commands or firmware support.
All typed operations require applicable build flags, instance feature bits,
qualified session, profile rules and firmware capabilities. See actual
public header for signatures and restrictions. No HIL qualification.

| Command(s) | Driver path / status |
|---|---|
| AT, AT+GMR | Qualified bootstrap; restricted raw query where admitted |
| AT+RST | Qualified software recovery only; no arbitrary reset replay |
| AT+SYSSTORE | wifi_prepare_volatile (0 only) |
| AT+CWMODE | wifi_set_mode; qualified raw query |
| AT+CWSTATE | Restricted raw query; no general typed query |
| AT+CWJAP, AT+CWQAP | wifi_join, wifi_leave |
| AT+CWLAPOPT, AT+CWLAP | wifi_prepare_scan, wifi_scan, wifi_scan_next |
| AT+CWSAP | wifi_configure_ap |
| AT+CWDHCP | wifi_configure_ipv4 (STA), wifi_set_dhcp_server_enabled (AP) |
| AT+CWDHCPS | wifi_configure_dhcp_server |
| AT+CWHOSTNAME | wifi_set_hostname, wifi_query_hostname |
| AT+CIPSTA | wifi_configure_ipv4, wifi_qualify_sta_ipv4 |
| AT+CIPAP | wifi_qualify_ap_ipv4 (query only) |
| AT+CIPSTAMAC, AT+CIPAPMAC | wifi_query_sta_mac, wifi_query_ap_mac |
| AT+CIPDNS | wifi_configure_dns, wifi_query_dns |
| AT+CIPSTART, AT+CIPCLOSE | connect, disconnect (qualified client paths) |
| AT+CIPSEND | send, send_datagram (exact length prompt/send) |
| AT+CIPMUX | qualify_network, set_connection_mode |
| AT+CIPRECVMODE | qualify_network, set_receive_mode |
| AT+CIPSTATE | qualify_network (empty socket census) |
| AT+CIPDINFO | qualify_network (qualified endpoint grammar) |
| AT+CIPRECVDATA | pull_rx (qualified passive stream receive) |
| AT+SYSRAM, AT+CIPSTATUS | Restricted raw queries, no typed state inference |
| ATE | Builder recognition; no general execution admission promised |
| AT+CMD, AT+RESTORE, AT+UART_CUR, AT+UART_DEF, AT+SLEEP, AT+GSLP | Catalog only; no typed execution |
| AT+CWLIF, AT+CWQIF, AT+CWAUTOCONN, AT+CWRECONNCFG, AT+CIPV6 | Catalog only; no typed execution |
| AT+CIPSTARTEX, AT+CIPSENDEX, AT+CIPMODE | Catalog only; transparent/extended send not claimed |
| AT+CIPSERVER, AT+CIPSERVERMAXCONN, AT+CIPSTO | Reserved; server lifecycle not implemented |
| AT+CIFSR, AT+CIPRECVLEN, AT+CIPDOMAIN, AT+PING | Catalog only; no typed execution |
| AT+CIPSSLCCONF, AT+CIPSSLCCN, AT+CIPSSLSNI, AT+CIPSSLCALPN, AT+CIPSSLCCPSK | Catalog only; no TLS provisioning/security policy claim |
| AT+CIPSNTPCFG, AT+CIPSNTPTIME | Catalog only; no typed execution |

Catalog-only means identifiers/stems exist, not that custom submission may
execute them. build_command can construct profile-authorized forms without
guaranteeing that submit or a typed engine admits them. Do not use a raw UART
escape hatch alongside the driver. Binary parser URCs (such as +IPD) are
not AT command IDs.

## TCP server correction

The ESP-07B1 full-build API audit detected unresolved server_start/server_stop
declarations. Rather than add no-op stubs, remove the two unimplemented public
declarations and exclude ESP8266_FEATURE_TCP_SERVER from SW_COMPILED in every
build. The reserved ESP8266_ENABLE_TCP_SERVER switch, command IDs, feature
bit and types remain for source/layout stability. Runtime admission must reject
the server bit even in the full build. Future implementation must qualify
multiplexing, server configuration/rollback, inbound link ownership, URCs,
receive storage, closure and shutdown before reintroducing the APIs. SoftAP
DHCP server is unrelated and remains implemented. This is a deliberate public
header correction; applications referencing the two previously unlinked
declarations must not use them until the feature is delivered.

## Sources

Current code paths are the source for implementation status. Firmware
documentation: [ESP-AT ESP8266 v2.3 command set](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html).
See [AT compatibility](AT_COMPATIBILITY.md) for profile/firmware research.
