#include "file_output.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static FileOutputResult result(FileOutputStatus status, int system_error)
{
    FileOutputResult output = {status, system_error};
    return output;
}

size_t file_output_serialize_measurement(char *buffer, size_t capacity,
                                         const Im1281bMeasurement *measurement)
{
    int length;

    if (buffer == NULL || capacity == 0U || measurement == NULL) {
        return 0U;
    }

    length = snprintf(buffer, capacity,
                      "U=%.1f\nI=%.2f\nP=%.1f\nE=%.3f\n"
                      "PF=%.3f\nT=%.1f\nF=%.1f\n",
                      measurement->voltage,
                      measurement->current,
                      measurement->power,
                      measurement->energy,
                      measurement->power_factor,
                      measurement->temperature,
                      measurement->frequency);
    if (length < 0 || (size_t)length >= capacity) {
        return 0U;
    }
    return (size_t)length;
}

FileOutputResult file_output_write_text(const char *path,
                                        const char *text, size_t length)
{
    static const char suffix[] = ".tmp.XXXXXX";
    char *temporary_path;
    size_t path_length;
    FILE *stream = NULL;
    int fd = -1;
    int saved_error = 0;
    FileOutputStatus status = FILE_OUTPUT_OK;

    if (path == NULL || path[0] == '\0' || (text == NULL && length != 0U)) {
        return result(FILE_OUTPUT_INVALID_ARGUMENT, EINVAL);
    }

    path_length = strlen(path);
    if (path_length > SIZE_MAX - sizeof(suffix)) {
        return result(FILE_OUTPUT_ALLOCATION_ERROR, ENOMEM);
    }
    temporary_path = malloc(path_length + sizeof(suffix));
    if (temporary_path == NULL) {
        return result(FILE_OUTPUT_ALLOCATION_ERROR, errno);
    }
    memcpy(temporary_path, path, path_length);
    memcpy(&temporary_path[path_length], suffix, sizeof(suffix));

    fd = mkstemp(temporary_path);
    if (fd < 0) {
        saved_error = errno;
        status = FILE_OUTPUT_CREATE_ERROR;
        goto done;
    }
    if (fchmod(fd, 0644) != 0) {
        saved_error = errno;
        status = FILE_OUTPUT_WRITE_ERROR;
        goto done;
    }

    stream = fdopen(fd, "wb");
    if (stream == NULL) {
        saved_error = errno;
        status = FILE_OUTPUT_WRITE_ERROR;
        goto done;
    }
    fd = -1;

    if (length != 0U && fwrite(text, 1U, length, stream) != length) {
        saved_error = errno != 0 ? errno : EIO;
        status = FILE_OUTPUT_WRITE_ERROR;
        goto done;
    }
    if (fflush(stream) != 0 || fsync(fileno(stream)) != 0) {
        saved_error = errno;
        status = FILE_OUTPUT_FLUSH_ERROR;
        goto done;
    }
    if (fclose(stream) != 0) {
        stream = NULL;
        saved_error = errno;
        status = FILE_OUTPUT_CLOSE_ERROR;
        goto done;
    }
    stream = NULL;

    if (rename(temporary_path, path) != 0) {
        saved_error = errno;
        status = FILE_OUTPUT_RENAME_ERROR;
        goto done;
    }

done:
    if (stream != NULL) {
        if (fclose(stream) != 0 && status == FILE_OUTPUT_OK) {
            saved_error = errno;
            status = FILE_OUTPUT_CLOSE_ERROR;
        }
    } else if (fd >= 0) {
        (void)close(fd);
    }
    if (status != FILE_OUTPUT_OK) {
        (void)unlink(temporary_path);
    }
    free(temporary_path);
    return result(status, saved_error);
}

FileOutputResult file_output_write_measurement(
    const char *path, const Im1281bMeasurement *measurement)
{
    char buffer[256];
    size_t length = file_output_serialize_measurement(
        buffer, sizeof(buffer), measurement);

    if (length == 0U) {
        return result(FILE_OUTPUT_INVALID_ARGUMENT, EINVAL);
    }
    return file_output_write_text(path, buffer, length);
}

FileOutputResult file_output_write_state(const char *path, FileDataState state)
{
    switch (state) {
    case FILE_DATA_ERROR:
        return file_output_write_text(path, "ERROR\n", 6U);
    case FILE_DATA_NONE:
        return file_output_write_text(path, "NONE\n", 5U);
    default:
        return result(FILE_OUTPUT_INVALID_ARGUMENT, EINVAL);
    }
}

FileOutputResult file_output_clear(const char *path)
{
    return file_output_write_text(path, "", 0U);
}

const char *file_output_status_string(FileOutputStatus status)
{
    switch (status) {
    case FILE_OUTPUT_OK:
        return "ok";
    case FILE_OUTPUT_INVALID_ARGUMENT:
        return "invalid argument";
    case FILE_OUTPUT_ALLOCATION_ERROR:
        return "temporary path allocation failed";
    case FILE_OUTPUT_CREATE_ERROR:
        return "temporary file creation failed";
    case FILE_OUTPUT_WRITE_ERROR:
        return "file write failed";
    case FILE_OUTPUT_FLUSH_ERROR:
        return "file flush failed";
    case FILE_OUTPUT_CLOSE_ERROR:
        return "file close failed";
    case FILE_OUTPUT_RENAME_ERROR:
        return "atomic rename failed";
    default:
        return "unknown file output error";
    }
}
