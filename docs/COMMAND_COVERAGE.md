# AT command coverage — current implementation boundaries

Review baseline 8ba131f666c10070f47b70c017d8f79d33cdc428. Source authority: esp8266.h command IDs and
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
| AT+CWDHCP | wifi_configure_ipv4 (STA), wifi_set_dhcp_server_enabled (AP), wifi_query_dhcp_server |
| AT+CWDHCPS | wifi_configure_dhcp_server, wifi_query_dhcp_pool |
| AT+CWHOSTNAME | wifi_set_hostname, wifi_query_hostname |
| AT+CIPSTA | wifi_configure_ipv4, wifi_qualify_sta_ipv4 |
| AT+CIPAP | wifi_qualify_ap_ipv4 (query only) |
| AT+CIPSTAMAC, AT+CIPAPMAC | wifi_query_sta_mac, wifi_query_ap_mac |
| AT+CIPDNS | wifi_configure_dns, wifi_query_dns |
| AT+CIPSTART, AT+CIPCLOSE | connect, disconnect (qualified client and accepted TCP paths) |
| AT+CIPSEND | send, send_datagram (exact length prompt/send) |
| AT+CIPMUX | qualify_network, set_connection_mode |
| AT+CIPRECVMODE | qualify_network, set_receive_mode |
| AT+CIPSTATE | qualify_network (empty socket census) |
| AT+CIPDINFO | qualify_network (qualified endpoint grammar) |
| AT+CIPRECVDATA | pull_rx (qualified passive stream receive) |
| AT+SYSRAM, AT+CIPSTATUS | Restricted raw queries, no typed state inference |
| ATE | Optional verified ATE0 during qualified ESP-AT 2.3 bootstrap; no general execution admission promised |
| AT+CMD, AT+RESTORE, AT+UART_CUR, AT+UART_DEF, AT+SLEEP, AT+GSLP | Catalog only; no typed execution |
| AT+CWLIF | wifi_list_dhcp_stations, wifi_station_next; DHCP-visible rows only |
| AT+CWQIF, AT+CWAUTOCONN, AT+CWRECONNCFG, AT+CIPV6 | Catalog only; no typed execution |
| AT+CIPSTARTEX, AT+CIPSENDEX, AT+CIPMODE | Catalog only; transparent/extended send not claimed |
| AT+CIPSERVER, AT+CIPSERVERMAXCONN, AT+CIPSTO | server_start, server_stop (exclusive qualified TCP listener) |
| AT+CIFSR, AT+CIPRECVLEN, AT+CIPDOMAIN, AT+PING | Catalog only; no typed execution |
| AT+CIPSSLCCONF, AT+CIPSSLCCN, AT+CIPSSLSNI, AT+CIPSSLCALPN, AT+CIPSSLCCPSK | Catalog only; no TLS provisioning/security policy claim |
| AT+CIPSNTPCFG, AT+CIPSNTPTIME | Catalog only; no typed execution |

Catalog-only means identifiers/stems exist, not that custom submission may
execute them. build_command can construct profile-authorized forms without
guaranteeing that submit or a typed engine admits them. Do not use a raw UART
escape hatch alongside the driver. Binary parser URCs (such as +IPD) are
not AT command IDs.

## TCP server boundary

ESP-08 reintroduces the public server APIs after the earlier ESP-07B1
removal of unresolved declarations. The build switch defaults to zero.
Runtime opt-in requires TCP, linear or ring RX, TX quiescence and
prebound stream buffers. Admission requires an exact compatible profile,
observed multi-link active RX, CIPDINFO=0 and an empty table.
Start is a parent operation containing query, limit, start and timeout
children. Stop preserves existing accepted sockets. Cancellation is not
rollback. No raw server execution, passive server RX, TLS server,
transparent mode, coexistence with outbound sockets or automatic server
recreation is claimed. See [integration guide](TCP_SERVER_GUIDE.md).

## Sources

Current code paths are the source for implementation status. Firmware
documentation: [ESP-AT ESP8266 v2.3 command set](https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/index.html).
See [AT compatibility](AT_COMPATIBILITY.md) for profile/firmware research.
