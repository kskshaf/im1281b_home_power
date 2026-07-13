#ifndef FILE_OUTPUT_H
#define FILE_OUTPUT_H

#include "protocol.h"

#include <stddef.h>

typedef enum {
    FILE_OUTPUT_OK = 0,
    FILE_OUTPUT_INVALID_ARGUMENT,
    FILE_OUTPUT_ALLOCATION_ERROR,
    FILE_OUTPUT_CREATE_ERROR,
    FILE_OUTPUT_WRITE_ERROR,
    FILE_OUTPUT_FLUSH_ERROR,
    FILE_OUTPUT_CLOSE_ERROR,
    FILE_OUTPUT_RENAME_ERROR
} FileOutputStatus;

typedef struct {
    FileOutputStatus status;
    int system_error;
} FileOutputResult;

typedef enum {
    FILE_DATA_ERROR = 0,
    FILE_DATA_NONE
} FileDataState;

size_t file_output_serialize_measurement(char *buffer, size_t capacity,
                                         const Im1281bMeasurement *measurement);
FileOutputResult file_output_write_measurement(
    const char *path, const Im1281bMeasurement *measurement);
FileOutputResult file_output_write_state(const char *path, FileDataState state);
FileOutputResult file_output_write_text(const char *path,
                                        const char *text, size_t length);
FileOutputResult file_output_clear(const char *path);
const char *file_output_status_string(FileOutputStatus status);

#endif
