#include "config.h"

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

static ConfigParseResult parse(int argc, char **argv, AppConfig *config)
{
    char error[256];

    error[0] = '\0';
    return config_parse(argc, argv, config, error, sizeof(error));
}

static void test_defaults(void)
{
    char *argv[] = {"im1281b_home", "/dev/example"};
    AppConfig config;

    EXPECT(parse(2, argv, &config) == CONFIG_PARSE_OK);
    EXPECT(strcmp(config.port_name, "/dev/example") == 0);
    EXPECT(strcmp(config.log_path, "/var/log/o-sensors/im1281b.log") == 0);
    EXPECT(strcmp(config.web_path, "/usr/share/test-web/index.html") == 0);
    EXPECT(config.baud_rate == 4800);
    EXPECT(config.timeout_ms == 1000);
    EXPECT(config.clear_energy_timeout_ms == 3000);
    EXPECT(config.reconnect_initial_ms == 500);
    EXPECT(config.reconnect_max_ms == 30000);
    EXPECT(config.voltage_power_off == 120.0);
    EXPECT(config.voltage_low == 190.0);
    EXPECT(config.voltage_high == 260.0);
    EXPECT(config.power_high == 2000.0);
    EXPECT(config.temp_high == 45.0);
    EXPECT(config.voltage_hysteresis == 5.0);
    EXPECT(config.power_hysteresis == 100.0);
    EXPECT(config.temp_hysteresis == 2.0);
    EXPECT(config.confirmation_samples == 2);
    EXPECT(config.notification_enabled);
    EXPECT(!config.clear_energy);
}

static void test_control_options(void)
{
    char *no_args[] = {"im1281b_home"};
    char *help[] = {"im1281b_home", "--help"};
    char *version[] = {"im1281b_home", "--version"};
    char *clear[] = {"im1281b_home", "/dev/example", "--clear-energy"};
    char *old_alias[] = {"im1281b_home", "/dev/example", "clear"};
    AppConfig config;

    EXPECT(parse(1, no_args, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(2, help, &config) == CONFIG_PARSE_HELP);
    EXPECT(parse(2, version, &config) == CONFIG_PARSE_VERSION);
    EXPECT(parse(3, clear, &config) == CONFIG_PARSE_OK);
    EXPECT(config.clear_energy);
    EXPECT(parse(3, old_alias, &config) == CONFIG_PARSE_ERROR);
}

static void test_overrides(void)
{
    char *argv[] = {
        "im1281b_home",
        "--no-log",
        "--no-web",
        "--no-notify",
        "--baud-rate", "9600",
        "--timeout-ms", "2500",
        "--clear-timeout-ms", "5000",
        "--reconnect-initial-ms", "100",
        "--reconnect-max-ms", "1000",
        "--voltage-power-off", "100",
        "--voltage-low", "180",
        "--voltage-high", "250",
        "--power-high", "1500.5",
        "--temp-high", "50.5",
        "--voltage-hysteresis", "4.5",
        "--power-hysteresis", "80",
        "--temp-hysteresis", "1.5",
        "--confirmation-samples", "3",
        "/dev/example"
    };
    AppConfig config;

    EXPECT(parse((int)(sizeof(argv) / sizeof(argv[0])), argv, &config) == CONFIG_PARSE_OK);
    EXPECT(config.log_path == NULL);
    EXPECT(config.web_path == NULL);
    EXPECT(!config.notification_enabled);
    EXPECT(config.baud_rate == 9600);
    EXPECT(config.timeout_ms == 2500);
    EXPECT(config.clear_energy_timeout_ms == 5000);
    EXPECT(config.reconnect_initial_ms == 100);
    EXPECT(config.reconnect_max_ms == 1000);
    EXPECT(config.voltage_power_off == 100.0);
    EXPECT(config.voltage_low == 180.0);
    EXPECT(config.voltage_high == 250.0);
    EXPECT(config.power_high == 1500.5);
    EXPECT(config.temp_high == 50.5);
    EXPECT(config.voltage_hysteresis == 4.5);
    EXPECT(config.power_hysteresis == 80.0);
    EXPECT(config.temp_hysteresis == 1.5);
    EXPECT(config.confirmation_samples == 3);
}

static void test_invalid_values(void)
{
    char *bad_baud[] = {"im1281b_home", "--baud-rate", "0", "/dev/example"};
    char *bad_timeout[] = {"im1281b_home", "--timeout-ms", "abc", "/dev/example"};
    char *bad_order[] = {
        "im1281b_home", "--voltage-low", "270", "/dev/example"
    };
    char *bad_hysteresis[] = {
        "im1281b_home", "--power-hysteresis", "2000", "/dev/example"
    };
    char *bad_confirmation[] = {
        "im1281b_home", "--confirmation-samples", "0", "/dev/example"
    };
    char *bad_reconnect_order[] = {
        "im1281b_home", "--reconnect-initial-ms", "1500",
        "--reconnect-max-ms", "1000", "/dev/example"
    };
    char *two_ports[] = {"im1281b_home", "/dev/one", "/dev/two"};
    AppConfig config;

    EXPECT(parse(4, bad_baud, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, bad_timeout, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, bad_order, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, bad_hysteresis, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, bad_confirmation, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(6, bad_reconnect_order, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(3, two_ports, &config) == CONFIG_PARSE_ERROR);
}

static void test_fixed_paths_cannot_be_overridden(void)
{
    char *data_path[] = {
        "im1281b_home", "--data-file", "/tmp/data", "/dev/example"
    };
    char *alarm_path[] = {
        "im1281b_home", "--alarm-data-file", "/tmp/alarm", "/dev/example"
    };
    char *keep_path[] = {
        "im1281b_home", "--keep-file", "/tmp/keep", "/dev/example"
    };
    char *notification_path[] = {
        "im1281b_home", "--notify-command", "/bin/true", "/dev/example"
    };
    AppConfig config;

    EXPECT(parse(4, data_path, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, alarm_path, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, keep_path, &config) == CONFIG_PARSE_ERROR);
    EXPECT(parse(4, notification_path, &config) == CONFIG_PARSE_ERROR);
}

int main(void)
{
    test_defaults();
    test_control_options();
    test_overrides();
    test_invalid_values();
    test_fixed_paths_cannot_be_overridden();

    if (failures != 0) {
        fprintf(stderr, "%d config test(s) failed\n", failures);
        return 1;
    }

    puts("config tests passed");
    return 0;
}
