#include "config.h"

#include <errno.h>
#include <limits.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static void set_error(char *error, size_t error_size, const char *format, ...)
{
    va_list args;

    if (error == NULL || error_size == 0) {
        return;
    }

    va_start(args, format);
    (void)vsnprintf(error, error_size, format, args);
    va_end(args);
}

void config_init_defaults(AppConfig *config)
{
    *config = (AppConfig) {
        .port_name = NULL,
        .log_path = IM1281B_LOG_PATH,
        .web_path = IM1281B_WEB_PATH,
        .baud_rate = 4800,
        .timeout_ms = 1000,
        .clear_energy_timeout_ms = 3000,
        .reconnect_initial_ms = 500,
        .reconnect_max_ms = 30000,
        .voltage_power_off = 120.0,
        .voltage_low = 190.0,
        .voltage_high = 260.0,
        .power_high = 2000.0,
        .temp_high = 45.0,
        .voltage_hysteresis = 5.0,
        .power_hysteresis = 100.0,
        .temp_hysteresis = 2.0,
        .confirmation_samples = 2,
        .notification_enabled = true,
        .clear_energy = false,
    };
}

static const char *option_value(int argc, char **argv, int *index,
                                char *error, size_t error_size)
{
    if (*index + 1 >= argc) {
        set_error(error, error_size, "option %s requires a value", argv[*index]);
        return NULL;
    }

    (*index)++;
    return argv[*index];
}

static int parse_int_value(const char *option, const char *value,
                           int minimum, int maximum, int *output,
                           char *error, size_t error_size)
{
    char *end = NULL;
    long parsed;

    errno = 0;
    parsed = strtol(value, &end, 10);
    if (errno != 0 || end == value || *end != '\0' ||
        parsed < minimum || parsed > maximum) {
        set_error(error, error_size,
                  "invalid value for %s: %s (expected %d..%d)",
                  option, value, minimum, maximum);
        return -1;
    }

    *output = (int)parsed;
    return 0;
}

static int parse_double_value(const char *option, const char *value,
                              double minimum, double maximum, double *output,
                              char *error, size_t error_size)
{
    char *end = NULL;
    double parsed;

    errno = 0;
    parsed = strtod(value, &end);
    if (errno != 0 || end == value || *end != '\0' || !isfinite(parsed) ||
        parsed < minimum || parsed > maximum) {
        set_error(error, error_size,
                  "invalid value for %s: %s (expected %.1f..%.1f)",
                  option, value, minimum, maximum);
        return -1;
    }

    *output = parsed;
    return 0;
}

static int validate_config(const AppConfig *config,
                           char *error, size_t error_size)
{
    if (config->port_name == NULL || config->port_name[0] == '\0') {
        set_error(error, error_size, "a serial port is required");
        return -1;
    }

    if (config->log_path != NULL && config->log_path[0] == '\0') {
        set_error(error, error_size, "log path must not be empty");
        return -1;
    }
    if (config->web_path != NULL && config->web_path[0] == '\0') {
        set_error(error, error_size, "web path must not be empty");
        return -1;
    }
    if (!(config->voltage_power_off < config->voltage_low &&
          config->voltage_low < config->voltage_high)) {
        set_error(error, error_size,
                  "voltage thresholds must satisfy power-off < low < high");
        return -1;
    }
    if (config->reconnect_initial_ms > config->reconnect_max_ms) {
        set_error(error, error_size,
                  "reconnect initial delay must not exceed maximum delay");
        return -1;
    }
    if (config->voltage_hysteresis >=
            config->voltage_high - config->voltage_low ||
        config->power_hysteresis >= config->power_high ||
        config->temp_hysteresis >= config->temp_high + 100.0) {
        set_error(error, error_size,
                  "hysteresis values must be smaller than their usable threshold ranges");
        return -1;
    }

    return 0;
}

ConfigParseResult config_parse(int argc, char **argv, AppConfig *config,
                               char *error, size_t error_size)
{
    bool end_options = false;

    config_init_defaults(config);
    if (error != NULL && error_size > 0) {
        error[0] = '\0';
    }

    for (int i = 1; i < argc; i++) {
        const char *argument = argv[i];
        const char *value;

        if (!end_options && strcmp(argument, "--") == 0) {
            end_options = true;
            continue;
        }
        if (!end_options && strcmp(argument, "--help") == 0) {
            return CONFIG_PARSE_HELP;
        }
        if (!end_options && strcmp(argument, "--version") == 0) {
            return CONFIG_PARSE_VERSION;
        }
        if (!end_options && strcmp(argument, "--clear-energy") == 0) {
            config->clear_energy = true;
            continue;
        }
        if (!end_options && strcmp(argument, "--no-log") == 0) {
            config->log_path = NULL;
            continue;
        }
        if (!end_options && strcmp(argument, "--no-web") == 0) {
            config->web_path = NULL;
            continue;
        }
        if (!end_options && strcmp(argument, "--no-notify") == 0) {
            config->notification_enabled = false;
            continue;
        }

#define INT_OPTION(name, field, minimum, maximum) \
        if (!end_options && strcmp(argument, name) == 0) { \
            value = option_value(argc, argv, &i, error, error_size); \
            if (value == NULL || \
                parse_int_value(name, value, minimum, maximum, \
                                &config->field, error, error_size) != 0) { \
                return CONFIG_PARSE_ERROR; \
            } \
            continue; \
        }

        INT_OPTION("--baud-rate", baud_rate, 1, 4000000)
        INT_OPTION("--timeout-ms", timeout_ms, 1, 600000)
        INT_OPTION("--clear-timeout-ms", clear_energy_timeout_ms, 1, 600000)
        INT_OPTION("--reconnect-initial-ms", reconnect_initial_ms, 100, 600000)
        INT_OPTION("--reconnect-max-ms", reconnect_max_ms, 1000, 600000)
        INT_OPTION("--confirmation-samples", confirmation_samples, 1, 1000)

#undef INT_OPTION

#define DOUBLE_OPTION(name, field, minimum, maximum) \
        if (!end_options && strcmp(argument, name) == 0) { \
            value = option_value(argc, argv, &i, error, error_size); \
            if (value == NULL || \
                parse_double_value(name, value, minimum, maximum, \
                                   &config->field, error, error_size) != 0) { \
                return CONFIG_PARSE_ERROR; \
            } \
            continue; \
        }

        DOUBLE_OPTION("--voltage-power-off", voltage_power_off, 0.0, 1000.0)
        DOUBLE_OPTION("--voltage-low", voltage_low, 0.0, 1000.0)
        DOUBLE_OPTION("--voltage-high", voltage_high, 0.0, 1000.0)
        DOUBLE_OPTION("--power-high", power_high, 0.001, 1000000000.0)
        DOUBLE_OPTION("--temp-high", temp_high, -100.0, 300.0)
        DOUBLE_OPTION("--voltage-hysteresis", voltage_hysteresis, 0.0, 1000.0)
        DOUBLE_OPTION("--power-hysteresis", power_hysteresis, 0.0, 1000000000.0)
        DOUBLE_OPTION("--temp-hysteresis", temp_hysteresis, 0.0, 400.0)

#undef DOUBLE_OPTION

        if (!end_options && argument[0] == '-') {
            set_error(error, error_size, "unknown option: %s", argument);
            return CONFIG_PARSE_ERROR;
        }

        if (config->port_name != NULL) {
            set_error(error, error_size, "unexpected argument: %s", argument);
            return CONFIG_PARSE_ERROR;
        }
        config->port_name = argument;
    }

    if (validate_config(config, error, error_size) != 0) {
        return CONFIG_PARSE_ERROR;
    }
    return CONFIG_PARSE_OK;
}

static int validate_parent_directory(const char *path, const char *description,
                                     char *error, size_t error_size)
{
    char parent[PATH_MAX];
    const char *slash = strrchr(path, '/');
    size_t length;
    struct stat status;

    if (slash == NULL) {
        (void)strcpy(parent, ".");
    } else if (slash == path) {
        (void)strcpy(parent, "/");
    } else {
        length = (size_t)(slash - path);
        if (length >= sizeof(parent)) {
            set_error(error, error_size, "%s path is too long: %s", description, path);
            return -1;
        }
        (void)memcpy(parent, path, length);
        parent[length] = '\0';
    }

    if (stat(parent, &status) != 0) {
        set_error(error, error_size, "%s directory %s is unavailable: %s",
                  description, parent, strerror(errno));
        return -1;
    }
    if (!S_ISDIR(status.st_mode)) {
        set_error(error, error_size, "%s parent is not a directory: %s",
                  description, parent);
        return -1;
    }
    if (access(parent, W_OK) != 0) {
        set_error(error, error_size, "%s directory %s is not writable: %s",
                  description, parent, strerror(errno));
        return -1;
    }
    return 0;
}

int config_validate_output_paths(char *error, size_t error_size)
{
    if (validate_parent_directory(IM1281B_DATA_PATH, "data output",
                                  error, error_size) != 0) {
        return -1;
    }
    if (validate_parent_directory(IM1281B_ALARM_DATA_PATH, "alarm-data output",
                                  error, error_size) != 0) {
        return -1;
    }
    return 0;
}

void config_print_usage(const char *program_name)
{
    printf("Usage: %s [options] <port>\n", program_name);
    printf("\nOptions:\n");
    printf("  --clear-energy             clear accumulated energy and exit\n");
    printf("  --no-log                   disable file logging\n");
    printf("  --no-web                   disable web status output\n");
    printf("  --no-notify                disable notification script\n");
    printf("  --baud-rate N              serial baud rate\n");
    printf("  --timeout-ms N             serial I/O timeout\n");
    printf("  --clear-timeout-ms N       clear-energy response timeout\n");
    printf("  --reconnect-initial-ms N   initial serial retry delay\n");
    printf("  --reconnect-max-ms N       maximum serial retry delay\n");
    printf("  --voltage-power-off N      power-off voltage threshold\n");
    printf("  --voltage-low N            low voltage threshold\n");
    printf("  --voltage-high N           high voltage threshold\n");
    printf("  --power-high N             high power threshold\n");
    printf("  --temp-high N              high temperature threshold\n");
    printf("  --voltage-hysteresis N    voltage recovery hysteresis\n");
    printf("  --power-hysteresis N      power recovery hysteresis\n");
    printf("  --temp-hysteresis N       temperature recovery hysteresis\n");
    printf("  --confirmation-samples N  consecutive samples per transition\n");
    printf("  --help                     show this help\n");
    printf("  --version                  show version\n");
}

void config_print_version(void)
{
    printf("im1281b_home %s\n", IM1281B_HOME_VERSION);
}
