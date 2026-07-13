#include "file_output.h"
#include "monitor.h"

#include <dirent.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: expectation failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        failures++; \
    } \
} while (0)

static Im1281bMeasurement measurement(float voltage, float power, float temperature)
{
    Im1281bMeasurement value = {
        .voltage = voltage,
        .current = 0.23f,
        .power = power,
        .energy = 1.234f,
        .power_factor = 0.801f,
        .temperature = temperature,
        .frequency = 50.0f,
    };
    return value;
}

static size_t read_file(const char *path, char *buffer, size_t capacity)
{
    FILE *file = fopen(path, "rb");
    size_t length;

    if (file == NULL) {
        return SIZE_MAX;
    }
    length = fread(buffer, 1U, capacity, file);
    fclose(file);
    return length;
}

static void test_serialization_and_states(const char *directory)
{
    Im1281bMeasurement value = measurement(232.8f, 42.0f, 35.5f);
    char path[512];
    char buffer[512];
    size_t length;
    static const char expected[] =
        "U=232.8\nI=0.23\nP=42.0\nE=1.234\nPF=0.801\nT=35.5\nF=50.0\n";

    (void)snprintf(path, sizeof(path), "%s/data", directory);
    length = file_output_serialize_measurement(buffer, sizeof(buffer), &value);
    EXPECT(length == strlen(expected));
    EXPECT(memcmp(buffer, expected, length) == 0);
    EXPECT(file_output_write_measurement(path, &value).status == FILE_OUTPUT_OK);
    EXPECT(read_file(path, buffer, sizeof(buffer)) == strlen(expected));
    EXPECT(memcmp(buffer, expected, strlen(expected)) == 0);

    EXPECT(file_output_write_state(path, FILE_DATA_ERROR).status == FILE_OUTPUT_OK);
    EXPECT(read_file(path, buffer, sizeof(buffer)) == strlen("ERROR\n"));
    EXPECT(memcmp(buffer, "ERROR\n", strlen("ERROR\n")) == 0);
    EXPECT(file_output_write_state(path, FILE_DATA_NONE).status == FILE_OUTPUT_OK);
    EXPECT(read_file(path, buffer, sizeof(buffer)) == strlen("NONE\n"));
    EXPECT(file_output_clear(path).status == FILE_OUTPUT_OK);
    EXPECT(read_file(path, buffer, sizeof(buffer)) == 0U);
}

typedef struct {
    const char *path;
    Im1281bMeasurement first;
    Im1281bMeasurement second;
    char first_text[256];
    char second_text[256];
    size_t first_length;
    size_t second_length;
    atomic_bool done;
    atomic_int invalid_reads;
} StressContext;

static void *stress_writer(void *argument)
{
    StressContext *context = argument;

    for (size_t index = 0U; index < 2000U; index++) {
        const Im1281bMeasurement *value = (index & 1U) == 0U
            ? &context->first : &context->second;
        if (file_output_write_measurement(context->path, value).status !=
            FILE_OUTPUT_OK) {
            atomic_fetch_add(&context->invalid_reads, 1);
            break;
        }
    }
    atomic_store(&context->done, true);
    return NULL;
}

static void *stress_reader(void *argument)
{
    StressContext *context = argument;
    char buffer[256];

    while (!atomic_load(&context->done)) {
        size_t length = read_file(context->path, buffer, sizeof(buffer));
        bool first = length == context->first_length &&
                     memcmp(buffer, context->first_text, length) == 0;
        bool second = length == context->second_length &&
                      memcmp(buffer, context->second_text, length) == 0;

        if (!first && !second) {
            atomic_fetch_add(&context->invalid_reads, 1);
        }
    }
    return NULL;
}

static void test_concurrent_readers_never_see_partial_file(const char *directory)
{
    char path[512];
    StressContext context;
    pthread_t writer;
    pthread_t readers[4];

    memset(&context, 0, sizeof(context));
    (void)snprintf(path, sizeof(path), "%s/stress", directory);
    context.path = path;
    context.first = measurement(220.0f, 10.0f, 20.0f);
    context.second = measurement(260.0f, 9999.0f, 80.0f);
    context.first_length = file_output_serialize_measurement(
        context.first_text, sizeof(context.first_text), &context.first);
    context.second_length = file_output_serialize_measurement(
        context.second_text, sizeof(context.second_text), &context.second);
    atomic_init(&context.done, false);
    atomic_init(&context.invalid_reads, 0);
    EXPECT(file_output_write_measurement(path, &context.first).status == FILE_OUTPUT_OK);

    for (size_t index = 0U; index < 4U; index++) {
        EXPECT(pthread_create(&readers[index], NULL, stress_reader, &context) == 0);
    }
    EXPECT(pthread_create(&writer, NULL, stress_writer, &context) == 0);
    EXPECT(pthread_join(writer, NULL) == 0);
    for (size_t index = 0U; index < 4U; index++) {
        EXPECT(pthread_join(readers[index], NULL) == 0);
    }
    EXPECT(atomic_load(&context.invalid_reads) == 0);
}

static size_t count_temporary_files(const char *directory)
{
    DIR *dir = opendir(directory);
    struct dirent *entry;
    size_t count = 0U;

    if (dir == NULL) {
        return SIZE_MAX;
    }
    while ((entry = readdir(dir)) != NULL) {
        if (strstr(entry->d_name, ".tmp.") != NULL) {
            count++;
        }
    }
    closedir(dir);
    return count;
}

static void test_failure_preserves_previous_file(const char *directory)
{
    char path[512];
    char buffer[64];
    Im1281bMeasurement value = measurement(240.0f, 20.0f, 30.0f);

    if (geteuid() == 0) {
        return;
    }
    (void)snprintf(path, sizeof(path), "%s/preserved", directory);
    EXPECT(file_output_write_text(path, "OLD\n", 4U).status == FILE_OUTPUT_OK);
    EXPECT(chmod(directory, 0555) == 0);
    EXPECT(file_output_write_measurement(path, &value).status != FILE_OUTPUT_OK);
    EXPECT(chmod(directory, 0755) == 0);
    EXPECT(read_file(path, buffer, sizeof(buffer)) == 4U);
    EXPECT(memcmp(buffer, "OLD\n", 4U) == 0);
    EXPECT(count_temporary_files(directory) == 0U);
}

static void test_alarm_snapshot_lifecycle(const char *directory)
{
    char data_path[512];
    char alarm_path[512];
    char expected[256];
    char buffer[256];
    MonitorConfig config = {
        120.0, 190.0, 260.0, 2000.0, 45.0, 0.0, 0.0, 0.0, 1U
    };
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement alarm = measurement(270.0f, 100.0f, 30.0f);
    Im1281bMeasurement live = measurement(230.0f, 999.0f, 35.0f);
    Im1281bMeasurement recovered = measurement(230.0f, 50.0f, 25.0f);
    size_t expected_length;

    (void)snprintf(data_path, sizeof(data_path), "%s/live", directory);
    (void)snprintf(alarm_path, sizeof(alarm_path), "%s/alarm", directory);
    monitor_init(&state, &config);

    monitor_process_sample(&state, &alarm, true, &events);
    EXPECT(events.count == 1U);
    EXPECT(file_output_write_measurement(data_path, &live).status == FILE_OUTPUT_OK);
    EXPECT(file_output_write_measurement(
               alarm_path, &events.items[0].measurement).status == FILE_OUTPUT_OK);
    expected_length = file_output_serialize_measurement(
        expected, sizeof(expected), &alarm);
    EXPECT(read_file(alarm_path, buffer, sizeof(buffer)) == expected_length);
    EXPECT(memcmp(buffer, expected, expected_length) == 0);

    EXPECT(file_output_write_measurement(data_path, &alarm).status == FILE_OUTPUT_OK);
    monitor_process_sample(&state, &recovered, true, &events);
    EXPECT(events.count == 1U);
    EXPECT(file_output_write_measurement(
               alarm_path, &events.items[0].measurement).status == FILE_OUTPUT_OK);
    expected_length = file_output_serialize_measurement(
        expected, sizeof(expected), &recovered);
    EXPECT(read_file(alarm_path, buffer, sizeof(buffer)) == expected_length);
    EXPECT(memcmp(buffer, expected, expected_length) == 0);
    EXPECT(file_output_clear(alarm_path).status == FILE_OUTPUT_OK);
    EXPECT(read_file(alarm_path, buffer, sizeof(buffer)) == 0U);
}

static void test_communication_snapshot_uses_error_state(const char *directory)
{
    char alarm_path[512];
    char buffer[64];

    (void)snprintf(alarm_path, sizeof(alarm_path), "%s/communication-alarm", directory);
    EXPECT(file_output_write_state(alarm_path, FILE_DATA_ERROR).status ==
           FILE_OUTPUT_OK);
    EXPECT(read_file(alarm_path, buffer, sizeof(buffer)) == 6U);
    EXPECT(memcmp(buffer, "ERROR\n", 6U) == 0);
}

static void cleanup_directory(const char *directory)
{
    DIR *dir = opendir(directory);
    struct dirent *entry;

    if (dir == NULL) {
        return;
    }
    while ((entry = readdir(dir)) != NULL) {
        char path[512];

        if (strcmp(entry->d_name, ".") == 0 || strcmp(entry->d_name, "..") == 0) {
            continue;
        }
        (void)snprintf(path, sizeof(path), "%s/%s", directory, entry->d_name);
        (void)unlink(path);
    }
    closedir(dir);
    (void)rmdir(directory);
}

int main(void)
{
    char directory_template[] = "/tmp/im1281b-file-test.XXXXXX";
    char *directory = mkdtemp(directory_template);

    EXPECT(directory != NULL);
    if (directory == NULL) {
        return 1;
    }

    test_serialization_and_states(directory);
    test_concurrent_readers_never_see_partial_file(directory);
    test_alarm_snapshot_lifecycle(directory);
    test_communication_snapshot_uses_error_state(directory);
    test_failure_preserves_previous_file(directory);

    if (failures != 0) {
        fprintf(stderr, "%d file-output test(s) failed; files kept in %s\n",
                failures, directory);
        return 1;
    }
    cleanup_directory(directory);
    puts("file-output tests passed");
    return 0;
}
