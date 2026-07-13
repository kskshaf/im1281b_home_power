#include "protocol.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: expectation failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        failures++; \
    } \
} while (0)

static void set_u32_be(uint8_t *target, uint32_t value)
{
    target[0] = (uint8_t)(value >> 24U);
    target[1] = (uint8_t)(value >> 16U);
    target[2] = (uint8_t)(value >> 8U);
    target[3] = (uint8_t)value;
}

static void set_crc(uint8_t *frame, size_t length)
{
    uint16_t crc = im1281b_modbus_crc16(frame, length - 2U);

    frame[length - 2U] = (uint8_t)(crc & 0xffU);
    frame[length - 1U] = (uint8_t)(crc >> 8U);
}

static void make_measurement_frame(uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE])
{
    memset(frame, 0, IM1281B_MEASUREMENT_RESPONSE_SIZE);
    frame[0] = IM1281B_SLAVE_ADDRESS;
    frame[1] = IM1281B_READ_FUNCTION;
    frame[2] = IM1281B_MEASUREMENT_BYTE_COUNT;
    set_u32_be(&frame[3], 2300000U);
    set_u32_be(&frame[7], 1234U);
    set_u32_be(&frame[11], 456789U);
    set_u32_be(&frame[15], 12345678U);
    set_u32_be(&frame[19], 987U);
    set_u32_be(&frame[23], 0U);
    set_u32_be(&frame[27], 3650U);
    set_u32_be(&frame[31], 5000U);
    set_crc(frame, IM1281B_MEASUREMENT_RESPONSE_SIZE);
}

static int measurement_equal(const Im1281bMeasurement *left,
                             const Im1281bMeasurement *right)
{
    return left->voltage == right->voltage &&
           left->current == right->current &&
           left->power == right->power &&
           left->energy == right->energy &&
           left->power_factor == right->power_factor &&
           left->temperature == right->temperature &&
           left->frequency == right->frequency;
}

static void test_commands_and_crc(void)
{
    static const uint8_t expected_query[] = {
        0x01, 0x03, 0x00, 0x48, 0x00, 0x08, 0xc4, 0x1a
    };
    static const uint8_t expected_clear[] = {
        0x01, 0x10, 0x00, 0x4b, 0x00, 0x02, 0x04,
        0x00, 0x00, 0x00, 0x00, 0xb6, 0x2c
    };
    const uint8_t *command;
    size_t length;

    command = im1281b_query_command(&length);
    EXPECT(length == sizeof(expected_query));
    EXPECT(memcmp(command, expected_query, sizeof(expected_query)) == 0);
    EXPECT(im1281b_modbus_crc16(command, 6U) == 0x1ac4U);
    EXPECT(command[6] == 0xc4U && command[7] == 0x1aU);

    command = im1281b_clear_energy_command(&length);
    EXPECT(length == sizeof(expected_clear));
    EXPECT(memcmp(command, expected_clear, sizeof(expected_clear)) == 0);
    EXPECT(im1281b_modbus_crc16(command, 11U) == 0x2cb6U);
}

static void test_valid_measurement(void)
{
    uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    Im1281bMeasurement measurement = {0};
    uint8_t exception_code = 0xffU;

    make_measurement_frame(frame);
    EXPECT(im1281b_parse_measurement_response(
               frame, sizeof(frame), &measurement, &exception_code) ==
           IM1281B_PROTOCOL_OK);
    EXPECT(fabsf(measurement.voltage - 230.0f) < 0.0001f);
    EXPECT(fabsf(measurement.current - 0.1234f) < 0.0001f);
    EXPECT(fabsf(measurement.power - 45.6789f) < 0.0001f);
    EXPECT(fabsf(measurement.energy - 1234.5678f) < 0.001f);
    EXPECT(fabsf(measurement.power_factor - 0.987f) < 0.0001f);
    EXPECT(fabsf(measurement.temperature - 36.5f) < 0.0001f);
    EXPECT(fabsf(measurement.frequency - 50.0f) < 0.0001f);
    EXPECT(exception_code == 0U);
}

static void expect_invalid_measurement(uint8_t *frame, size_t length,
                                       Im1281bProtocolStatus expected)
{
    const Im1281bMeasurement sentinel = {
        11.0f, 22.0f, 33.0f, 44.0f, 55.0f, 66.0f, 77.0f
    };
    Im1281bMeasurement measurement = sentinel;
    uint8_t exception_code = 0U;

    EXPECT(im1281b_parse_measurement_response(
               frame, length, &measurement, &exception_code) == expected);
    EXPECT(measurement_equal(&measurement, &sentinel));
}

static void test_invalid_measurement_frames(void)
{
    uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE];

    make_measurement_frame(frame);
    expect_invalid_measurement(frame, sizeof(frame) - 1U,
                               IM1281B_PROTOCOL_LENGTH_ERROR);

    make_measurement_frame(frame);
    frame[0] = 0x02U;
    set_crc(frame, sizeof(frame));
    expect_invalid_measurement(frame, sizeof(frame),
                               IM1281B_PROTOCOL_ADDRESS_ERROR);

    make_measurement_frame(frame);
    frame[1] = 0x04U;
    set_crc(frame, sizeof(frame));
    expect_invalid_measurement(frame, sizeof(frame),
                               IM1281B_PROTOCOL_FUNCTION_ERROR);

    make_measurement_frame(frame);
    frame[2] = 31U;
    set_crc(frame, sizeof(frame));
    expect_invalid_measurement(frame, sizeof(frame),
                               IM1281B_PROTOCOL_BYTE_COUNT_ERROR);

    make_measurement_frame(frame);
    frame[10] ^= 0x01U;
    expect_invalid_measurement(frame, sizeof(frame),
                               IM1281B_PROTOCOL_CRC_ERROR);
}

static void test_exception_response(void)
{
    uint8_t frame[IM1281B_EXCEPTION_RESPONSE_SIZE] = {
        IM1281B_SLAVE_ADDRESS, IM1281B_READ_FUNCTION | 0x80U, 0x02U, 0, 0
    };
    Im1281bMeasurement measurement = {0};
    uint8_t exception_code = 0U;

    set_crc(frame, sizeof(frame));
    EXPECT(im1281b_parse_measurement_response(
               frame, sizeof(frame), &measurement, &exception_code) ==
           IM1281B_PROTOCOL_EXCEPTION);
    EXPECT(exception_code == 0x02U);

    frame[3] ^= 0x01U;
    EXPECT(im1281b_parse_measurement_response(
               frame, sizeof(frame), &measurement, &exception_code) ==
           IM1281B_PROTOCOL_CRC_ERROR);
}

static void test_clear_response(void)
{
    uint8_t valid[IM1281B_CLEAR_RESPONSE_SIZE] = {
        0x01, 0x10, 0x00, 0x4b, 0x00, 0x02, 0x31, 0xde
    };
    uint8_t invalid[IM1281B_CLEAR_RESPONSE_SIZE];
    uint8_t exception[IM1281B_EXCEPTION_RESPONSE_SIZE] = {
        0x01, 0x90, 0x03, 0, 0
    };
    uint8_t exception_code = 0U;

    EXPECT(im1281b_parse_clear_energy_response(
               valid, sizeof(valid), &exception_code) == IM1281B_PROTOCOL_OK);

    memcpy(invalid, valid, sizeof(invalid));
    invalid[3] = 0x4cU;
    set_crc(invalid, sizeof(invalid));
    EXPECT(im1281b_parse_clear_energy_response(
               invalid, sizeof(invalid), &exception_code) ==
           IM1281B_PROTOCOL_ECHO_ERROR);

    memcpy(invalid, valid, sizeof(invalid));
    invalid[7] ^= 0x01U;
    EXPECT(im1281b_parse_clear_energy_response(
               invalid, sizeof(invalid), &exception_code) ==
           IM1281B_PROTOCOL_CRC_ERROR);

    set_crc(exception, sizeof(exception));
    EXPECT(im1281b_parse_clear_energy_response(
               exception, sizeof(exception), &exception_code) ==
           IM1281B_PROTOCOL_EXCEPTION);
    EXPECT(exception_code == 0x03U);
}

static void test_frame_assembler(void)
{
    uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    uint8_t output[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    uint8_t combined[IM1281B_MEASUREMENT_RESPONSE_SIZE * 2U];
    static const uint8_t noise[] = {
        0xff, 0x00, 0x55, 0x01, 0x03, 0x7e, 0x7f
    };
    Im1281bFrameAssembler assembler;
    size_t output_length = 0U;

    make_measurement_frame(frame);
    im1281b_frame_assembler_init(&assembler, IM1281B_READ_FUNCTION);
    im1281b_frame_assembler_feed(&assembler, frame, 7U);
    EXPECT(!im1281b_frame_assembler_next(
        &assembler, output, sizeof(output), &output_length));
    im1281b_frame_assembler_feed(&assembler, &frame[7], sizeof(frame) - 7U);
    EXPECT(im1281b_frame_assembler_next(
        &assembler, output, sizeof(output), &output_length));
    EXPECT(output_length == sizeof(frame));
    EXPECT(memcmp(output, frame, sizeof(frame)) == 0);

    im1281b_frame_assembler_init(&assembler, IM1281B_READ_FUNCTION);
    im1281b_frame_assembler_feed(&assembler, noise, sizeof(noise));
    im1281b_frame_assembler_feed(&assembler, frame, sizeof(frame));
    EXPECT(im1281b_frame_assembler_next(
        &assembler, output, sizeof(output), &output_length));
    EXPECT(memcmp(output, frame, sizeof(frame)) == 0);

    memcpy(combined, frame, sizeof(frame));
    memcpy(&combined[sizeof(frame)], frame, sizeof(frame));
    im1281b_frame_assembler_init(&assembler, IM1281B_READ_FUNCTION);
    im1281b_frame_assembler_feed(&assembler, combined, sizeof(combined));
    EXPECT(im1281b_frame_assembler_next(
        &assembler, output, sizeof(output), &output_length));
    EXPECT(im1281b_frame_assembler_next(
        &assembler, output, sizeof(output), &output_length));
}

typedef struct {
    const uint8_t *chunks[8];
    size_t chunk_lengths[8];
    size_t chunk_count;
    size_t next_chunk;
    size_t flush_calls;
    size_t write_calls;
    size_t read_calls;
    int flush_result;
    int write_adjustment;
    int read_error;
} FakeIo;

static int fake_flush(void *context)
{
    FakeIo *fake = context;

    fake->flush_calls++;
    return fake->flush_result;
}

static int fake_write(void *context, const uint8_t *data,
                      size_t length, unsigned int timeout_ms)
{
    FakeIo *fake = context;
    const uint8_t *query;
    size_t query_length;

    (void)timeout_ms;
    fake->write_calls++;
    query = im1281b_query_command(&query_length);
    EXPECT(length == query_length);
    EXPECT(memcmp(data, query, query_length) == 0);
    return (int)length + fake->write_adjustment;
}

static int fake_read(void *context, uint8_t *data,
                     size_t capacity, unsigned int timeout_ms)
{
    FakeIo *fake = context;
    size_t length;

    (void)timeout_ms;
    fake->read_calls++;
    if (fake->read_error != 0) {
        return fake->read_error;
    }
    if (fake->next_chunk >= fake->chunk_count) {
        return 0;
    }

    length = fake->chunk_lengths[fake->next_chunk];
    EXPECT(length <= capacity);
    if (length > capacity) {
        return -1;
    }
    if (length != 0U) {
        memcpy(data, fake->chunks[fake->next_chunk], length);
    }
    fake->next_chunk++;
    return (int)length;
}

static Im1281bIo fake_io(FakeIo *fake)
{
    Im1281bIo io = {fake, fake_flush, fake_write, fake_read};
    return io;
}

static void test_exchange_short_reads_and_noise(void)
{
    uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    static const uint8_t noise[] = {0x55, 0xaa, 0x00};
    uint8_t response[IM1281B_MAX_FRAME_SIZE];
    size_t response_length = 0U;
    const uint8_t *query;
    size_t query_length;
    FakeIo fake = {0};
    Im1281bIo io;

    make_measurement_frame(frame);
    fake.chunks[0] = noise;
    fake.chunk_lengths[0] = sizeof(noise);
    fake.chunks[1] = frame;
    fake.chunk_lengths[1] = 9U;
    fake.chunks[2] = &frame[9];
    fake.chunk_lengths[2] = sizeof(frame) - 9U;
    fake.chunk_count = 3U;
    io = fake_io(&fake);
    query = im1281b_query_command(&query_length);

    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_OK);
    EXPECT(response_length == sizeof(frame));
    EXPECT(memcmp(response, frame, sizeof(frame)) == 0);
    EXPECT(fake.flush_calls == 1U);
    EXPECT(fake.write_calls == 1U);
    EXPECT(fake.read_calls == 3U);
}

static void test_exchange_failures_and_retry_limit(void)
{
    uint8_t response[IM1281B_MAX_FRAME_SIZE];
    size_t response_length = 99U;
    const uint8_t *query;
    size_t query_length;
    FakeIo fake = {0};
    Im1281bIo io;

    query = im1281b_query_command(&query_length);
    io = fake_io(&fake);
    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_TIMEOUT);
    EXPECT(fake.flush_calls == 3U);
    EXPECT(fake.write_calls == 3U);
    EXPECT(fake.read_calls == 3U);
    EXPECT(response_length == 0U);

    fake = (FakeIo){0};
    fake.flush_result = -1;
    io = fake_io(&fake);
    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_FLUSH_ERROR);
    EXPECT(fake.write_calls == 0U);

    fake = (FakeIo){0};
    fake.write_adjustment = -1;
    io = fake_io(&fake);
    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_WRITE_ERROR);

    fake = (FakeIo){0};
    fake.read_error = -1;
    io = fake_io(&fake);
    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_READ_ERROR);
}

static void test_exchange_recovers_after_timeout(void)
{
    uint8_t frame[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    uint8_t response[IM1281B_MAX_FRAME_SIZE];
    size_t response_length = 0U;
    const uint8_t *query;
    size_t query_length;
    FakeIo fake = {0};
    Im1281bIo io;

    make_measurement_frame(frame);
    fake.chunks[0] = NULL;
    fake.chunk_lengths[0] = 0U;
    fake.chunks[1] = frame;
    fake.chunk_lengths[1] = sizeof(frame);
    fake.chunk_count = 2U;
    io = fake_io(&fake);
    query = im1281b_query_command(&query_length);

    EXPECT(im1281b_exchange(&io, query, query_length,
                            IM1281B_READ_FUNCTION, 1000U, 3U,
                            response, sizeof(response), &response_length) ==
           IM1281B_EXCHANGE_OK);
    EXPECT(fake.flush_calls == 2U);
    EXPECT(fake.write_calls == 2U);
    EXPECT(fake.read_calls == 2U);
    EXPECT(response_length == sizeof(frame));
}

static void test_random_lengths_do_not_modify_output(void)
{
    uint8_t input[IM1281B_MAX_FRAME_SIZE];
    const Im1281bMeasurement sentinel = {
        1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f
    };
    uint32_t state = 0x12345678U;

    for (size_t iteration = 0U; iteration < 10000U; iteration++) {
        Im1281bMeasurement measurement = sentinel;
        Im1281bProtocolStatus status;
        size_t length;

        for (size_t index = 0U; index < sizeof(input); index++) {
            state = state * 1664525U + 1013904223U;
            input[index] = (uint8_t)(state >> 24U);
        }
        length = (size_t)(state % (sizeof(input) + 1U));
        status = im1281b_parse_measurement_response(
            input, length, &measurement, NULL);
        if (status != IM1281B_PROTOCOL_OK) {
            EXPECT(measurement_equal(&measurement, &sentinel));
        }
    }
}

int main(void)
{
    test_commands_and_crc();
    test_valid_measurement();
    test_invalid_measurement_frames();
    test_exception_response();
    test_clear_response();
    test_frame_assembler();
    test_exchange_short_reads_and_noise();
    test_exchange_failures_and_retry_limit();
    test_exchange_recovers_after_timeout();
    test_random_lengths_do_not_modify_output();

    if (failures != 0) {
        fprintf(stderr, "%d protocol test(s) failed\n", failures);
        return 1;
    }
    puts("protocol tests passed");
    return 0;
}
