#ifndef CONFIG_H
#define CONFIG_H

#include <stddef.h>
#include <stdbool.h>

#define IM1281B_HOME_VERSION "0.1.0"
#ifndef IM1281B_DATA_PATH
#define IM1281B_DATA_PATH "/run/im1281b/data"
#endif
#ifndef IM1281B_ALARM_DATA_PATH
#define IM1281B_ALARM_DATA_PATH "/run/im1281b/alarm_data"
#endif
#define IM1281B_LOG_PATH "/var/log/o-sensors/im1281b.log"
#define IM1281B_WEB_PATH "/usr/share/test-web/index.html"
#define IM1281B_NOTIFICATION_PROGRAM "/usr/local/libexec/im1281b/send_mail.sh"

typedef struct {
    const char *port_name;
    const char *log_path;
    const char *web_path;
    int baud_rate;
    int timeout_ms;
    int clear_energy_timeout_ms;
    int reconnect_initial_ms;
    int reconnect_max_ms;
    double voltage_power_off;
    double voltage_low;
    double voltage_high;
    double power_high;
    double temp_high;
    double voltage_hysteresis;
    double power_hysteresis;
    double temp_hysteresis;
    int confirmation_samples;
    bool notification_enabled;
    bool clear_energy;
} AppConfig;

typedef enum {
    CONFIG_PARSE_OK = 0,
    CONFIG_PARSE_HELP,
    CONFIG_PARSE_VERSION,
    CONFIG_PARSE_ERROR
} ConfigParseResult;

void config_init_defaults(AppConfig *config);
ConfigParseResult config_parse(int argc, char **argv, AppConfig *config,
                               char *error, size_t error_size);
int config_validate_output_paths(char *error, size_t error_size);
void config_print_usage(const char *program_name);
void config_print_version(void);

#endif
