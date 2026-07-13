#ifndef PROTOCOL_H
#define PROTOCOL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define IM1281B_SLAVE_ADDRESS 0x01U
#define IM1281B_READ_FUNCTION 0x03U
#define IM1281B_CLEAR_FUNCTION 0x10U
#define IM1281B_MEASUREMENT_BYTE_COUNT 32U
#define IM1281B_MEASUREMENT_RESPONSE_SIZE 37U
#define IM1281B_CLEAR_RESPONSE_SIZE 8U
#define IM1281B_EXCEPTION_RESPONSE_SIZE 5U
#define IM1281B_MAX_FRAME_SIZE 260U

typedef struct {
    float voltage;
    float current;
    float power;
    float energy;
    float power_factor;
    float temperature;
    float frequency;
} Im1281bMeasurement;

typedef enum {
    IM1281B_PROTOCOL_OK = 0,
    IM1281B_PROTOCOL_INVALID_ARGUMENT,
    IM1281B_PROTOCOL_LENGTH_ERROR,
    IM1281B_PROTOCOL_ADDRESS_ERROR,
    IM1281B_PROTOCOL_FUNCTION_ERROR,
    IM1281B_PROTOCOL_BYTE_COUNT_ERROR,
    IM1281B_PROTOCOL_CRC_ERROR,
    IM1281B_PROTOCOL_ECHO_ERROR,
    IM1281B_PROTOCOL_EXCEPTION
} Im1281bProtocolStatus;

const uint8_t *im1281b_query_command(size_t *length);
const uint8_t *im1281b_clear_energy_command(size_t *length);
uint16_t im1281b_modbus_crc16(const uint8_t *buffer, size_t length);
Im1281bProtocolStatus im1281b_parse_measurement_response(
    const uint8_t *frame, size_t length, Im1281bMeasurement *measurement,
    uint8_t *exception_code);
Im1281bProtocolStatus im1281b_parse_clear_energy_response(
    const uint8_t *frame, size_t length, uint8_t *exception_code);
const char *im1281b_protocol_status_string(Im1281bProtocolStatus status);

typedef struct {
    uint8_t buffer[IM1281B_MAX_FRAME_SIZE];
    size_t length;
    uint8_t expected_function;
} Im1281bFrameAssembler;

void im1281b_frame_assembler_init(Im1281bFrameAssembler *assembler,
                                  uint8_t expected_function);
void im1281b_frame_assembler_feed(Im1281bFrameAssembler *assembler,
                                  const uint8_t *data, size_t length);
bool im1281b_frame_assembler_next(Im1281bFrameAssembler *assembler,
                                  uint8_t *frame, size_t capacity,
                                  size_t *frame_length);

typedef int (*Im1281bFlushFn)(void *context);
typedef int (*Im1281bWriteFn)(void *context, const uint8_t *data,
                              size_t length, unsigned int timeout_ms);
typedef int (*Im1281bReadFn)(void *context, uint8_t *data,
                             size_t capacity, unsigned int timeout_ms);

typedef struct {
    void *context;
    Im1281bFlushFn flush;
    Im1281bWriteFn write;
    Im1281bReadFn read;
} Im1281bIo;

typedef enum {
    IM1281B_EXCHANGE_OK = 0,
    IM1281B_EXCHANGE_INVALID_ARGUMENT,
    IM1281B_EXCHANGE_FLUSH_ERROR,
    IM1281B_EXCHANGE_WRITE_ERROR,
    IM1281B_EXCHANGE_READ_ERROR,
    IM1281B_EXCHANGE_TIMEOUT
} Im1281bExchangeStatus;

Im1281bExchangeStatus im1281b_exchange(
    const Im1281bIo *io, const uint8_t *command, size_t command_length,
    uint8_t expected_function, unsigned int timeout_ms, size_t max_attempts,
    uint8_t *response, size_t response_capacity, size_t *response_length);
const char *im1281b_exchange_status_string(Im1281bExchangeStatus status);

#endif
