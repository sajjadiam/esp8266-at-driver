/** @file test_server_state.c
 * @brief Internal listener state model; synthetic terminal evidence only.
 */
#include "esp8266_server_state.h"
#include <assert.h>
#include <stdio.h>

#if ESP8266_ENABLE_TCP_SERVER
#define SPAN(text) {(const uint8_t *)(text), sizeof(text) - 1u}
static const esp8266_server_plan_t plan = {0};

static esp8266_transaction_result_t result(
    esp8266_transaction_id_t id, esp8266_status_t status, esp8266_outcome_t outcome)
{
    return (esp8266_transaction_result_t){
        .session_id = 7u, .transaction_id = id, .status = status, .outcome = outcome
    };
}

static void bind(esp8266_server_state_t *s, esp8266_transaction_id_t id)
{
    assert(esp8266_server_bind(s, 7u, id) == ESP8266_OK);
    assert(esp8266_server_next(s, &plan) == NULL);
}

static void finish(esp8266_server_state_t *s, esp8266_transaction_id_t id)
{
    const esp8266_transaction_result_t r = result(id, ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED);
    assert(esp8266_server_finish(s, &r) == ESP8266_OK);
    assert(esp8266_server_finish(s, &r) == ESP8266_ERROR_NO_DATA);
}

static esp8266_server_state_t query(void)
{
    esp8266_server_state_t s = {0};
    assert(esp8266_server_begin(&s, 7u) == ESP8266_OK);
    assert(esp8266_server_begin(&s, 7u) == ESP8266_ERROR_INVALID_STATE);
    assert(esp8266_server_next(&s, &plan) == &plan.query);
    bind(&s, 1u);
    return s;
}

static void absent(esp8266_server_state_t *s)
{
    const esp8266_const_buffer_t line = SPAN("+CIPSERVER:0");
    assert(esp8266_server_line(s, 7u, 1u, &line) == ESP8266_OK);
    finish(s, 1u);
    assert(s->listener == ESP8266_LISTENER_ABSENT);
    assert(!s->inbound_owned);
    assert(esp8266_server_next(s, &plan) == &plan.limit);
}

static esp8266_server_state_t at_phase(esp8266_server_phase_t phase)
{
    esp8266_server_state_t s = query();
    if (phase == ESP8266_SERVER_QUERY) {
        return s;
    }
    absent(&s);
    bind(&s, 2u);
    if (phase == ESP8266_SERVER_LIMIT) {
        return s;
    }
    finish(&s, 2u);
    assert(s.limit_confirmed);
    assert(esp8266_server_next(&s, &plan) == &plan.start);
    bind(&s, 3u);
    assert(s.inbound_owned && s.listener == ESP8266_LISTENER_POSSIBLE);
    if (phase == ESP8266_SERVER_START) {
        return s;
    }
    finish(&s, 3u);
    assert(s.listener == ESP8266_LISTENER_ACTIVE);
    assert(esp8266_server_next(&s, &plan) == &plan.timeout);
    bind(&s, 4u);
    if (phase == ESP8266_SERVER_TIMEOUT) {
        return s;
    }
    finish(&s, 4u);
    assert(s.phase == ESP8266_SERVER_LISTENING && s.timeout_confirmed);
    if (phase == ESP8266_SERVER_LISTENING) {
        return s;
    }
    assert(esp8266_server_request_stop(&s) == ESP8266_OK);
    assert(esp8266_server_next(&s, &plan) == &plan.stop);
    bind(&s, 5u);
    return s;
}

static void test_lifecycle(void)
{
    esp8266_server_state_t s = at_phase(ESP8266_SERVER_STOP);
    finish(&s, 5u);
    assert(s.phase == ESP8266_SERVER_STOPPED);
    assert(s.listener == ESP8266_LISTENER_ABSENT && s.inbound_owned);
    assert(esp8266_server_next(&s, &plan) == NULL);
    assert(esp8266_server_begin(&s, 7u) == ESP8266_ERROR_INVALID_STATE);
    assert(esp8266_server_request_stop(&s) == ESP8266_ERROR_INVALID_STATE);
}

static void test_query(void)
{
    const esp8266_const_buffer_t lines[] = {
        SPAN("+CIPSERVER:1"), SPAN("+CIPSERVER:1,80,\"TCP\""),
        SPAN("+CIPSERVER:0,80"), SPAN("+CIPSERVER:"),
        SPAN("+CIPSERVER:00"), SPAN("+CIPSERVER:2"),
        SPAN("+CIPSERVER:0\r"), SPAN("+OTHER:0")
    };
    for (size_t i = 0u; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        esp8266_server_state_t s = query();
        const esp8266_status_t expected = i < 2u ? ESP8266_OK :
            (i == 7u ? ESP8266_ERROR_NO_DATA : ESP8266_ERROR_PROTOCOL);
        assert(esp8266_server_line(&s, 7u, 1u, &lines[i]) == expected);
        finish(&s, 1u);
        assert(s.phase == ESP8266_SERVER_BLOCKED);
        assert(!s.inbound_owned && esp8266_server_next(&s, &plan) == NULL);
    }
    const esp8266_const_buffer_t line = SPAN("+CIPSERVER:0");
    esp8266_server_state_t s = query();
    assert(esp8266_server_line(&s, 7u, 1u, &line) == ESP8266_OK);
    assert(esp8266_server_line(&s, 7u, 1u, &line) == ESP8266_ERROR_PROTOCOL);
    finish(&s, 1u);
    assert(s.phase == ESP8266_SERVER_BLOCKED);
    s = query();
    assert(esp8266_server_line(&s, 7u, 1u, &line) == ESP8266_OK);
    esp8266_transaction_result_t r = result(1u, ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED);
    r.response_truncated = true;
    assert(esp8266_server_finish(&s, &r) == ESP8266_OK);
    assert(s.phase == ESP8266_SERVER_BLOCKED);
}

static void test_failures(void)
{
    const esp8266_server_phase_t phases[] = {
        ESP8266_SERVER_QUERY, ESP8266_SERVER_LIMIT, ESP8266_SERVER_START,
        ESP8266_SERVER_TIMEOUT, ESP8266_SERVER_STOP
    };
    const esp8266_outcome_t outcomes[] = {
        ESP8266_OUTCOME_UNKNOWN, ESP8266_OUTCOME_NOT_EXECUTED,
        ESP8266_OUTCOME_FAILED, ESP8266_OUTCOME_SUCCEEDED
    };
    for (size_t i = 0u; i < sizeof(phases) / sizeof(phases[0]); ++i) {
        for (size_t j = 0u; j < sizeof(outcomes) / sizeof(outcomes[0]); ++j) {
            esp8266_server_state_t s = at_phase(phases[i]);
            const esp8266_transaction_result_t r =
                result(s.active_id, ESP8266_ERROR_TIMEOUT, outcomes[j]);
            assert(esp8266_server_finish(&s, &r) == ESP8266_OK);
            assert(s.phase == (i < 2u ? ESP8266_SERVER_BLOCKED : ESP8266_SERVER_UNKNOWN));
            assert(s.inbound_owned == (i >= 2u));
            assert(esp8266_server_next(&s, &plan) == NULL);
        }
    }
}

static void test_identity(void)
{
    esp8266_server_state_t s = query();
    const esp8266_const_buffer_t line = SPAN("+CIPSERVER:0");
    assert(esp8266_server_line(&s, 8u, 1u, &line) == ESP8266_ERROR_NO_DATA);
    assert(esp8266_server_line(&s, 7u, 2u, &line) == ESP8266_ERROR_NO_DATA);
    esp8266_transaction_result_t r = result(2u, ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED);
    assert(esp8266_server_finish(&s, &r) == ESP8266_ERROR_NO_DATA);
    r.transaction_id = 1u;
    r.session_id = 8u;
    assert(esp8266_server_finish(&s, &r) == ESP8266_ERROR_NO_DATA);
    assert(s.active_id == 1u && s.evidence == ESP8266_SERVER_EVIDENCE_NONE);
    absent(&s);
    assert(esp8266_server_bind(&s, 7u, 1u) == ESP8266_ERROR_INVALID_STATE);
    assert(esp8266_server_bind(&s, 8u, 2u) == ESP8266_ERROR_INVALID_STATE);
    s = at_phase(ESP8266_SERVER_START);
    r = result(3u, ESP8266_OK, ESP8266_OUTCOME_SUCCEEDED);
    esp8266_server_invalidate(&s);
    assert(s.inbound_owned && !s.limit_confirmed && !s.timeout_confirmed);
    assert(s.phase == ESP8266_SERVER_UNKNOWN);
    assert(esp8266_server_finish(&s, &r) == ESP8266_ERROR_NO_DATA);
}
#endif

int main(void)
{
#if ESP8266_ENABLE_TCP_SERVER
    test_lifecycle();
    test_query();
    test_failures();
    test_identity();
    puts("PASS (server state)");
#else
    puts("PASS (server state excluded)");
#endif
    return 0;
}
