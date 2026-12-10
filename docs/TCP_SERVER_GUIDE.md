# TCP server integration (ESP-08)

Host-verified, optional exclusive TCP listener, not a hardware-qualified
firmware release. Public header is authoritative. All calls belong to one
serialized owner; no core calls from UART ISR or driver callbacks.

## Build and configuration

Compile all translation units with ESP8266_ENABLE_TCP_SERVER=1 and TCP
enabled. Enable ESP8266_FEATURE_TCP_SERVER, ESP8266_FEATURE_TCP and at
least one compiled stream storage feature in the instance configuration.
The port must independently report old TX retirement (HW_TX_QUIESCENCE
and query_tx_idle). Configure caller-owned connection records and an
initial RX descriptor for every configured slot. Bind disjoint buffers
for every firmware link ID, not merely the requested concurrent limit.

Illustrative static storage for a profile with five firmware link IDs,
using linear RX. Sizes are examples, not measured safe throughput limits.

```c
#if ESP8266_ENABLE_TCP_SERVER && ESP8266_ENABLE_RX_LINEAR_BUFFER
static esp8266_connection_t links[5];
static uint8_t rx_bytes[5][256];
static esp8266_rx_config_t rx[5];

static void configure_server_storage(esp8266_config_t *config)
{
    config->features |= ESP8266_FEATURE_TCP | ESP8266_FEATURE_TCP_SERVER |
        ESP8266_FEATURE_RX_LINEAR;
    config->network.connections = (esp8266_connection_storage_t){links, 5u};
    for (size_t i = 0u; i < 5u; ++i) {
        rx[i] = (esp8266_rx_config_t){
            .mode = ESP8266_RX_STORAGE_LINEAR,
            .buffer = {rx_bytes[i], sizeof(rx_bytes[i])},
            .overflow = ESP8266_RX_OVERFLOW_INVALIDATE
        };
    }
    config->network.initial_rx = rx;
    config->network.initial_rx_count = 5u;
    config->network.connection_mode = ESP8266_CONNECTION_MODE_MULTIPLE;
    config->network.rx_mode = ESP8266_RX_MODE_ACTIVE;
}
#endif
```

This helper supplements a valid base configuration (UART, workspaces,
chunk sizes, deadlines, recovery and immutable exact profile registry).
Call only before init. A requested mode is not observed firmware state.
For ring RX use the matching feature bit and RX_STORAGE_RING instead.
Do not mutate descriptors or reuse storage while the instance is bound.

### Optional shared RX arena (single-client listener)

Build with `ESP8266_ENABLE_SERVER_SHARED_RX=1`, `ESP8266_ENABLE_TCP_SERVER=1`
and `ESP8266_ENABLE_TCP_CLIENT=0`. Select one stream policy (linear or ring),
and do not enable instance UDP, TLS, passive RX or raw AT. The switch is
OFF by default and does not change ordinary per-slot configurations.

Instead of the five buffers and descriptors above, keep five records but
supply one descriptor and one buffer. For example, for linear storage:

```c
static esp8266_connection_t links[5];
static uint8_t rx_bytes[2048];
static const esp8266_rx_config_t rx = {
    .mode = ESP8266_RX_STORAGE_LINEAR,
    .buffer = {rx_bytes, sizeof(rx_bytes)},
    .overflow = ESP8266_RX_OVERFLOW_INVALIDATE
};

/* Before esp8266_init; all other base configuration is still required. */
static void configure_shared_server_storage(esp8266_config_t *config)
{
    config->features |= ESP8266_FEATURE_TCP | ESP8266_FEATURE_TCP_SERVER |
        ESP8266_FEATURE_RX_LINEAR;
    config->network.connections = (esp8266_connection_storage_t){links, 5u};
    config->network.initial_rx = &rx;
    config->network.initial_rx_count = 1u;
    config->network.connection_mode = ESP8266_CONNECTION_MODE_MULTIPLE;
    config->network.rx_mode = ESP8266_RX_MODE_ACTIVE;
}
```

Set listener `max_connections=1`. All firmware link IDs remain valid;
only one may own RX. `esp8266_configure_rx` is unsupported in this mode.
Do not access the arena through copied connection-record pointers; consume
bytes using `esp8266_read`. Drain data from closed sockets promptly. If a
new CONNECT arrives before old bytes are consumed, the driver refuses the
new identity and invalidates network trust without overwriting the arena.
This requires application containment/recovery; it is not transparent
reconnect or a guarantee of lossless traffic. A new qualified session
retires the old identities and resets their offsets; it does not erase the
buffer. Per-slot storage is preferable when overlapping connection turnover
or unread data retention across reconnect is required.

At five link IDs, 2048 bytes per buffer, the caller-owned payload saving is
8192 bytes. The buffer size is illustrative; qualify RX rate, scheduling,
flow control and application framing independently on the target.

## Qualification and admission

After init/start and qualified READY, use typed qualify_network operations
to establish actual MUX, RX_MODE, EMPTY_TABLE and DINFO_OFF. Consume each
normal result and allow old TX retirement before the next operation.
If mode differs, use the qualified typed mode-setting operations only
at a pristine boundary, then requalify. Server admission requires
multi-link, active RX, CIPDINFO=0, empty table, exact ESP-AT 2.3 profile
with TCP_SERVER and appropriate rules, and complete link storage.

```c
const esp8266_server_start_request_t listener = {
    .config = {8080u, 2u, ESP8266_TRANSPORT_TCP},
    .timeout_s = 60u,
    .overall_ms = 5000u
};
esp8266_transaction_id_t parent = 0u;
esp8266_status_t admitted =
    esp8266_server_start(driver, &listener, &parent);
```

Here 60 is the firmware idle connection timeout in seconds and 5000 is
the non-renewable parent deadline in milliseconds. These are illustrative
application choices. PENDING means admitted, not listening. The parent
ID is valid only on admission. Process owns the four private children.
The request object is read during admission, not retained. The unreleased
five-argument server_start signature has been replaced by this three-argument
form; update callers and rebuild all translation units. No compatibility wrapper.
The internal planner consumes the same request; its command builder reuses
one transient command descriptor for all five planned wire forms. The
parent deadline remains an executor admission concern, not a wire field.

## Owner service and results

Use examples/owner_service.c for one bounded service pass. The report
now retrieves both independent result mailboxes even if process fails.
Check result_status and server_result_status separately; consume each
successful report before the next pass. Parent result describes the
original operation and session, even after recovery. Compare parent_id
and session_id against the recorded admission. A successful START must
also be consistent with current LISTENING state before socket service.
IDLE is not proof of remote absence; UNKNOWN requires containment.

Do not use the normal transaction cancellation API for a parent.
esp8266_server_cancel requests cancellation by parent ID; wait for its
retained result. UNKNOWN means the command may have executed; never
replay automatically or assume rollback. Fault policy and recovery
remain application-owned. Consume the retained parent result before deinit;
recovery may proceed before taking it. Deinit does not close remote sockets.

## Accepted sockets

Discover identities via esp8266_get_connection_at and inspect
esp8266_get_connection. The optional event queue is not required.
Use the full current identity, not only the firmware link number.
Inspect role SERVER_ACCEPTED and state before operation. Read consumes
buffered bytes, including clean closed streams; never assume one read
is an application message. Keep application framing outside the driver.

```c
esp8266_connection_handle_t peer;
esp8266_connection_t record;
uint8_t input[32];
esp8266_buffer_t dest = {input, sizeof(input)};
size_t received = 0u;

if (esp8266_get_connection_at(driver, slot, &peer) == ESP8266_OK &&
    esp8266_get_connection(driver, &peer, &record) == ESP8266_OK &&
    record.role == ESP8266_ROLE_SERVER_ACCEPTED) {
    esp8266_status_t status = esp8266_read(driver, &(const esp8266_read_request_t){
        .connection = &peer, .destination = &dest
    }, &received);
    /* Handle OK, NO_DATA and invalidated identity separately. */
    (void)status;
}
```

For stream send, place the current connection identity in the request:

```c
const esp8266_send_request_t request = {
    .connection = &peer,
    .payload = {input, received},
    .tx_mode = ESP8266_TX_BORROWED
};
esp8266_transaction_id_t sent;
esp8266_status_t admitted = esp8266_send(driver, &request, &sent);
```

The three-argument send API consumes the request and its connection pointer
during admission only. UDP uses the same identity field in send.connection.
The payload ownership policy is unchanged. For send, retain borrowed payload
storage until the matching normal
terminal result, including after a fault. A typed send may return BUSY
while process drains a partial text/IPD frame, retires supported TX or
waits for the previous operation/result. No ID is allocated and no payload
is retained on rejection; keep queued data and retry only after bounded
process service and result consumption. INVALID_STATE and CONNECTION_LOST
are not temporary admission hints. Do not inspect private parser fields.
Continuous RX can defer TX: admission does not guarantee fairness or a
maximum wait under an unbounded incoming stream. Apply application flow
control and bounded queue/backpressure policies; do not spin on BUSY.
SEND OK is firmware confirmation, not remote application delivery.

## Graceful stop

Request esp8266_server_stop with a new parent ID and deadline after
retiring any active transaction and consuming the prior parent result.
Confirmed stop prevents new accepted connections but preserves existing
accepted socket identities and RX. Drain/close these through the normal
stream APIs. The exclusive server ownership model does not permit a new
listener or outbound connection in the same session after stop; use a
qualified recovery/new session for reconfiguration. No implicit restart
or forced close is performed.

## Evidence and limits

CI #98 (revision 85db97a16fb2c3ef00ae737d153d03948881d803):
https://github.com/sajjadiam/esp8266-at-driver/actions/runs/48023196513

Both host compilers and full matrix succeeded, including independent
linear/ring and typed builds with API symbol checks. Native GCC -Os
matched server on/off: handle +280 B, core object text +8143 B, data/bss
unchanged, largest individual core frame 528 to 560 B, plan 200 B,
state 248 B, result 24 B. The plan is nested in state. These are x86-64
object/layout measures, not target linked flash, aggregate stack or HIL.
Caller-owned connection records and buffers are additional resources.

Subsequent CI #100 (revision c984870240a393e6cce34bb5652b7cec511bb042) confirmed
the deinit result retention fix. Matched native resource deltas were unchanged
except for core object text, now +8152 B. See [exact-checkout evidence](ESP08B5_REGRESSION.md).

Pinned firmware reference:
https://docs.espressif.com/projects/esp-at/en/release-v2.3.0.0_esp8266/AT_Command_Set/TCP-IP_AT_Commands.html
