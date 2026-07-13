#include "protocol.h"

#include <limits.h>
#include <string.h>

#define IM1281B_MAX_READ_CALLS_PER_ATTEMPT 64U

static const uint8_t query_command[] = {
    0x01, 0x03, 0x00, 0x48, 0x00, 0x08, 0xc4, 0x1a
};

static const uint8_t clear_energy_command[] = {
    0x01, 0x10, 0x00, 0x4b, 0x00, 0x02, 0x04,
    0x00, 0x00, 0x00, 0x00, 0xb6, 0x2c
};

const uint8_t *im1281b_query_command(size_t *length)
{
    if (length != NULL) {
        *length = sizeof(query_command);
    }
    return query_command;
}

const uint8_t *im1281b_clear_energy_command(size_t *length)
{
    if (length != NULL) {
        *length = sizeof(clear_energy_command);
    }
    return clear_energy_command;
}

uint16_t im1281b_modbus_crc16(const uint8_t *buffer, size_t length)
{
    uint16_t crc = 0xffffU;

    if (buffer == NULL && length != 0U) {
        return 0U;
    }

    for (size_t index = 0U; index < length; index++) {
        crc ^= buffer[index];
        for (unsigned int bit = 0U; bit < 8U; bit++) {
            if ((crc & 0x0001U) != 0U) {
                crc = (uint16_t)((crc >> 1U) ^ 0xa001U);
            } else {
                crc >>= 1U;
            }
        }
    }
    return crc;
}

static bool crc_is_valid(const uint8_t *frame, size_t length)
{
    uint16_t crc;

    if (length < 2U) {
        return false;
    }
    crc = im1281b_modbus_crc16(frame, length - 2U);

    /* Modbus RTU transmits the CRC low byte first, then the high byte. */
    return frame[length - 2U] == (uint8_t)(crc & 0xffU) &&
           frame[length - 1U] == (uint8_t)(crc >> 8U);
}

static uint32_t read_u32_be(const uint8_t *data)
{
    return ((uint32_t)data[0] << 24U) |
           ((uint32_t)data[1] << 16U) |
           ((uint32_t)data[2] << 8U) |
           (uint32_t)data[3];
}

static Im1281bProtocolStatus parse_exception(
    const uint8_t *frame, size_t length, uint8_t expected_function,
    uint8_t *exception_code)
{
    if (length != IM1281B_EXCEPTION_RESPONSE_SIZE) {
        return IM1281B_PROTOCOL_LENGTH_ERROR;
    }
    if (frame[0] != IM1281B_SLAVE_ADDRESS) {
        return IM1281B_PROTOCOL_ADDRESS_ERROR;
    }
    if (frame[1] != (uint8_t)(expected_function | 0x80U)) {
        return IM1281B_PROTOCOL_FUNCTION_ERROR;
    }
    if (!crc_is_valid(frame, length)) {
        return IM1281B_PROTOCOL_CRC_ERROR;
    }
    if (exception_code != NULL) {
        *exception_code = frame[2];
    }
    return IM1281B_PROTOCOL_EXCEPTION;
}

Im1281bProtocolStatus im1281b_parse_measurement_response(
    const uint8_t *frame, size_t length, Im1281bMeasurement *measurement,
    uint8_t *exception_code)
{
    Im1281bMeasurement parsed;

    if (frame == NULL || measurement == NULL) {
        return IM1281B_PROTOCOL_INVALID_ARGUMENT;
    }
    if (exception_code != NULL) {
        *exception_code = 0U;
    }

    if (length == IM1281B_EXCEPTION_RESPONSE_SIZE) {
        return parse_exception(frame, length, IM1281B_READ_FUNCTION,
                               exception_code);
    }
    if (length != IM1281B_MEASUREMENT_RESPONSE_SIZE) {
        return IM1281B_PROTOCOL_LENGTH_ERROR;
    }
    if (frame[0] != IM1281B_SLAVE_ADDRESS) {
        return IM1281B_PROTOCOL_ADDRESS_ERROR;
    }
    if (frame[1] != IM1281B_READ_FUNCTION) {
        return IM1281B_PROTOCOL_FUNCTION_ERROR;
    }
    if (frame[2] != IM1281B_MEASUREMENT_BYTE_COUNT) {
        return IM1281B_PROTOCOL_BYTE_COUNT_ERROR;
    }
    if (!crc_is_valid(frame, length)) {
        return IM1281B_PROTOCOL_CRC_ERROR;
    }

    parsed.voltage = (float)read_u32_be(&frame[3]) * 0.0001f;
    parsed.current = (float)read_u32_be(&frame[7]) * 0.0001f;
    parsed.power = (float)read_u32_be(&frame[11]) * 0.0001f;
    parsed.energy = (float)read_u32_be(&frame[15]) * 0.0001f;
    parsed.power_factor = (float)read_u32_be(&frame[19]) * 0.001f;
    parsed.temperature = (float)read_u32_be(&frame[27]) * 0.01f;
    parsed.frequency = (float)read_u32_be(&frame[31]) * 0.01f;

    *measurement = parsed;
    return IM1281B_PROTOCOL_OK;
}

Im1281bProtocolStatus im1281b_parse_clear_energy_response(
    const uint8_t *frame, size_t length, uint8_t *exception_code)
{
    if (frame == NULL) {
        return IM1281B_PROTOCOL_INVALID_ARGUMENT;
    }
    if (exception_code != NULL) {
        *exception_code = 0U;
    }

    if (length == IM1281B_EXCEPTION_RESPONSE_SIZE) {
        return parse_exception(frame, length, IM1281B_CLEAR_FUNCTION,
                               exception_code);
    }
    if (length != IM1281B_CLEAR_RESPONSE_SIZE) {
        return IM1281B_PROTOCOL_LENGTH_ERROR;
    }
    if (frame[0] != IM1281B_SLAVE_ADDRESS) {
        return IM1281B_PROTOCOL_ADDRESS_ERROR;
    }
    if (frame[1] != IM1281B_CLEAR_FUNCTION) {
        return IM1281B_PROTOCOL_FUNCTION_ERROR;
    }
    if (!crc_is_valid(frame, length)) {
        return IM1281B_PROTOCOL_CRC_ERROR;
    }
    if (frame[2] != 0x00U || frame[3] != 0x4bU ||
        frame[4] != 0x00U || frame[5] != 0x02U) {
        return IM1281B_PROTOCOL_ECHO_ERROR;
    }
    return IM1281B_PROTOCOL_OK;
}

const char *im1281b_protocol_status_string(Im1281bProtocolStatus status)
{
    switch (status) {
    case IM1281B_PROTOCOL_OK:
        return "ok";
    case IM1281B_PROTOCOL_INVALID_ARGUMENT:
        return "invalid argument";
    case IM1281B_PROTOCOL_LENGTH_ERROR:
        return "unexpected frame length";
    case IM1281B_PROTOCOL_ADDRESS_ERROR:
        return "unexpected slave address";
    case IM1281B_PROTOCOL_FUNCTION_ERROR:
        return "unexpected function code";
    case IM1281B_PROTOCOL_BYTE_COUNT_ERROR:
        return "unexpected byte count";
    case IM1281B_PROTOCOL_CRC_ERROR:
        return "CRC mismatch";
    case IM1281B_PROTOCOL_ECHO_ERROR:
        return "unexpected clear-energy echo";
    case IM1281B_PROTOCOL_EXCEPTION:
        return "Modbus exception response";
    default:
        return "unknown protocol status";
    }
}

void im1281b_frame_assembler_init(Im1281bFrameAssembler *assembler,
                                  uint8_t expected_function)
{
    if (assembler == NULL) {
        return;
    }
    assembler->length = 0U;
    assembler->expected_function = expected_function;
}

void im1281b_frame_assembler_feed(Im1281bFrameAssembler *assembler,
                                  const uint8_t *data, size_t length)
{
    if (assembler == NULL || (data == NULL && length != 0U)) {
        return;
    }

    for (size_t index = 0U; index < length; index++) {
        if (assembler->length == sizeof(assembler->buffer)) {
            memmove(assembler->buffer, &assembler->buffer[1],
                    sizeof(assembler->buffer) - 1U);
            assembler->length--;
        }
        assembler->buffer[assembler->length++] = data[index];
    }
}

static size_t normal_response_size(uint8_t function)
{
    if (function == IM1281B_READ_FUNCTION) {
        return IM1281B_MEASUREMENT_RESPONSE_SIZE;
    }
    if (function == IM1281B_CLEAR_FUNCTION) {
        return IM1281B_CLEAR_RESPONSE_SIZE;
    }
    return 0U;
}

static bool is_plausible_modbus_function(uint8_t function)
{
    uint8_t base_function = (uint8_t)(function & 0x7fU);

    return base_function >= 0x01U && base_function <= 0x10U;
}

bool im1281b_frame_assembler_next(Im1281bFrameAssembler *assembler,
                                  uint8_t *frame, size_t capacity,
                                  size_t *frame_length)
{
    size_t invalid_start = SIZE_MAX;
    size_t invalid_length = 0U;
    size_t incomplete_start = SIZE_MAX;
    size_t selected_start = SIZE_MAX;
    size_t selected_length = 0U;

    if (assembler == NULL || frame == NULL || frame_length == NULL) {
        return false;
    }
    *frame_length = 0U;

    for (size_t start = 0U; start + 1U < assembler->length; start++) {
        uint8_t function = assembler->buffer[start + 1U];
        size_t candidate_length;

        if (assembler->buffer[start] == IM1281B_SLAVE_ADDRESS &&
            is_plausible_modbus_function(function)) {
            candidate_length = (function & 0x80U) != 0U
                ? IM1281B_EXCEPTION_RESPONSE_SIZE
                : normal_response_size(assembler->expected_function);
            if (candidate_length == 0U || capacity < candidate_length) {
                return false;
            }
            if (assembler->length - start < candidate_length) {
                if (incomplete_start == SIZE_MAX) {
                    incomplete_start = start;
                }
                continue;
            }
            if (crc_is_valid(&assembler->buffer[start], candidate_length)) {
                selected_start = start;
                selected_length = candidate_length;
                break;
            }
            if (invalid_start == SIZE_MAX) {
                invalid_start = start;
                invalid_length = candidate_length;
            }
        }
    }

    if (selected_start == SIZE_MAX && invalid_start != SIZE_MAX &&
        incomplete_start != SIZE_MAX && incomplete_start > invalid_start) {
        memmove(assembler->buffer, &assembler->buffer[incomplete_start],
                assembler->length - incomplete_start);
        assembler->length -= incomplete_start;
        return false;
    }
    if (selected_start == SIZE_MAX && invalid_start != SIZE_MAX) {
        selected_start = invalid_start;
        selected_length = invalid_length;
    }
    if (selected_start == SIZE_MAX && incomplete_start != SIZE_MAX) {
        if (incomplete_start != 0U) {
            memmove(assembler->buffer, &assembler->buffer[incomplete_start],
                    assembler->length - incomplete_start);
            assembler->length -= incomplete_start;
        }
        return false;
    }
    if (selected_start == SIZE_MAX) {
        if (assembler->length > 1U) {
            assembler->buffer[0] = assembler->buffer[assembler->length - 1U];
            assembler->length = 1U;
        }
        return false;
    }

    memcpy(frame, &assembler->buffer[selected_start], selected_length);
    memmove(assembler->buffer,
            &assembler->buffer[selected_start + selected_length],
            assembler->length - selected_start - selected_length);
    assembler->length -= selected_start + selected_length;
    *frame_length = selected_length;
    return true;
}

Im1281bExchangeStatus im1281b_exchange(
    const Im1281bIo *io, const uint8_t *command, size_t command_length,
    uint8_t expected_function, unsigned int timeout_ms, size_t max_attempts,
    uint8_t *response, size_t response_capacity, size_t *response_length)
{
    uint8_t chunk[64];
    Im1281bFrameAssembler assembler;
    size_t minimum_capacity;

    if (response_length != NULL) {
        *response_length = 0U;
    }
    minimum_capacity = normal_response_size(expected_function);
    if (io == NULL || io->flush == NULL || io->write == NULL ||
        io->read == NULL || command == NULL || command_length == 0U ||
        command_length > (size_t)INT_MAX || response == NULL ||
        response_length == NULL || max_attempts == 0U ||
        minimum_capacity == 0U || response_capacity < minimum_capacity) {
        return IM1281B_EXCHANGE_INVALID_ARGUMENT;
    }

    for (size_t attempt = 0U; attempt < max_attempts; attempt++) {
        int result;

        im1281b_frame_assembler_init(&assembler, expected_function);
        if (io->flush(io->context) != 0) {
            return IM1281B_EXCHANGE_FLUSH_ERROR;
        }

        result = io->write(io->context, command, command_length, timeout_ms);
        if (result < 0 || (size_t)result != command_length) {
            return IM1281B_EXCHANGE_WRITE_ERROR;
        }

        for (size_t read_call = 0U;
             read_call < IM1281B_MAX_READ_CALLS_PER_ATTEMPT; read_call++) {
            result = io->read(io->context, chunk, sizeof(chunk), timeout_ms);
            if (result < 0) {
                return IM1281B_EXCHANGE_READ_ERROR;
            }
            if (result == 0) {
                break;
            }
            if ((size_t)result > sizeof(chunk)) {
                return IM1281B_EXCHANGE_READ_ERROR;
            }

            im1281b_frame_assembler_feed(&assembler, chunk, (size_t)result);
            if (im1281b_frame_assembler_next(
                    &assembler, response, response_capacity, response_length)) {
                return IM1281B_EXCHANGE_OK;
            }
        }
    }
    return IM1281B_EXCHANGE_TIMEOUT;
}

const char *im1281b_exchange_status_string(Im1281bExchangeStatus status)
{
    switch (status) {
    case IM1281B_EXCHANGE_OK:
        return "ok";
    case IM1281B_EXCHANGE_INVALID_ARGUMENT:
        return "invalid exchange argument";
    case IM1281B_EXCHANGE_FLUSH_ERROR:
        return "serial flush failed";
    case IM1281B_EXCHANGE_WRITE_ERROR:
        return "serial write failed or was short";
    case IM1281B_EXCHANGE_READ_ERROR:
        return "serial read failed";
    case IM1281B_EXCHANGE_TIMEOUT:
        return "response timeout after retry limit";
    default:
        return "unknown exchange status";
    }
}
