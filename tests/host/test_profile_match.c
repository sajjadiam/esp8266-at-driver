/** @file test_profile_match.c
 * @brief T08C4 exact identity matching; synthetic descriptors are not real profiles.
 */
#include "esp8266_recovery.h"
#include "esp8266_gmr.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static const char identity[] =
    "AT version:1.7.0.0(test - ESP8266 - date)\r\n"
    "SDK version:v3.4-22-gtest\r\n"
    "compile time(test):Jul 11 2021 11:09:32\r\n"
    "Bin version:2.3.0.0(ESP8266_1MB)\r\n";
static const uint32_t base = ESP8266_FW_BASE_AT | ESP8266_FW_VERSION_QUERY |
    ESP8266_FW_NORMAL_MODE;
static const esp8266_port_t port = {0};

typedef struct {
    esp8266_handle_t h;
    uint8_t bytes[256];
    esp8266_profile_t p[2];
    const esp8266_profile_t *registry[2];
} fixture_t;

static void setup(fixture_t *f, unsigned int owner, esp8266_time_t now)
{
    *f = (fixture_t){0};
    esp8266_handle_t *h = &f->h;
    h->port = &port;
    h->state = owner == 0u ? ESP8266_STATE_PROBING : ESP8266_STATE_RECOVERING;
    h->start_phase = owner == 2u ? ESP8266_START_FINISHED : ESP8266_START_ACTIVE;
    h->start_deadline_ms = now + 20u;
    h->recovery.deadline_ms = now + 20u;
    h->recovery.deadline_valid = owner == 2u;
    h->config.attach_mode = owner == 0u ? ESP8266_ATTACH_CLEAN_SESSION :
        ESP8266_ATTACH_CONTROLLED_RESET;
    if (owner != 0u) {
        h->recovery.physical_phase = ESP8266_PHYSICAL_DONE;
        h->recovery.boot_phase = ESP8266_BOOT_QUALIFIED;
    }
    if (owner == 2u) {
        h->session_id = 9u;
        h->fault = (esp8266_fault_info_t){.latched = true, .valid = true,
            .status = ESP8266_ERROR_DATA_LOSS, .session_id = 9u};
    }
    h->recovery.at_probe_phase = ESP8266_AT_PROBE_DONE;
    h->recovery.at_probe_offset = 4u;
    h->recovery.gmr_probe_phase = ESP8266_AT_PROBE_DONE;
    h->recovery.gmr_probe_offset = 8u;
    h->config.workspace.command = (esp8266_buffer_t){f->bytes, sizeof(f->bytes)};
    assert(esp8266_gmr_begin(&h->recovery.gmr, &h->config.workspace.command) == ESP8266_OK);
    const char *p = identity;
    while (*p) {
        const char *e = strstr(p, "\r\n");
        assert(e != NULL);
        const esp8266_const_buffer_t line = {(const uint8_t *)p, (size_t)(e - p)};
        assert(esp8266_gmr_line(&h->recovery.gmr, &line) == ESP8266_PENDING);
        p = e + 2;
    }
    const esp8266_const_buffer_t ok = {(const uint8_t *)"OK", 2u};
    assert(esp8266_gmr_line(&h->recovery.gmr, &ok) == ESP8266_OK);
    f->p[0] = (esp8266_profile_t){
        .limits = {.max_command_length = 256u},
        .version = {2u, 3u, 0u, 0u},
        .identity = {(const uint8_t *)identity, sizeof(identity) - 1u},
        .capabilities = {.known = base | ESP8266_FW_TCP_CLIENT | ESP8266_FW_TLS_SERVER,
                         .supported = base | ESP8266_FW_TCP_CLIENT},
        .family = ESP8266_FIRMWARE_ESP_AT,
        .grammar = ESP8266_GRAMMAR_ESP_AT_2_3
    };
    f->p[1] = f->p[0];
    f->registry[0] = &f->p[0];
    f->registry[1] = &f->p[1];
    h->config.profile_registry = (esp8266_profile_registry_t){f->registry, 1u};
}

static void check(fixture_t *f, esp8266_time_t now, esp8266_status_t expected,
                  const esp8266_profile_t *profile)
{
    unsigned char before[sizeof(f->h)];
    uint8_t bytes[sizeof(f->bytes)];
    memcpy(before, &f->h, sizeof(before));
    memcpy(bytes, f->bytes, sizeof(bytes));
    esp8266_profile_candidate_t candidate;
    unsigned char prior[sizeof(candidate)];
    memset(&candidate, 0xa5, sizeof(candidate));
    memcpy(prior, &candidate, sizeof(prior));
    assert(esp8266_bootstrap_profile_match(&f->h, now, &candidate) == expected);
    assert(memcmp(before, &f->h, sizeof(before)) == 0);
    assert(memcmp(bytes, f->bytes, sizeof(bytes)) == 0);
    if (expected == ESP8266_OK) {
        assert(candidate.profile == profile);
        assert(candidate.observed.known == base && candidate.observed.supported == base);
        assert(!f->h.synchronized && !f->h.profile);
    } else {
        assert(memcmp(prior, &candidate, sizeof(prior)) == 0);
    }
}

#define EXPECT_23 (ESP8266_ENABLE_PROFILE_ESP_AT_2_3 ? ESP8266_OK : ESP8266_ERROR_INVALID_CONFIG)
#define EXPECT_22 (ESP8266_ENABLE_PROFILE_ESP_AT_2_2 ? ESP8266_OK : ESP8266_ERROR_INVALID_CONFIG)

static void test_policy(void)
{
    for (unsigned int owner = 0u; owner < 3u; ++owner) {
        for (unsigned int wrap = 0u; wrap < 2u; ++wrap) {
            for (unsigned int selection = 0u; selection < 4u; ++selection) {
                fixture_t f;
                const esp8266_time_t now = wrap ? UINT32_MAX - 4u : 7u;
                setup(&f, owner, now);
                f.h.config.profile = (esp8266_profile_selection_t)selection;
                const esp8266_status_t expected =
                    selection == ESP8266_PROFILE_AUTO || selection == ESP8266_PROFILE_ESP_AT ?
                    EXPECT_23 : ESP8266_ERROR_UNSUPPORTED;
                check(&f, now + 19u, expected, &f.p[0]);
                check(&f, now + 20u, ESP8266_ERROR_TIMEOUT, NULL);
            }
        }
    }
}

static void test_matching(void)
{
    fixture_t f;
    setup(&f, 0u, 0u);
    f.h.config.profile_registry = (esp8266_profile_registry_t){0};
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);

    setup(&f, 0u, 0u);
    f.bytes[0] ^= 1u;
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);

    setup(&f, 0u, 0u);
    --f.p[0].identity.length;
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);

    setup(&f, 0u, 0u);
    f.h.config.profile_registry.count = 2u;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);
    f.registry[1] = &f.p[0];
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);
    f.registry[1] = NULL;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.p[0].version = f.h.recovery.gmr.info.at_version;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.p[0].grammar = ESP8266_GRAMMAR_ESP_AT_2_2;
    check(&f, 0u, EXPECT_22, &f.p[0]);
    f.p[0].grammar = ESP8266_GRAMMAR_CUSTOM;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.p[0].family = ESP8266_FIRMWARE_CUSTOM;
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);
    f.h.config.profile = ESP8266_PROFILE_CUSTOM;
    check(&f, 0u, ESP8266_ENABLE_CUSTOM_PROFILE ? EXPECT_23 : ESP8266_ERROR_UNSUPPORTED, &f.p[0]);

    setup(&f, 0u, 0u);
    f.p[0].capabilities.supported &= ~ESP8266_FW_NORMAL_MODE;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);
    f.p[0].capabilities.supported = base;
    f.p[0].capabilities.known = 0u;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.p[0].limits.max_command_length = 7u;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.h.config.features = UINT32_MAX;
    check(&f, 0u, ESP8266_ERROR_INVALID_CONFIG, NULL);

    setup(&f, 0u, 0u);
    f.h.recovery.gmr.info.family = ESP8266_FIRMWARE_UNKNOWN;
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);
    f.h.recovery.gmr.info.family = ESP8266_FIRMWARE_ESP_AT;
    f.h.recovery.gmr.info.binary_version_valid = false;
    check(&f, 0u, ESP8266_ERROR_UNSUPPORTED, NULL);
}

static void test_admission(void)
{
    fixture_t f;
    esp8266_profile_candidate_t out = {0};
    assert(esp8266_bootstrap_profile_match(NULL, 0u, &out) == ESP8266_ERROR_INVALID_ARG);
    setup(&f, 0u, 0u);
    assert(esp8266_bootstrap_profile_match(&f.h, 0u, NULL) == ESP8266_ERROR_INVALID_ARG);
    f.h.state = ESP8266_STATE_UNINITIALIZED;
    check(&f, 0u, ESP8266_ERROR_NOT_INITIALIZED, NULL);
    setup(&f, 0u, 0u);
    f.h.recovery.gmr_probe_phase = ESP8266_AT_PROBE_WAIT;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
    setup(&f, 1u, 0u);
    f.h.recovery.boot_phase = ESP8266_BOOT_WAIT;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
    setup(&f, 2u, 0u);
    f.h.recovery.deadline_valid = false;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
    setup(&f, 0u, 0u);
    f.h.terminal.state = ESP8266_MAILBOX_PENDING;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
    setup(&f, 0u, 0u);
    f.h.recovery.gmr.used = sizeof(f.bytes) + 1u;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
    setup(&f, 0u, 0u);
    f.h.parser.state = ESP8266_PARSER_LOST;
    check(&f, 0u, ESP8266_ERROR_INVALID_STATE, NULL);
}

int main(void)
{
    test_policy();
    test_matching();
    test_admission();
    puts("PASS T08C4: exact identity, policy, ambiguity, evidence and lifecycle");
    return 0;
}
