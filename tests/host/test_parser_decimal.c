#include "esp8266_parser.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    const uint32_t limits[] = {0u, 1u, 9u, 10u, 255u, 65535u, UINT32_MAX};
    for (size_t i = 0u; i < sizeof(limits) / sizeof(limits[0]); ++i) {
        const uint32_t m = limits[i];
        const uint32_t values[] = {0u, 1u, m / 10u, m / 10u + 1u, m, UINT32_MAX};
        for (size_t j = 0u; j < sizeof(values) / sizeof(values[0]); ++j) {
            for (unsigned b = 0u; b < 256u; ++b) {
                uint32_t v = values[j];
                esp8266_decimal_result_t r = esp8266_parser_decimal_step(&v, m, (uint8_t)b);
                if (b < 48u || b > 57u) {
                    assert(r == ESP8266_DECIMAL_INVALID && v == values[j]);
                } else {
                    const uint64_t expected = (uint64_t)values[j] * 10u + (b - 48u);
                    if (expected > m) {
                        assert(r == ESP8266_DECIMAL_OVERFLOW && v == values[j]);
                    } else {
                        assert(r == ESP8266_DECIMAL_OK && v == expected);
                    }
                }
            }
        }
    }
    uint32_t v = 0u;
    const char digits[] = "4294967295";
    for (size_t i = 0u; i < sizeof(digits) - 1u; ++i) {
        assert(esp8266_parser_decimal_step(&v, UINT32_MAX, (uint8_t)digits[i]) ==
               ESP8266_DECIMAL_OK);
    }
    assert(v == UINT32_MAX);
    assert(esp8266_parser_decimal_step(&v, UINT32_MAX, 48u) == ESP8266_DECIMAL_OVERFLOW);
    assert(v == UINT32_MAX);
    assert(esp8266_parser_decimal_step(NULL, 10u, 48u) == ESP8266_DECIMAL_INVALID);
    puts("PASS: 10752 decimal cases and UINT32_MAX sequence");
    return 0;
}
