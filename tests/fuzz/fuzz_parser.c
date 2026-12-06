#include "../host/parser_partition.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size);

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size > 1024u) { return 0; }
    const size_t split = size ? (size_t)(data[0] % 64u) + 1u : 1u;
    const unsigned int mode = size ? (unsigned int)(data[size - 1u] & 7u) : 0u;
    esp8266_test_compare(data, size, split, mode);
    return 0;
}
