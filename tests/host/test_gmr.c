/** @file test_gmr.c
 * @brief T08C3A GMR candidate extraction and exact identity retention.
 */
#include "esp8266_gmr.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static esp8266_status_t line(esp8266_gmr_context_t *ctx, const char *s)
{
    const esp8266_const_buffer_t input = {(const uint8_t *)s, strlen(s)};
    return esp8266_gmr_line(ctx, &input);
}

static void begin(esp8266_gmr_context_t *ctx, uint8_t *storage, size_t capacity)
{
    const esp8266_buffer_t b = {storage, capacity};
    assert(esp8266_gmr_begin(ctx, &b) == ESP8266_OK);
    assert(ctx->phase == ESP8266_GMR_COLLECTING && !ctx->seen && !ctx->used);
    assert(ctx->info.family == ESP8266_FIRMWARE_UNKNOWN);
}

static void check_version(const esp8266_version_t *v, uint16_t a, uint16_t b,
                          uint16_t c, uint16_t d)
{
    assert(v->major == a && v->minor == b && v->patch == c && v->revision == d);
}

/* Synthetic examples: version numbers and suffixes are deliberately distinct. */
static const char *const fields[] = {
    "AT version:2.3.0.0-dev(test - ESP8266 - date)",
    "SDK version:v3.4-22-gtest",
    "compile time(test):Jul 11 2021 11:09:32",
    "Bin version:2.2.0(ESP8266_1MB)"
};

static void test_permutations(void)
{
    unsigned int cases = 0u;
    for (size_t a = 0u; a < 4u; ++a) {
        for (size_t b = 0u; b < 4u; ++b) {
            for (size_t c = 0u; c < 4u; ++c) {
                for (size_t d = 0u; d < 4u; ++d) {
                    if (a == b || a == c || a == d || b == c || b == d || c == d) {
                        continue;
                    }
                    const size_t order[] = {a, b, c, d};
                    for (unsigned int echo = 0u; echo < 2u; ++echo) {
                        uint8_t storage[256];
                        memset(storage, 0xa5, sizeof(storage));
                        esp8266_gmr_context_t ctx = {0};
                        begin(&ctx, storage, sizeof(storage));
                        if (echo) {
                            assert(line(&ctx, "AT+GMR") == ESP8266_PENDING);
                        }
                        assert(line(&ctx, "") == ESP8266_PENDING);
                        size_t expected = 0u;
                        for (size_t i = 0u; i < 4u; ++i) {
                            const char *s = fields[order[i]];
                            const size_t n = strlen(s);
                            assert(line(&ctx, s) == ESP8266_PENDING);
                            assert(ctx.info.family == ESP8266_FIRMWARE_UNKNOWN);
                            assert(memcmp(storage + expected, s, n) == 0);
                            assert(storage[expected + n] == (uint8_t)'\r');
                            assert(storage[expected + n + 1u] == (uint8_t)'\n');
                            expected += n + 2u;
                            assert(ctx.used == expected && storage[expected] == UINT8_C(0xa5));
                        }
                        assert(line(&ctx, "OK") == ESP8266_OK);
                        assert(ctx.phase == ESP8266_GMR_DONE && ctx.used == expected);
                        assert(ctx.info.family == ESP8266_FIRMWARE_ESP_AT && ctx.esp8266_marker);
                        assert(ctx.info.at_version_valid && ctx.info.sdk_version_valid &&
                               ctx.info.binary_version_valid);
                        check_version(&ctx.info.at_version, 2u, 3u, 0u, 0u);
                        check_version(&ctx.info.sdk_version, 3u, 4u, 0u, 0u);
                        check_version(&ctx.info.binary_version, 2u, 2u, 0u, 0u);
                        assert(line(&ctx, "OK") == ESP8266_ERROR_INVALID_STATE);
                        ++cases;
                    }
                }
            }
        }
    }
    printf("PASS: %u GMR field order/echo cases\n", cases);
}

static void test_version_boundaries(void)
{
    const char *const valid[] = {
        "AT version:0.0.0", "AT version:65535.65535.65535.65535",
        "AT version:1.2.3.4-test", "AT version:1.2.3(foo)",
        "SDK version:v3.4", "SDK version:1.2.3.4", "Bin version:2.2.0"
    };
    const char *const invalid[] = {
        "AT version:", "AT version:1.2", "AT version:1..3",
        "AT version:1.2.3.", "AT version:1.2.3.4.5",
        "AT version:65536.0.0", "AT version:000000.0.0",
        "AT version:-1.2.3", "AT version:1.2.3x", "AT version:1.2.3-",
        "SDK version:v", "SDK version:3", "SDK version:v3.65536",
        "Bin version:1.2", "compile time", "compile time:",
        "compile time():x", "compile time(x:x", "compile time(x)x",
        "ERROR", "ready", "busy p...", "unrecognized", "OK"
    };
    uint8_t storage[128];
    esp8266_gmr_context_t ctx = {0};
    for (size_t i = 0u; i < sizeof(valid) / sizeof(valid[0]); ++i) {
        begin(&ctx, storage, sizeof(storage));
        assert(line(&ctx, valid[i]) == ESP8266_PENDING);
    }
    begin(&ctx, storage, sizeof(storage));
    assert(line(&ctx, valid[1]) == ESP8266_PENDING);
    check_version(&ctx.info.at_version, UINT16_MAX, UINT16_MAX, UINT16_MAX, UINT16_MAX);
    for (size_t i = 0u; i < sizeof(invalid) / sizeof(invalid[0]); ++i) {
        memset(storage, 0xa5, sizeof(storage));
        begin(&ctx, storage, sizeof(storage));
        assert(line(&ctx, invalid[i]) == ESP8266_ERROR_PROTOCOL);
        assert(ctx.phase == ESP8266_GMR_FAILED && !ctx.used && !ctx.seen);
        for (size_t j = 0u; j < sizeof(storage); ++j) {
            assert(storage[j] == UINT8_C(0xa5));
        }
        assert(line(&ctx, fields[0]) == ESP8266_ERROR_INVALID_STATE);
    }
    const uint8_t non_ascii[] = {'A', 0x80u};
    const esp8266_const_buffer_t input = {non_ascii, sizeof(non_ascii)};
    begin(&ctx, storage, sizeof(storage));
    assert(esp8266_gmr_line(&ctx, &input) == ESP8266_ERROR_PROTOCOL);
}

static void test_identity_boundaries(void)
{
    uint8_t storage[256];
    esp8266_gmr_context_t ctx = {0};
    const size_t n = strlen(fields[0]) + 2u;
    for (size_t capacity = 1u; capacity <= n + 1u; ++capacity) {
        memset(storage, 0xa5, sizeof(storage));
        begin(&ctx, storage, capacity);
        const esp8266_status_t expected = capacity < n ?
            ESP8266_ERROR_BUFFER_OVERFLOW : ESP8266_PENDING;
        assert(line(&ctx, fields[0]) == expected);
        if (capacity < n) {
            assert(!ctx.used && !ctx.info.at_version_valid && !ctx.seen);
            for (size_t i = 0u; i < sizeof(storage); ++i) {
                assert(storage[i] == UINT8_C(0xa5));
            }
        } else {
            assert(ctx.used == n && storage[n] == UINT8_C(0xa5));
        }
    }
    for (size_t i = 0u; i < 4u; ++i) {
        begin(&ctx, storage, sizeof(storage));
        assert(line(&ctx, fields[i]) == ESP8266_PENDING);
        const size_t used = ctx.used;
        uint8_t before[256];
        memcpy(before, storage, sizeof(before));
        assert(line(&ctx, fields[i]) == ESP8266_ERROR_PROTOCOL);
        assert(ctx.used == used && memcmp(before, storage, sizeof(before)) == 0);
    }
    begin(&ctx, storage, sizeof(storage));
    assert(line(&ctx, "AT+GMR") == ESP8266_PENDING);
    assert(line(&ctx, "AT+GMR") == ESP8266_ERROR_PROTOCOL);
    begin(&ctx, storage, sizeof(storage));
    assert(line(&ctx, fields[0]) == ESP8266_PENDING);
    assert(line(&ctx, "AT+GMR") == ESP8266_ERROR_PROTOCOL);
}

static void test_family_evidence(void)
{
    uint8_t storage[256];
    esp8266_gmr_context_t ctx = {0};
    const char *const at[] = {
        "AT version:2.3.0.0(test - ESP8266 - date)",
        "AT version:2.3.0.0(test - ESP32 - date)",
        "AT version:2.3.0.0(test - ESP82660 - date)",
        "AT version:2.3.0.0(ESP8266)",
        "AT version:1.7.4.0"
    };
    for (size_t a = 0u; a < sizeof(at) / sizeof(at[0]); ++a) {
        for (unsigned int bin = 0u; bin < 2u; ++bin) {
            begin(&ctx, storage, sizeof(storage));
            assert(line(&ctx, at[a]) == ESP8266_PENDING);
            assert(line(&ctx, fields[1]) == ESP8266_PENDING);
            assert(line(&ctx, fields[2]) == ESP8266_PENDING);
            if (bin) {
                assert(line(&ctx, fields[3]) == ESP8266_PENDING);
            }
            assert(line(&ctx, "OK") == ESP8266_OK);
            assert(ctx.info.family == (a == 0u && bin ?
                ESP8266_FIRMWARE_ESP_AT : ESP8266_FIRMWARE_UNKNOWN));
            assert(ctx.info.binary_version_valid == (bin != 0u));
        }
    }
    for (unsigned int mask = 0u; mask < 7u; ++mask) {
        begin(&ctx, storage, sizeof(storage));
        for (unsigned int i = 0u; i < 3u; ++i) {
            if (mask & (1u << i)) {
                assert(line(&ctx, fields[i]) == ESP8266_PENDING);
            }
        }
        assert(line(&ctx, "OK") == ESP8266_ERROR_PROTOCOL);
    }
}

int main(void)
{
    esp8266_gmr_context_t ctx = {0};
    uint8_t storage[16];
    const esp8266_buffer_t b = {storage, sizeof(storage)};
    const esp8266_const_buffer_t empty = {NULL, 0u};
    assert(esp8266_gmr_begin(NULL, &b) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_gmr_begin(&ctx, NULL) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_gmr_line(NULL, &empty) == ESP8266_ERROR_INVALID_ARG);
    assert(esp8266_gmr_line(&ctx, &empty) == ESP8266_ERROR_INVALID_STATE);
    test_permutations();
    test_version_boundaries();
    test_identity_boundaries();
    test_family_evidence();
    puts("PASS T08C3A: version, transcript, family and rejection guards");
    return 0;
}
