#include "im1281b_home_power.h"
#include "data.h"
#include "exit.h"
#include "monitor.h"
#include "notifier.h"

#include <errno.h>
#include <limits.h>
#include <sys/wait.h>

#ifndef PATH_MAX
#define PATH_MAX 4096
#endif

static AppConfig app_config;
static pthread_mutex_t log_mutex = PTHREAD_MUTEX_INITIALIZER;

typedef struct {
    struct sp_port *port;
    char last_error[256];
} SerialIoContext;

static void log_lock_callback(bool lock, void *context)
{
    pthread_mutex_t *mutex = context;

    if (lock) {
        (void)pthread_mutex_lock(mutex);
    } else {
        (void)pthread_mutex_unlock(mutex);
    }
}

static void describe_serial_error(int result, char *buffer, size_t size)
{
    char *message = NULL;
    const char *description;

    if (result == SP_ERR_FAIL) {
        message = sp_last_error_message();
    }
    if (message != NULL) {
        description = message;
    } else {
        switch (result) {
        case SP_ERR_ARG:
            description = "invalid argument";
            break;
        case SP_ERR_SUPP:
            description = "operation not supported";
            break;
        case SP_ERR_MEM:
            description = "out of memory";
            break;
        default:
            description = "unknown serial error";
            break;
        }
    }
    (void)snprintf(buffer, size, "%s", description);
    if (message != NULL) {
        sp_free_error_message(message);
    }
}

static int remember_serial_result(SerialIoContext *serial, int result)
{
    if (result < 0) {
        describe_serial_error(result, serial->last_error,
                              sizeof(serial->last_error));
    }
    return result;
}

static int serial_flush_callback(void *context)
{
    SerialIoContext *serial = context;
    int result = remember_serial_result(
        serial, sp_flush(serial->port, SP_BUF_BOTH));

    return result < 0 ? -1 : 0;
}

static int serial_write_callback(void *context, const uint8_t *data,
                                 size_t length, unsigned int timeout_ms)
{
    SerialIoContext *serial = context;

    return remember_serial_result(
        serial, sp_blocking_write(serial->port, data, length, timeout_ms));
}

static int serial_read_callback(void *context, uint8_t *data,
                                size_t capacity, unsigned int timeout_ms)
{
    SerialIoContext *serial = context;

    return remember_serial_result(
        serial, sp_blocking_read_next(serial->port, data, capacity, timeout_ms));
}

static Im1281bIo serial_io(SerialIoContext *serial)
{
    Im1281bIo io = {
        .context = serial,
        .flush = serial_flush_callback,
        .write = serial_write_callback,
        .read = serial_read_callback,
    };
    return io;
}

static int clear_energy_data(SerialIoContext *serial, const AppConfig *config)
{
    uint8_t response[IM1281B_CLEAR_RESPONSE_SIZE] = {0};
    const uint8_t *command;
    size_t command_length;
    size_t response_length = 0U;
    uint8_t exception_code = 0U;
    Im1281bIo io = serial_io(serial);
    Im1281bExchangeStatus exchange_status;
    Im1281bProtocolStatus protocol_status;

    log_info("开始清零电能数据");
    command = im1281b_clear_energy_command(&command_length);
    exchange_status = im1281b_exchange(
        &io, command, command_length, IM1281B_CLEAR_FUNCTION,
        (unsigned int)config->clear_energy_timeout_ms, 1U,
        response, sizeof(response), &response_length);
    if (exchange_status != IM1281B_EXCHANGE_OK) {
        const char *category = exchange_status == IM1281B_EXCHANGE_TIMEOUT
            ? "read/write timeout" : "serial I/O";
        const char *system_error = exchange_status == IM1281B_EXCHANGE_TIMEOUT
            ? "response timed out" : serial->last_error;

        log_error("port=%s category=%s retry=1 error=%s system=%s",
                  config->port_name,
                  category,
                  im1281b_exchange_status_string(exchange_status),
                  system_error[0] != '\0' ? system_error : "unknown");
        return -1;
    }

    protocol_status = im1281b_parse_clear_energy_response(
        response, response_length, &exception_code);
    if (protocol_status == IM1281B_PROTOCOL_EXCEPTION) {
        log_error("电能清零收到 Modbus 异常响应: 0x%02x", exception_code);
        return -1;
    }
    if (protocol_status != IM1281B_PROTOCOL_OK) {
        log_error("电能清零响应无效: %s",
                  im1281b_protocol_status_string(protocol_status));
        return -1;
    }

    log_info("电能数据清零成功");
    usleep(200*1000);
    return 0;
}


static int configure_port(SerialIoContext *serial, const AppConfig *config)
{
    struct sp_port *port = serial->port;

#define SET_PORT_OPTION(operation, description) do { \
        if (remember_serial_result(serial, (operation)) < 0) { \
            char system_error[sizeof(serial->last_error)]; \
            (void)snprintf(system_error, sizeof(system_error), "%s", \
                           serial->last_error); \
            (void)snprintf(serial->last_error, sizeof(serial->last_error), \
                           "%s: %.200s", (description), system_error); \
            return -1; \
        } \
    } while (0)

    SET_PORT_OPTION(sp_set_baudrate(port, config->baud_rate), "baud rate");
    SET_PORT_OPTION(sp_set_bits(port, 8), "data bits");
    SET_PORT_OPTION(sp_set_parity(port, SP_PARITY_NONE), "parity");
    SET_PORT_OPTION(sp_set_stopbits(port, 1), "stop bits");
    SET_PORT_OPTION(sp_set_flowcontrol(port, SP_FLOWCONTROL_NONE), "flow control");

#undef SET_PORT_OPTION
    return 0;
}

static void close_serial_port(SerialIoContext *serial)
{
    int result;

    if (serial->port == NULL) {
        return;
    }
    result = sp_close(serial->port);
    if (result < 0) {
        char error[256];

        describe_serial_error(result, error, sizeof(error));
        log_warn("port=%s category=serial open retry=0 error=close failed system=%s",
                 app_config.port_name, error);
    }
    sp_free_port(serial->port);
    serial->port = NULL;
}

static int open_serial_port(SerialIoContext *serial, const AppConfig *config)
{
    char resolved_port[PATH_MAX];
    int result;

    close_serial_port(serial);
    serial->last_error[0] = '\0';
    if (realpath(config->port_name, resolved_port) == NULL) {
        (void)snprintf(serial->last_error, sizeof(serial->last_error), "%s",
                       strerror(errno));
        return -1;
    }
    result = sp_get_port_by_name(resolved_port, &serial->port);
    if (remember_serial_result(serial, result) < 0) {
        char system_error[sizeof(serial->last_error)];

        (void)snprintf(system_error, sizeof(system_error), "%s",
                       serial->last_error);
        (void)snprintf(serial->last_error, sizeof(serial->last_error),
                       "lookup: %.220s", system_error);
        serial->port = NULL;
        return -1;
    }
    result = sp_open(serial->port, SP_MODE_READ_WRITE);
    if (remember_serial_result(serial, result) < 0) {
        char system_error[sizeof(serial->last_error)];

        (void)snprintf(system_error, sizeof(system_error), "%s",
                       serial->last_error);
        (void)snprintf(serial->last_error, sizeof(serial->last_error),
                       "open: %.222s", system_error);
        sp_free_port(serial->port);
        serial->port = NULL;
        return -1;
    }
    if (configure_port(serial, config) != 0) {
        close_serial_port(serial);
        return -1;
    }
    return 0;
}

static void wait_for_retry(int delay_ms)
{
    struct timespec remaining = {
        .tv_sec = delay_ms / 1000,
        .tv_nsec = (long)(delay_ms % 1000) * 1000000L,
    };

    while (keep_running && nanosleep(&remaining, &remaining) != 0 &&
           errno == EINTR) {
    }
}

static int next_retry_delay(int current, int maximum)
{
    return current > maximum / 2 ? maximum : current * 2;
}

static bool should_log_failure(size_t failures)
{
    return failures == 1U || (failures & (failures - 1U)) == 0U;
}

static void write_final_data_state(void)
{
    FileOutputResult result = file_output_write_state(IM1281B_DATA_PATH,
                                                      FILE_DATA_NONE);

    if (result.status != FILE_OUTPUT_OK) {
        log_error("写入最终状态 %s 失败: %s: %s", IM1281B_DATA_PATH,
                  file_output_status_string(result.status),
                  strerror(result.system_error));
    }
}

static int notification_event_code(const MonitorEvent *event)
{
    switch (event->type) {
    case MONITOR_EVENT_VOLTAGE:
        switch ((MonitorVoltageState)event->new_state) {
        case MONITOR_VOLTAGE_NORMAL:
            return 0;
        case MONITOR_VOLTAGE_POWER_OFF:
            return 1;
        case MONITOR_VOLTAGE_LOW:
            return 2;
        case MONITOR_VOLTAGE_HIGH:
            return 3;
        default:
            return -1;
        }
    case MONITOR_EVENT_TEMPERATURE:
        return event->entering_alarm ? 4 : 7;
    case MONITOR_EVENT_POWER:
        return event->entering_alarm ? 5 : 8;
    case MONITOR_EVENT_COMMUNICATION:
        return event->entering_alarm ? 10 : 13;
    default:
        return -1;
    }
}

static void log_monitor_event(const MonitorEvent *event)
{
    if (event->type == MONITOR_EVENT_COMMUNICATION) {
        log_info("port=%s category=communication state=%s",
                 app_config.port_name,
                 event->entering_alarm ? "communication fault"
                                       : "communication recovered");
        return;
    }
    if (event->has_measurement) {
        log_info("状态变化 type=%d state=%d->%d U=%.1f P=%.1f T=%.1f",
                 event->type, event->previous_state, event->new_state,
                 event->measurement.voltage, event->measurement.power,
                 event->measurement.temperature);
    } else {
        log_warn("状态变化 type=%d state=%d->%d",
                 event->type, event->previous_state, event->new_state);
    }
}

static void stop_notification_process(pid_t child)
{
    (void)kill(-child, SIGKILL);
    (void)kill(child, SIGKILL);
    while (waitpid(child, NULL, 0) < 0 && errno == EINTR) {
    }
}

static int run_notification_script(int event_code)
{
    char event_text[16];
    pid_t child;
    int status;

    if (event_code < 0 || !app_config.notification_enabled || !keep_running) {
        return 0;
    }
    (void)snprintf(event_text, sizeof(event_text), "%d", event_code);

    child = fork();
    if (child < 0) {
        log_error("category=notification error=start failed system=%s",
                  strerror(errno));
        return -1;
    }
    if (child == 0) {
        char *const arguments[] = {
            (char *)IM1281B_NOTIFICATION_PROGRAM,
            event_text,
            (char *)IM1281B_ALARM_DATA_PATH,
            NULL,
        };

        (void)setpgid(0, 0);
        execv(IM1281B_NOTIFICATION_PROGRAM, arguments);
        _exit(127);
    }
    (void)setpgid(child, child);

    for (;;) {
        pid_t result = waitpid(child, &status, 0);

        if (result == child) {
            break;
        }
        if (result < 0 && errno == EINTR) {
            if (!keep_running) {
                stop_notification_process(child);
                return -1;
            }
            continue;
        }
        if (result < 0) {
            log_error("category=notification error=wait failed system=%s",
                      strerror(errno));
            return -1;
        }
    }
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0) {
        log_error("category=notification error=program failed event=%d system=exit status",
                  event_code);
        return -1;
    }
    return 0;
}

static int handle_notification_event(const MonitorEvent *event, void *context)
{
    FileOutputResult file_result;
    int event_code;

    (void)context;
    if (event->type == MONITOR_EVENT_COMMUNICATION && !keep_running) {
        return 0;
    }

    if (event->has_measurement) {
        file_result = file_output_write_measurement(
            IM1281B_ALARM_DATA_PATH, &event->measurement);
    } else {
        file_result = file_output_write_state(IM1281B_ALARM_DATA_PATH,
                                              FILE_DATA_ERROR);
    }
    if (file_result.status != FILE_OUTPUT_OK) {
        log_error("category=output path=%s error=%s system=%s",
                  IM1281B_ALARM_DATA_PATH,
                  file_output_status_string(file_result.status),
                  strerror(file_result.system_error));
        return -1;
    }

    event_code = notification_event_code(event);
    (void)run_notification_script(event_code);

    if (!event->entering_alarm) {
        file_result = file_output_clear(IM1281B_ALARM_DATA_PATH);
        if (file_result.status != FILE_OUTPUT_OK) {
            log_error("category=output path=%s error=%s system=%s",
                      IM1281B_ALARM_DATA_PATH,
                      file_output_status_string(file_result.status),
                      strerror(file_result.system_error));
        }
    }
    return 0;
}

static void enqueue_monitor_events(Notifier *notifier,
                                   const MonitorEvents *events)
{
    for (size_t index = 0U; index < events->count; index++) {
        const MonitorEvent *event = &events->items[index];
        NotifierResult result;

        log_monitor_event(event);
        if (event->type == MONITOR_EVENT_VOLTAGE) {
            bool web_alarm = event->new_state == MONITOR_VOLTAGE_POWER_OFF ||
                             event->new_state == MONITOR_VOLTAGE_HIGH;
            (void)write_pw_status_to_html(app_config.web_path,
                                          web_alarm ? 1 : 0);
        }

        result = notifier_enqueue(notifier, event);
        if (result == NOTIFIER_FULL) {
            log_error("通知队列已满，丢弃状态事件 type=%d", event->type);
        } else if (result != NOTIFIER_OK) {
            log_error("状态事件入队失败 type=%d", event->type);
        }
    }
}

int main(int argc, char **argv)
{
    ConfigParseResult parse_result;
    char config_error[512];
    FILE *fp_log = NULL;
    SerialIoContext serial = {0};
    uint8_t response[IM1281B_MEASUREMENT_RESPONSE_SIZE];
    const uint8_t *query_command = NULL;
    size_t query_command_length = 0U;
    size_t response_length = 0U;
    uint8_t exception_code = 0U;
    Im1281bMeasurement measurement;
    Im1281bIo io = {0};
    Im1281bExchangeStatus exchange_status;
    Im1281bProtocolStatus protocol_status;
    MonitorConfig monitor_config;
    MonitorState monitor_state;
    MonitorEvents monitor_events;
    Notifier notifier = {0};
    bool notifier_initialized = false;
    bool write_final_state = false;
    size_t communication_failures = 0U;
    size_t retry_count = 0U;
    int reconnect_delay_ms;
    int exit_code = EXIT_FAILURE;

    parse_result = config_parse(argc, argv, &app_config,
                                config_error, sizeof(config_error));
    if (parse_result == CONFIG_PARSE_HELP) {
        config_print_usage(argv[0]);
        return EXIT_SUCCESS;
    }
    if (parse_result == CONFIG_PARSE_VERSION) {
        config_print_version();
        return EXIT_SUCCESS;
    }
    if (parse_result != CONFIG_PARSE_OK) {
        fprintf(stderr, "error: category=config: %s\n", config_error);
        fprintf(stderr, "Try '%s --help' for usage.\n", argv[0]);
        return 2;
    }

    if (!app_config.clear_energy &&
        config_validate_output_paths(config_error, sizeof(config_error)) != 0) {
        fprintf(stderr, "error: category=config: %s\n", config_error);
        return EXIT_FAILURE;
    }

    (void)setlocale(LC_ALL, "zh_CN.UTF-8");
    log_set_lock(log_lock_callback, &log_mutex);
    if (app_config.log_path != NULL) {
        fp_log = fopen(app_config.log_path, "a");
        if (fp_log == NULL) {
            fprintf(stderr, "error: cannot open log file %s: %s\n",
                    app_config.log_path, strerror(errno));
            goto cleanup;
        }
        if (log_add_fp(fp_log, LOG_INFO) != 0) {
            fprintf(stderr, "error: cannot register log file %s\n", app_config.log_path);
            goto cleanup;
        }
    }

    if (!app_config.clear_energy && app_config.web_path != NULL &&
        access(app_config.web_path, W_OK) != 0) {
        log_error("没有 %s 的写入权限: %s", app_config.web_path, strerror(errno));
        goto cleanup;
    }

    log_info("启动进程 %s", argv[0]);

    {
        struct sigaction action;

        memset(&action, 0, sizeof(action));
        action.sa_handler = signal_handler;
        sigemptyset(&action.sa_mask);
        if (sigaction(SIGINT, &action, NULL) != 0 ||
            sigaction(SIGTERM, &action, NULL) != 0) {
            log_error("安装信号处理器失败: %s", strerror(errno));
            goto cleanup;
        }
    }

    if (app_config.clear_energy) {
        if (open_serial_port(&serial, &app_config) != 0) {
            log_error("port=%s category=serial open retry=1 error=open failed system=%s",
                      app_config.port_name,
                      serial.last_error[0] != '\0' ? serial.last_error : "unknown");
            goto cleanup;
        }
        if (clear_energy_data(&serial, &app_config) != 0) {
            error_to_data_file();
            log_error("电能数据清零失败, 退出进程");
            goto cleanup;
        }

        log_info("电能数据清零完成, 退出进程");
        exit_code = EXIT_SUCCESS;
        goto cleanup;
    }

    write_pw_status_to_html(app_config.web_path, 0);
    query_command = im1281b_query_command(&query_command_length);
    monitor_config = (MonitorConfig) {
        .voltage_power_off = app_config.voltage_power_off,
        .voltage_low = app_config.voltage_low,
        .voltage_high = app_config.voltage_high,
        .power_high = app_config.power_high,
        .temp_high = app_config.temp_high,
        .voltage_hysteresis = app_config.voltage_hysteresis,
        .power_hysteresis = app_config.power_hysteresis,
        .temp_hysteresis = app_config.temp_hysteresis,
        .confirmation_samples = (size_t)app_config.confirmation_samples,
    };
    monitor_init(&monitor_state, &monitor_config);
    if (notifier_init(&notifier, handle_notification_event, NULL) != NOTIFIER_OK) {
        log_error("初始化通知 worker 失败");
        goto cleanup;
    }
    notifier_initialized = true;
    if (notifier_start(&notifier) != NOTIFIER_OK) {
        log_error("启动通知 worker 失败");
        goto cleanup;
    }
    reconnect_delay_ms = app_config.reconnect_initial_ms;
    while (keep_running)
    {
        if (serial.port == NULL) {
            retry_count++;
            if (open_serial_port(&serial, &app_config) != 0) {
                communication_failures++;
                monitor_process_sample(&monitor_state, NULL, false,
                                       &monitor_events);
                enqueue_monitor_events(&notifier, &monitor_events);
                log_error("port=%s category=serial open retry=%zu error=open failed system=%s next_retry_ms=%d",
                          app_config.port_name, retry_count,
                          serial.last_error[0] != '\0' ? serial.last_error : "unknown",
                          reconnect_delay_ms);
                (void)error_to_data_file();
                wait_for_retry(reconnect_delay_ms);
                reconnect_delay_ms = next_retry_delay(
                    reconnect_delay_ms, app_config.reconnect_max_ms);
                continue;
            }
            log_info("port=%s category=serial open retry=%zu system=ok",
                     app_config.port_name, retry_count);
            io = serial_io(&serial);
        }

        serial.last_error[0] = '\0';
        exchange_status = im1281b_exchange(
            &io, query_command, query_command_length, IM1281B_READ_FUNCTION,
            (unsigned int)app_config.timeout_ms, 6U,
            response, sizeof(response), &response_length);
        if (!keep_running) {
            break;
        }
        if (exchange_status != IM1281B_EXCHANGE_OK) {
            const char *category = exchange_status == IM1281B_EXCHANGE_TIMEOUT
                ? "read/write timeout" : "serial I/O";
            const char *system_error = exchange_status == IM1281B_EXCHANGE_TIMEOUT
                ? "response timed out" : serial.last_error;

            if (!keep_running) {
                break;
            }
            monitor_process_sample(&monitor_state, NULL, false, &monitor_events);
            enqueue_monitor_events(&notifier, &monitor_events);
            communication_failures++;
            retry_count++;
            log_error("port=%s category=%s retry=%zu error=%s system=%s next_retry_ms=%d consecutive_errors=%zu",
                      app_config.port_name, category, retry_count,
                      im1281b_exchange_status_string(exchange_status),
                      system_error[0] != '\0' ? system_error : "unknown",
                      reconnect_delay_ms, communication_failures);
            (void)error_to_data_file();
            close_serial_port(&serial);
            wait_for_retry(reconnect_delay_ms);
            reconnect_delay_ms = next_retry_delay(
                reconnect_delay_ms, app_config.reconnect_max_ms);
            continue;
        }

        protocol_status = im1281b_parse_measurement_response(
            response, response_length, &measurement, &exception_code);
        if (protocol_status != IM1281B_PROTOCOL_OK) {
            if (!keep_running) {
                break;
            }
            monitor_process_sample(&monitor_state, NULL, false, &monitor_events);
            enqueue_monitor_events(&notifier, &monitor_events);
            communication_failures++;
            if (should_log_failure(communication_failures)) {
                if (protocol_status == IM1281B_PROTOCOL_EXCEPTION) {
                    log_warn("port=%s category=protocol retry=%zu error=Modbus exception 0x%02x system=none consecutive_errors=%zu",
                             app_config.port_name, communication_failures,
                             exception_code, communication_failures);
                } else {
                    log_warn("port=%s category=protocol retry=%zu error=%s system=none consecutive_errors=%zu",
                             app_config.port_name, communication_failures,
                             im1281b_protocol_status_string(protocol_status),
                             communication_failures);
                }
            }
            (void)error_to_data_file();
        } else {
            (void)publish_module_data(&measurement);
            monitor_process_sample(&monitor_state, &measurement, true,
                                   &monitor_events);
            enqueue_monitor_events(&notifier, &monitor_events);
            communication_failures = 0U;
            retry_count = 0U;
            reconnect_delay_ms = app_config.reconnect_initial_ms;
        }
        usleep(500*1000);
    }

    write_final_state = true;
    exit_code = EXIT_SUCCESS;

cleanup:
    if (notifier_initialized) {
        if (notifier_stop(&notifier) != NOTIFIER_OK) {
            log_error("停止通知 worker 失败");
            exit_code = EXIT_FAILURE;
        }
        notifier_destroy(&notifier);
    }
    keep_running = 0;
    close_serial_port(&serial);

    if (write_final_state) {
        write_final_data_state();
    }

    log_info("~~~再见~~~");
    if (fp_log != NULL) {
        (void)fclose(fp_log);
    }
    return exit_code;
}
