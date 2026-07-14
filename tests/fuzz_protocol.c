#include "protocol.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_FUZZ_CASES 10000000UL

static uint32_t random_state = 0x1281b123U;

static uint32_t next_random(void)
{
    uint32_t value = random_state;

    value ^= value << 13U;
    value ^= value >> 17U;
    value ^= value << 5U;
    random_state = value;
    return value;
}

static size_t parse_case_count(const char *text)
{
    char *end = NULL;
    unsigned long value;

    errno = 0;
    value = strtoul(text, &end, 10);
    if (errno != 0 || end == text || *end != '\0' ||
        value == 0UL || value > MAX_FUZZ_CASES) {
        fprintf(stderr, "invalid fuzz case count: %s\n", text);
        exit(EXIT_FAILURE);
    }
    return (size_t)value;
}

static void fill_random(uint8_t *buffer, size_t length)
{
    for (size_t index = 0U; index < length; index++) {
        buffer[index] = (uint8_t)next_random();
    }
}

static int fuzz_one_case(void)
{
    static const Im1281bMeasurement sentinel = {
        11.0f, 22.0f, 33.0f, 44.0f, 55.0f, 66.0f, 77.0f
    };
    uint8_t input[IM1281B_MAX_FRAME_SIZE];
    uint8_t output[IM1281B_MAX_FRAME_SIZE];
    Im1281bMeasurement measurement = sentinel;
    Im1281bFrameAssembler assembler;
    Im1281bProtocolStatus status;
    size_t length = (size_t)(next_random() % (sizeof(input) + 1U));
    size_t output_length = 0U;
    uint8_t exception_code = 0U;
    uint8_t function = (next_random() & 1U) != 0U
        ? IM1281B_READ_FUNCTION : IM1281B_CLEAR_FUNCTION;

    fill_random(input, length);
    (void)im1281b_modbus_crc16(input, length);

    status = im1281b_parse_measurement_response(
        input, length, &measurement, &exception_code);
    if (status != IM1281B_PROTOCOL_OK &&
        memcmp(&measurement, &sentinel, sizeof(measurement)) != 0) {
        fputs("invalid measurement frame changed output\n", stderr);
        return -1;
    }
    (void)im1281b_parse_clear_energy_response(
        input, length, &exception_code);

    im1281b_frame_assembler_init(&assembler, function);
    for (size_t offset = 0U; offset < length;) {
        size_t remaining = length - offset;
        size_t chunk = 1U + (size_t)(next_random() % 31U);

        if (chunk > remaining) {
            chunk = remaining;
        }
        im1281b_frame_assembler_feed(&assembler, &input[offset], chunk);
        (void)im1281b_frame_assembler_next(
            &assembler, output, sizeof(output), &output_length);
        offset += chunk;
    }
    return 0;
}

int main(int argc, char **argv)
{
    size_t case_count = argc > 1 ? parse_case_count(argv[1]) : 100000U;

    for (size_t index = 0U; index < case_count; index++) {
        if (fuzz_one_case() != 0) {
            fprintf(stderr, "protocol fuzz failed at case %zu\n", index);
            return EXIT_FAILURE;
        }
    }
    printf("protocol fuzz passed: %zu cases\n", case_count);
    return EXIT_SUCCESS;
}
