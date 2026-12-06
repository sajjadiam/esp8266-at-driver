#include "parser_partition.h"
#include <stdio.h>

int main(void)
{
    static const char *const streams[] = {
        "\r\nOK\r\n>\r\n+IPD,8:OK\r\nERR!\r\nOK\r\n",
        "+IPD,0:+IPD,3:abc\r\nERROR\r\n",
        "+CIPRECVDATA:4,ABCD\r\nOK\r\n",
        "+IPD,4294967296:OK\r\n",
        "+IPD,7\r\nOK\r\n", "+IPD,5:abc", "+IPD,",
        "+IPD,1,7\r\n+CIPRECVDATA:2,AB\r\nOK\r\n",
        "+IPD,1,2,\"2001:db8::1\",443:AB",
        "+CIPRECVDATA:2,\"192.0.2.1\",80,AB",
        "\r\n>\r\n>\r\n", "OK\rX", "\n", ""
    };
    for (size_t i = 0u; i < sizeof(streams) / sizeof(streams[0]); ++i) {
        for (size_t split = 1u; split <= 64u; ++split) {
            for (unsigned int mode = 0u; mode < 8u; ++mode) {
                esp8266_test_compare((const uint8_t *)streams[i], strlen(streams[i]),
                                     split, mode);
            }
        }
    }
    uint8_t wire[280] = "+IPD,256:";
    for (size_t i = 0u; i < 256u; ++i) { wire[9u + i] = (uint8_t)i; }
    memcpy(wire + 265u, "\r\nOK\r\n", 6u);
    for (size_t split = 1u; split <= 64u; ++split) {
        esp8266_test_compare(wire, 271u, split, 0u);
    }
    puts("P09 partition PASS (7232 comparisons)");
    return 0;
}
