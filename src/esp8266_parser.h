/**
 * @file esp8266_parser.h
 * @brief Internal streaming parser primitives (P01-P08).
 * @note Not an application API. Owner context only; no ISR calls or reentry.
 */
#ifndef ESP8266_PARSER_H
#define ESP8266_PARSER_H

#include "esp8266.h"

/** @brief Result of offering one octet to a framing primitive. */
typedef enum {
    ESP8266_PARSE_MORE = 0, /**< Consumed; no complete token. */
    ESP8266_PARSE_LINE, /**< Consumed; complete nonempty CR/LF-delimited line. */
    ESP8266_PARSE_HEADER, /**< Consumed prefix; transfer to the appropriate header parser. */
    ESP8266_PARSE_BLOCKED, /**< Not consumed; parser is outside TEXT. */
    ESP8266_PARSE_INVALID_ARG, /**< Not consumed; invalid storage or context. */
    ESP8266_PARSE_FRAMING_ERROR, /**< Consumed offending byte; now LOST. */
    ESP8266_PARSE_LINE_OVERFLOW, /**< Consumed offending byte; now LOST. */
    ESP8266_PARSE_PROMPT, /**< Consumed one expected leading prompt; no line bytes. */
    ESP8266_PARSE_FRAME_START, /**< Consumed final header delimiter; exact length known. */
    ESP8266_PARSE_FRAME_END, /**< Consumed final payload octet; restored TEXT boundary. */
    ESP8266_PARSE_PENDING_DATA, /**< Consumed LF of a passive notification; no binary frame. */
    ESP8266_PARSE_PAYLOAD /**< Borrowed binary prefix; not yet consumed. */
} esp8266_parse_kind_t;

/** @brief Text framer step result; data resides in the supplied line buffer. */
typedef struct {
    size_t length; /**< LINE or HEADER bytes; zero otherwise. */
    esp8266_parse_kind_t kind; /**< Step result. */
} esp8266_parse_result_t;

/**
 * @brief Consume at most one byte of a trusted normal-mode text stream.
 * @details Strict CR/LF framing; empty lines are skipped, CR/LF not stored. HT and
 *     non-ASCII bytes are opaque text; other control bytes are rejected. A leading
 *     prompt is emitted only when prompt_expected is true; otherwise causes LOST.
 *     No whitespace or CR/LF following the prompt is consumed implicitly. Known data
 *     prefixes (+IPD and +CIPRECVDATA) transfer ownership to HEADER before any delimiter or
 *     payload is consumed, including passive +IPD notifications. This recognition
 *     is mandatory even in network-disabled builds. No recovery or header execution.
 * @param[in,out] parser Private parser context; initialized at a trusted boundary.
 * @param[in] line Valid, disjoint, writable line buffer with positive capacity.
 * @param[in] byte Next stream octet.
 * @param[in] prompt_expected Permission from the transaction dispatcher for this byte.
 *     Requires qualified grammar, valid synchronized boundary, and an eligible send phase.
 *     The caller must revoke permission after dispatching a PROMPT token, before feeding
 *     another byte. The framer does not authenticate a transaction or authorize payload TX.
 * @return Result by value. LINE and HEADER expose line->data[0..length); no NUL.
 *     LINE resets line_length; view valid until the next parser mutation. HEADER
 *     retains line_length and blocks further text input. PROMPT has zero length,
 *     leaves TEXT at an empty boundary, and must be dispatched immediately.
 *     BLOCKED/INVALID_ARG do not consume the byte. All other results consume exactly one byte.
 * @note Requires a qualified text grammar with no other data-bearing reports.
 *     Do not feed arbitrary/unsynchronized UART, boot logs, or passthrough data.
 *     Caller must account for consumed bytes, handle LOST and dispatch tokens
 *     before continuing. This primitive does not modify lifecycle, fault, timers,
 *     statistics, or retained RX chunk indices. No automatic resynchronization.
 */
esp8266_parse_result_t esp8266_parser_text_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    uint8_t byte,
    bool prompt_expected
);

/** @brief Result of appending one decimal digit. */
typedef enum {
    ESP8266_DECIMAL_OK = 0, /**< Digit accepted. */
    ESP8266_DECIMAL_INVALID, /**< Not a decimal digit or invalid arguments. */
    ESP8266_DECIMAL_OVERFLOW /**< Numeric limit exceeded. */
} esp8266_decimal_result_t;

/**
 * @brief Append one ASCII decimal digit without arithmetic overflow.
 * @param[in,out] value Accumulator initialized to zero by the caller.
 * @param[in] maximum Inclusive field limit.
 * @param[in] byte Next ASCII digit.
 * @return Result; accumulator unchanged on rejection.
 * @note Caller must enforce a nonempty field, digit count, and delimiters.
 */
esp8266_decimal_result_t esp8266_parser_decimal_step(
    uint32_t *value,
    uint32_t maximum,
    uint8_t byte
);

/** @brief Qualified active IPD wire grammar, immutable throughout a header. */
typedef struct {
    uint32_t max_frame_length; /**< Inclusive wire-length limit; zero permits only empty frames. */
    esp8266_link_id_t max_link_id; /**< Inclusive wire link-ID limit. */
    bool multiple; /**< Explicit observed CIPMUX=1, otherwise single. */
    bool remote_info; /**< Explicit observed CIPDINFO=1; quoted IP grammar. */
} esp8266_ipd_grammar_t;

/** @brief Data header result; metadata valid only on FRAME_START or PENDING_DATA. */
typedef struct {
    esp8266_const_buffer_t remote_ip; /**< Borrowed IP text; empty if not reported. */
    uint32_t length; /**< Payload length on FRAME_START; reported pending count on PENDING_DATA. */
    esp8266_link_id_t link_id; /**< Wire ID, zero in single mode. */
    uint16_t remote_port; /**< Wire port; meaningful if remote_ip.length != 0. */
    esp8266_parse_kind_t kind; /**< Consumption and framing result. */
} esp8266_ipd_result_t;

/**
 * @brief Consume one octet following a retained +IPD prefix in active mode.
 * @param[in,out] parser Context in HEADER with prefix retained by text_step.
 * @param[in] line Same disjoint writable workspace used by text_step.
 * @param[in] grammar Qualified active normal-mode grammar; fixed throughout frame, no unknown defaults.
 * @param[in] byte Next stream octet.
 * @return FRAME_START on the final colon outside quotes; exact length and wire
 *     metadata returned, line_length reset. BINARY if length is nonzero, TEXT
 *     if zero. MORE retains header bytes. BLOCKED/INVALID_ARG consume nothing;
 *     all other results consume exactly one octet. Malformed or oversized
 *     headers enter LOST. Other prefixes (e.g. +CIPRECVDATA) are BLOCKED.
 * @note Header bytes (excluding final colon) capped at 75, and by workspace
 *     capacity; decimal link/port fields at five digits, length at ten; quoted
 *     IP text at 45 bytes. The IP text is lexical only, not a validated endpoint.
 *     The returned view expires before the next workspace write; dispatch or copy
 *     immediately. Zero length is a framing result, not a UDP validity claim.
 *     Caller owns timing (arming and checking the deadline), faults,
 *     payload routing, discard policy, and profile
 *     qualification. No passive mode, unquoted IP, or arbitrary unknown grammar.
 */
esp8266_ipd_result_t esp8266_parser_ipd_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_ipd_grammar_t *grammar,
    uint8_t byte
);

/** @brief Result of committing an already routed or discarded payload prefix. */
typedef struct {
    size_t consumed; /**< Exact committed prefix length. */
    esp8266_parse_kind_t kind; /**< MORE, FRAME_END, BLOCKED or INVALID_ARG. */
} esp8266_binary_result_t;

/**
 * @brief Commit up to available octets of an established binary frame.
 * @details Content-independent; caller routes the bounded prefix before committing it.
 *     No input memory is read. In DISCARD_BINARY the caller may drop the prefix instead.
 *     Never consumes bytes beyond frame_remaining. Zero available makes no progress.
 *     At completion clears frame length, remaining length and frame deadline, and returns TEXT.
 * @param[in,out] parser Context with a validated nonempty frame.
 * @param[in] available Number of already accepted or discarded octets available to commit.
 * @return Exact consumed count and MORE or FRAME_END; BLOCKED outside binary states,
 *     INVALID_ARG for invalid context. Rejection consumes nothing and changes nothing.
 * @note Caller must limit delivery to frame_remaining before calling, account for chunk
 *     offsets, preserve unaccepted data, and dispatch completion before processing trailing
 *     bytes. No storage, transport, event, timeout checking or fault policy is implemented here.
 */
esp8266_binary_result_t esp8266_parser_binary_commit(
    esp8266_parser_context_t *parser,
    size_t available
);

/**
 * @brief Irreversibly select exact discard for the remainder of an established frame.
 * @param[in,out] parser Validated nonempty binary frame; owner context only.
 * @return OK for BINARY or already DISCARD_BINARY, INVALID_ARG for NULL,
 *     INVALID_STATE otherwise. No consumption or deadline change.
 * @note Caller must record data loss and invalidate affected transport as appropriate.
 */
esp8266_status_t esp8266_parser_binary_discard(esp8266_parser_context_t *parser);

#if ESP8266_ENABLE_PASSIVE_RX
/** @brief Qualified passive IPD notification grammar (ESP-AT 2.2/2.3). */
typedef struct {
    uint32_t max_pending_length; /**< Inclusive reported count limit, not a frame limit. */
    esp8266_link_id_t max_link_id; /**< Inclusive link ID limit. */
    bool multiple; /**< Observed CIPMUX mode. */
} esp8266_pending_grammar_t;

/**
 * @brief Frame a passive +IPD notification with no payload on the wire.
 * @param[in,out] parser HEADER context with +IPD prefix retained.
 * @param[in] line Same writable, disjoint workspace as text_step.
 * @param[in] grammar Qualified passive mode; fixed throughout the notification.
 * @param[in] byte Next stream octet.
 * @return PENDING_DATA on validated CR/LF, with wire link ID and reported count.
 *     No binary frame is established. MORE consumes one octet; BLOCKED and INVALID_ARG
 *     consume none. Malformed or oversized input consumes the offending byte and enters LOST.
 * @note Dispatcher replaces the pending observation, never adds it. No endpoint metadata,
 *     transport policy or timing enforcement here. Completion clears the header deadline.
 */
esp8266_ipd_result_t esp8266_parser_pending_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_pending_grammar_t *grammar,
    uint8_t byte
);

/** @brief Qualified response authorization and grammar for a passive pull. */
typedef struct {
    uint32_t max_actual_length; /**< Positive bound <= requested length and INT32_MAX. */
    esp8266_link_id_t link_id; /**< From the admitted transaction, not the response. */
    bool remote_info; /**< Observed CIPDINFO mode. */
    bool response_expected; /**< Dispatcher permission for exactly one response. */
} esp8266_recvdata_grammar_t;

/**
 * @brief Frame a qualified +CIPRECVDATA response with a comma payload delimiter.
 * @param[in,out] parser HEADER context with +CIPRECVDATA prefix retained.
 * @param[in] line Same writable, disjoint workspace as text_step.
 * @param[in] grammar Qualified response grammar; fixed throughout this header.
 * @param[in] byte Next stream octet.
 * @return FRAME_START on final comma; exact actual length and transaction link ID.
 *     BINARY for nonzero length, TEXT for zero length (header deadline cleared).
 *     Borrowed remote IP span expires before next workspace write. MORE consumes one
 *     octet; BLOCKED/INVALID_ARG consume none; malformed/unauthorized input enters LOST.
 * @note Maximum retained header 77 octets. Caller must revoke authorization at FRAME_START,
 *     validate session/connection generation, reserve storage, and await terminal AT result.
 *     No UDP boundary, payload routing, semantic IP or successful transaction claim.
 *     Passive primitives are compiled only with PASSIVE_RX; prefix recognition
 *     remains available in all builds.
 */
esp8266_ipd_result_t esp8266_parser_recvdata_step(
    esp8266_parser_context_t *parser,
    const esp8266_buffer_t *line,
    const esp8266_recvdata_grammar_t *grammar,
    uint8_t byte
);

#endif

/**
 * @brief Arm one absolute frame deadline at the recognized HEADER prefix.
 * @param[in,out] parser Context in HEADER with no armed frame deadline.
 * @param[in] now Sampled modulo-32-bit clock.
 * @param[in] interval_ms Positive interval, at most ESP8266_INTERVAL_MAX.
 * @return OK, INVALID_ARG for invalid arguments, INVALID_STATE otherwise.
 * @note Call immediately on HEADER handoff; do not renew on progress or discard.
 *     Ordinary partial text lines are not covered by this frame deadline.
 *     The caller must enforce transaction deadlines separately.
 */
esp8266_status_t esp8266_parser_frame_arm(
    esp8266_parser_context_t *parser,
    esp8266_time_t now,
    uint32_t interval_ms
);

/**
 * @brief Check stream trust and an armed absolute frame deadline before consuming bytes.
 * @param[in,out] parser Initialized parser context.
 * @param[in] now Sampled modulo-32-bit clock; half-range service contract applies.
 * @param[in] stream_lost True for an untrusted RX batch, byte gap or backend fault.
 * @return OK if no failure observed; DATA_LOSS on newly observed loss, TIMEOUT on
 *     expiration, SYNC_LOST if already LOST, INVALID_ARG for NULL.
 * @note Loss wins over simultaneous expiration. Failures disarm the frame timer,
 *     preserve length counters for diagnosis and never consume bytes or restore TEXT.
 *     Caller discards untrusted bytes, invalidates session/transport, publishes root
 *     fault and completes affected transactions. Call before feeding retained/new RX
 *     and before further TX; this primitive never reads the port or samples a clock.
 */
esp8266_status_t esp8266_parser_guard(
    esp8266_parser_context_t *parser,
    esp8266_time_t now,
    bool stream_lost
);

/** @brief Qualified IPD grammar selection; unknown mode fails closed. */
typedef enum {
    ESP8266_DISPATCH_IPD_UNKNOWN = 0,
    ESP8266_DISPATCH_IPD_ACTIVE,
    ESP8266_DISPATCH_IPD_PASSIVE
} esp8266_dispatch_ipd_mode_t;

/** @brief Dispatcher permissions, fixed for each in-progress header. */
typedef struct {
    esp8266_ipd_grammar_t active;
#if ESP8266_ENABLE_PASSIVE_RX
    esp8266_pending_grammar_t passive;
    esp8266_recvdata_grammar_t recvdata;
#endif
    esp8266_time_t now;
    uint32_t frame_ms;
    size_t max_bytes;
    esp8266_dispatch_ipd_mode_t ipd_mode;
    bool prompt_expected;
    bool stream_lost;
} esp8266_dispatch_input_t;

/** @brief One dispatcher result. Views expire before workspace reuse. */
typedef struct {
    esp8266_ipd_result_t header; /**< Metadata on FRAME_START or PENDING_DATA. */
    esp8266_const_buffer_t bytes; /**< LINE or uncommitted PAYLOAD view. */
    size_t consumed; /**< Actual RX octets committed by this invocation. */
    esp8266_status_t status; /**< OK, NO_DATA or error. */
    esp8266_parse_kind_t kind; /**< Token or MORE. */
} esp8266_dispatch_result_t;

/**
 * @brief Guard and dispatch one text/header octet or bounded binary prefix.
 * @details Uses retained chunk_length/chunk_offset and workspace; never calls a port.
 *     On HEADER handoff arms one absolute deadline. Unknown grammar fails closed.
 *     Without NETWORK, data prefixes still enter HEADER, but dispatch rejects
 *     every subsequent header octet and never offers or discards binary data.
 *     Checks loss/deadline even with zero byte budget. PAYLOAD is a borrowed offer,
 *     not consumption; caller routes synchronously then commits accepted bytes.
 *     DISCARD consumes a bounded prefix directly; caller records transport loss.
 * @param[in,out] parser Initialized owner-context parser.
 * @param[in] workspace Valid disjoint line and RX chunk storage.
 * @param[in] input Qualified grammar/permissions and sampled clock, byte budget.
 * @return Result by value; dispatch each token before next call. Errors do not
 *     authorize TX or recovery. A newly lost stream retains diagnostic offsets;
 *     caller must discard untrusted RX, publish fault and invalidate session.
 * @note No UART I/O, callbacks, connection mutation or transaction completion.
 *     Caller must revoke prompt/recvdata permission after the matching token.
 *     Do not change grammar while a header is incomplete. Zero byte budget or
 *     exhausted chunk returns NO_DATA after guard. No asynchronous view retention.
 */
esp8266_dispatch_result_t esp8266_parser_dispatch(
    esp8266_parser_context_t *parser,
    const esp8266_workspace_t *workspace,
    const esp8266_dispatch_input_t *input
);

/**
 * @brief Commit accepted bytes from a preceding PAYLOAD offer.
 * @param[in,out] parser Same unchanged parser used for the offer.
 * @param[in] offer Most recent PAYLOAD result, not previously positively committed.
 * @param[in] accepted Accepted prefix, at most offered bytes; zero is backpressure.
 * @return Exact consumption and MORE/FRAME_END, or non-consuming rejection.
 * @note Only synchronous owner use; no other parser mutation between offer and commit.
 *     Zero acceptance leaves the offer unchanged; positive acceptance invalidates it.
 *     No time check after delivery (cannot undo accepted data). Guard before next step.
 *     Without NETWORK, offers cannot be committed.
 */
esp8266_binary_result_t esp8266_parser_dispatch_commit(
    esp8266_parser_context_t *parser,
    const esp8266_dispatch_result_t *offer,
    size_t accepted
);

#endif
