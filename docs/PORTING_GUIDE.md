# Porting guide

ESP-06A adds an optional MCU-independent buffered UART backend; no board-specific target UART adapter is qualified. See [API contract](API.md) for callback semantics.

Application owns UART configuration, clock, board power, electrical level compatibility, boot strapping and ISR/DMA synchronization. Mandatory UART RX/TX and timebase suffice for normal operation on an explicitly established clean session. EN, RST, power, boot and flow control are optional. No fixed MCU or baud rate. 115200 8N1 is an example, not a default contract. For 8-bit binary data the UART configuration must preserve all octets; reject narrower data paths for binary features.

Backend can use interrupt, DMA, bounded polling or RTOS driver. Never wait for UART TC or a semaphore in callback. Use bounded copy-accept TX storage; preserve order and sticky errors. Ensure RX fault observation independent of byte availability. Application synchronizes ring indices and event capture with appropriate atomics or critical sections (volatile alone insufficient). DMA cache maintenance and memory accessibility are backend duties. Single owner calls driver APIs; ISR must not invoke core.

Board reset and EN are different electrical mechanisms from power cycling. ESP8266 flash boot requires board-correct strap levels (GPIO0 high, GPIO2 high, GPIO15 low); do not drive boot straps during normal operation. Consult actual module datasheet and [Espressif boot guide](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html). Boot ROM logs may use a different baud. Do not treat arbitrary startup bytes as AT text. Power supply, decoupling, rail discharge, reset pulse and stabilization timing require board-specific validation.

Record maximum owner service gap, UART framing and baud, RX and TX capacities, flow-control wiring, clocks, firmware GMR and enabled features. Analyze RX rate and service budget per architecture. With no flow control, active receive requires buffering and explicit loss reporting. No automatic retry of data after uncertain completion.

Future examples: UART-only, EN/reset, custom AT, Wi-Fi station, TCP client/server, multi-link. Add only when implemented and tested.

ESP-01 initialization requires caller-backed line/command workspaces and a nonzero timeout at most 0x7fffffff ms. Backend must support status-only read with NULL/zero, preserving queued bytes. The current process engine services UART through the port callbacks. Hardware actions require separate proof of TX quiescence and boot boundaries; host tests do not establish live hardware qualification.

## Physical recovery qualification (T08B/T08C1)

Physical reset/EN/power recovery requires declared TX quiescence, RX retirement and current boot qualification. The backend must keep the module inactive while retiring the old RX epoch, then qualify the new boot after release and settling. qualify_boot must establish normal command mode and clean command framing from actual provisioning and startup evidence; a ready token, empty UART queue or delay is insufficient. Persistent AT+SAVETRANSLINK configuration can select passthrough at startup. Do not send speculative AT or +++ to prove an unknown mode. No backend for a specific board is qualified yet. UART-only clean attach remains available when the application establishes its existing preconditions. See T08C1_REVIEW.md.

## Buffered UART reference backend (ESP-06A)

Build the optional `esp8266_buffered_port` target with
`-DESP8266_BUILD_BUFFERED_PORT=ON`, or compile the two files in `ports/`
with the same feature flags as the core. Pass `&backend.port` to init.
No MCU, HAL, RTOS, heap or C11 atomic library dependency is introduced.

- Supply caller-owned disjoint RX/TX buffers and bounded enter/leave callbacks that
  restore prior interrupt state and exclude all participating contexts. On multicore,
  local interrupt masking alone is insufficient. Neither callback may block.
- RX ISR or DMA service copies newly produced bytes with rx_push; a DMA producer
  must detect laps/overrun and perform cache maintenance before copying. Report
  framing, parity, noise and asynchronous TX errors with fault(). Faults stay
  sticky until external teardown and reinit; no read silently clears them.
- Schedule TX service independently of core calls. tx_take copies one batch into
  hardware-owned staging and marks a ticket active before hardware starts.
  Pass an `esp8266_buffered_tx_staging_t` descriptor (data and capacity) to
  `esp8266_buffered_port_tx_take(backend, &staging, &ticket)`. Only the
  hardware-owned bytes, not the descriptor, must outlive the call.
  Keep staging stable until physical completion. Call tx_finish only after actual
  UART transmission complete, including DMA/ISR, FIFO and shift register; never
  on DMA TC alone. One active batch limits throughput but avoids unproven overlap.
- On failure stop the hardware externally, prove physical retirement, then call
  tx_shutdown with core service paused; it discards pending bytes and latches
  ASYNC_ERROR. It does not abort hardware or restore synchronization. Reinitialize
  only after successful core deinit and producer shutdown. Erase hardware staging
  and remaining RX storage separately if credentials were present.
- The adapter intentionally advertises only TX_QUIESCENCE and RX_NOTIFICATION.
  EN/RST/power/boot, flow control, RX retirement, software reset and UART
  reconfiguration are not supplied. Clean attach still requires independently
  established normal command mode and exclusive UART ownership.

For 8N1 with baud B and worst-case producer-to-owner gap T seconds, the minimum
RX free space is ceil(B*T/10) plus bytes already in flight and scheduling margin.
Long-term owner drain rate must exceed sustained RX arrival rate; no finite queue
can fix an unstable average service rate. Bound copy length and measure worst
critical-section time against interrupt latency. No WCET or target measurements
have been made.

Hardware references:
[Espressif boot straps](https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html);
[ST UART DMA completion explanation](https://community.st.com/stm32-mcus-60/faq-stm32-hal-uart-driver-api-and-callbacks-29).

## Interrupt UART adapter (ESP-06B1)

Use esp8266_irq_port_init and bind only the outer port. The optional buffered
CMake target also builds this adapter. The MCU must supply six bounded hooks:
read one byte/error observation, TX ready, write one byte, physical TX complete,
select TX IRQ source, and software-pend service. Call esp8266_irq_port_service
from one non-reentrant UART ISR. RX/error interrupts remain independently enabled.
The owner never manipulates hardware TX interrupt enables. Every positive TX
acceptance pends service, including when TX IRQs were disabled. This avoids
the empty-queue disable vs enqueue race with the stated single-core contract.
Platform pend must survive concurrent assertion and never invoke ISR inline.

For STM32-like peripherals, map TX ready to TXE/TXFNF, completion to TC, and
select mutually exclusive TXEIE/TXFTIE vs TCIE as applicable. Read and clear
RXNE/RXFNE and ORE/FE/NE/PE according to the exact reference manual; some
families use SR/DR reads, others ISR/RDR/ICR. Map overrun to OVERRUN|LOSS,
and framing/noise/parity to their respective flags. No generic register
clearing recipe is safe across all variants. TC evidence must be invalidated
by each write, and enabling an asserted source must schedule service.
RX service is budgeted; if budget is exhausted it software-pends another IRQ.
A staged batch stops feeding bytes on observed fault, then retires only on
physical TC (or immediately when no byte has been written). Pending queued TX
is retained until external proven shutdown. Staging is erased at retirement.
Shutdown requires externally stopped producers and physical retirement, not
merely disabled interrupt enables. No physical recovery capabilities advertised.
This is a portable IRQ engine, not a compiled STM32/AVR register adapter.
See the exact MCU reference manual, e.g.
[ST RM0091](https://www.st.com/resource/en/reference_manual/rm0091-stm32f0x1stm32f0x2stm32f0x8-advanced-armbased-32bit-mcus-stmicroelectronics.pdf).

## DMA UART adapter (ESP-06B2)

Bind the outer esp8266_dma_port_t descriptor. Use byte-wide circular RX and
normal-mode TX DMA. HT, TC, IDLE and error interrupts request one serialized
service; periodic service remains mandatory. Never call core from DMA/ISR.
The platform supplies cumulative committed and overwrite-frontier counts in a
zero-based, nonwrapping uint64_t epoch. A modulo NDTR index or a single sticky TC
flag cannot distinguish multiple laps. Count every wrap or prove the sampling
deadline prevents ambiguity; otherwise report RX_LOSS. On a narrow MCU, ensure
coherent 64-bit snapshots. The frontier includes all possibly started writes,
even if committed count has not advanced; conservatively overestimate if needed.

RX is copied to CPU scratch and checked again before publication. A frontier
more than ring capacity ahead of the old consumer invalidates the batch, even
if the actual copy happened to finish before overwrite. DMA may advance during
the copy. The snapshot hook must enforce appropriate memory ordering and
visibility before and after the copy; a C volatile load alone is not a cache
or bus coherency protocol. Prefer dedicated noncacheable DMA RX memory. For
cacheable buffers, use an independently proven cache-line isolation and
maintenance protocol, accounting for writes in flight. Clean TX staging
before DMA starts. Never invalidate unrelated dirty cache lines.

TX start BUSY must accept nothing; OK/ERROR retains staging until DMA and UART
are physically retired. Poll DMA result separately from wire idle. No new
TX starts on sticky fault; an already-started DMA batch may finish. External
shutdown requires hardware stopped and old data unable to reach the wire.
No abort or physical recovery capability is claimed. One batch at a time
and double RX copy are deliberate conservative tradeoffs. All storage is
caller-owned; partial overlaps violate the API precondition.

References:
[ST UART callbacks](https://community.st.com/stm32-mcus-60/faq-stm32-hal-uart-driver-api-and-callbacks-29);
[ST circular DMA reception](https://community.st.com/stm32-mcus-products-25/how-to-handle-variable-length-receive-data-via-uart-17601);
[ST AN4839 cache](https://www.st.com/resource/en/application_note/an4839-level-1-cache-on-stm32f7-series-and-stm32h7-series-stmicroelectronics.pdf).

## Physical recovery decorator (ESP-06B3)

Wrap the selected UART descriptor using esp8266_recovery_port_init. Bind only
the outer descriptor and use controlled-reset attach. Select exactly one
board-qualified actuator (reset, enable or actual power switch); only that
capability is exported. Do not select multiple recovery methods for this
descriptor. Core retains hold/settle scheduling and deadlines. Board hooks
prove actual electrical state and must enforce board-level timing separately.
Normal UART reads/writes are gated until a new qualified boot. Abort is optional;
its OK is request acceptance, not quiescence. Nested query_tx_idle is the
physical proof. Never implement abort by simply clearing a software queue.

Retire RX only while inactive: stop DMA/IRQ, retire FIFO and old queue/faults,
reset producer epoch, arm fresh boot observation and reenable RX before OK.
Nested adapter runtime reset must preserve the immutable descriptor and use
stopped producers; this stage does not implement a vendor-specific rearm.
No old callbacks or DMA writes may enter the new epoch. Release must establish
normal flash straps and safe rail/pin state (avoid back-power through UART).
Boot qualification must establish attributable new boot, known normal AT mode
and command boundary, not just ready. It may inspect the nested UART directly;
preserve command bytes and new sticky faults. The wrapper checks status-only
before/after successful boot proof and rejects faults. It never sends an AT
probe itself. The core owns probing after qualification.

No bootloader entry, software-reset epoch, automatic GPIO polarity, rail
monitor, DMA abort, hardware rearm or cache operations are implemented by this
decorator. These require concrete target hardware. Do not treat modeled hook
success as hardware qualification.

Reference: https://docs.espressif.com/projects/esptool/en/latest/esp8266/advanced-topics/boot-mode-selection.html

## Rearming a retired UART epoch (ESP-06C1)

Use the new buffered/IRQ/DMA port_rearm functions inside the physical
retire_rx board hook, after the module is inactive and all old producers
and hardware transfers are retired. If TX was outstanding, first prove
physical retirement and call the corresponding shutdown. Rearm refuses
pending TX and exhausted ticket space; it preserves the ticket sequence
and immutable descriptors. Old queue storage and faults are cleared only
under that external precondition. DMA rearm also resets software RX
counters; platform must reset DMA epoch counters and start at ring zero.
Arm fresh reception before returning OK from retire_rx. These functions
do not configure registers or stop hardware. No concurrent producer or
late completion is permitted. Full buffer erasure is O(capacity) while
queue exclusion is held; size and measure the critical section accordingly.

## Recovery transition containment (ESP-07A2)

A physical inactivation or abort request gates normal UART acceptance even
if the operation returns BUSY. This is a conservative software interlock,
not evidence that the hardware accepted the request. Retry the requested
recovery path; a release call cannot reopen a quiescing or failed session.
Abort requests are rejected while inactive or RX-retired, preserving the
physical epoch ordering. A successful boot hook is recorded once per
epoch. BUSY from subsequent non-consuming RX status or physical TX-idle
checks leaves the decorator gated; later service rechecks status without
consuming boot bytes again. A new fault invalidates the proof. Only a
successful final observation opens the UART. Core admission deadlines
remain authoritative. Serialized owner and non-reentrant hardware hooks
are still required; no multicore synchronization is added.
