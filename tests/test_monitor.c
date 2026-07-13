#include "monitor.h"

#include <stdio.h>

static int failures;

#define EXPECT(condition) do { \
    if (!(condition)) { \
        fprintf(stderr, "%s:%d: expectation failed: %s\n", \
                __FILE__, __LINE__, #condition); \
        failures++; \
    } \
} while (0)

static MonitorConfig default_config(void)
{
    MonitorConfig config = {
        .voltage_power_off = 120.0,
        .voltage_low = 190.0,
        .voltage_high = 260.0,
        .power_high = 2000.0,
        .temp_high = 45.0,
        .voltage_hysteresis = 5.0,
        .power_hysteresis = 100.0,
        .temp_hysteresis = 2.0,
        .confirmation_samples = 2U,
    };
    return config;
}

static Im1281bMeasurement sample(float voltage, float power, float temperature)
{
    Im1281bMeasurement measurement = {
        .voltage = voltage,
        .current = 1.0f,
        .power = power,
        .energy = 2.0f,
        .power_factor = 0.9f,
        .temperature = temperature,
        .frequency = 50.0f,
    };
    return measurement;
}

static size_t count_type(const MonitorEvents *events, MonitorEventType type)
{
    size_t count = 0U;

    for (size_t index = 0U; index < events->count; index++) {
        if (events->items[index].type == type) {
            count++;
        }
    }
    return count;
}

static const MonitorEvent *find_type(const MonitorEvents *events,
                                     MonitorEventType type)
{
    for (size_t index = 0U; index < events->count; index++) {
        if (events->items[index].type == type) {
            return &events->items[index];
        }
    }
    return NULL;
}

static void test_power_requires_consecutive_samples(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement normal = sample(230.0f, 1000.0f, 30.0f);
    Im1281bMeasurement high = sample(230.0f, 2100.0f, 30.0f);

    monitor_init(&state, &config);
    monitor_process_sample(&state, &normal, true, &events);
    monitor_process_sample(&state, &high, true, &events);
    EXPECT(events.count == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    monitor_process_sample(&state, &high, true, &events);
    EXPECT(events.count == 0U);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_NORMAL);

    monitor_process_sample(&state, &high, true, &events);
    EXPECT(events.count == 1U);
    EXPECT(events.items[0].type == MONITOR_EVENT_POWER);
    EXPECT(events.items[0].entering_alarm);
    EXPECT(events.items[0].measurement.power == high.power);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_HIGH);

    monitor_process_sample(&state, &high, true, &events);
    EXPECT(events.count == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(events.count == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(events.count == 1U);
    EXPECT(!events.items[0].entering_alarm);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_NORMAL);
}

static void test_voltage_candidate_changes_reset_count(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement high = sample(270.0f, 1000.0f, 30.0f);
    Im1281bMeasurement low = sample(180.0f, 1000.0f, 30.0f);

    monitor_init(&state, &config);
    monitor_process_sample(&state, &high, true, &events);
    monitor_process_sample(&state, &low, true, &events);
    monitor_process_sample(&state, &high, true, &events);
    monitor_process_sample(&state, &low, true, &events);
    EXPECT(events.count == 0U);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_NORMAL);

    monitor_process_sample(&state, &low, true, &events);
    EXPECT(events.count == 1U);
    EXPECT(events.items[0].new_state == MONITOR_VOLTAGE_LOW);
}

static MonitorVoltageState classify_once(float voltage)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement measurement = sample(voltage, 1000.0f, 30.0f);

    config.confirmation_samples = 1U;
    config.voltage_hysteresis = 0.0;
    monitor_init(&state, &config);
    monitor_process_sample(&state, &measurement, true, &events);
    return monitor_voltage_state(&state);
}

static void test_voltage_boundaries(void)
{
    EXPECT(classify_once(120.0f) == MONITOR_VOLTAGE_POWER_OFF);
    EXPECT(classify_once(120.1f) == MONITOR_VOLTAGE_LOW);
    EXPECT(classify_once(189.9f) == MONITOR_VOLTAGE_LOW);
    EXPECT(classify_once(190.0f) == MONITOR_VOLTAGE_NORMAL);
    EXPECT(classify_once(259.9f) == MONITOR_VOLTAGE_NORMAL);
    EXPECT(classify_once(260.0f) == MONITOR_VOLTAGE_HIGH);
}

static void test_hysteresis_boundaries(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement measurement;

    config.confirmation_samples = 1U;
    monitor_init(&state, &config);

    measurement = sample(189.0f, 1000.0f, 30.0f);
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_LOW);
    measurement.voltage = 194.9f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_LOW);
    measurement.voltage = 195.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_NORMAL);

    measurement.voltage = 260.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_HIGH);
    measurement.voltage = 255.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_HIGH);
    measurement.voltage = 254.9f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_NORMAL);

    measurement.voltage = 120.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_POWER_OFF);
    measurement.voltage = 125.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_POWER_OFF);
    measurement.voltage = 125.1f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_LOW);

    measurement = sample(230.0f, 2100.0f, 46.0f);
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_HIGH);
    EXPECT(monitor_temperature_state(&state) == MONITOR_LEVEL_HIGH);
    measurement.power = 1900.1f;
    measurement.temperature = 43.1f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_HIGH);
    EXPECT(monitor_temperature_state(&state) == MONITOR_LEVEL_HIGH);
    measurement.power = 1900.0f;
    measurement.temperature = 43.0f;
    monitor_process_sample(&state, &measurement, true, &events);
    EXPECT(monitor_power_state(&state) == MONITOR_LEVEL_NORMAL);
    EXPECT(monitor_temperature_state(&state) == MONITOR_LEVEL_NORMAL);
}

static void test_independent_simultaneous_events(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement abnormal = sample(270.0f, 2100.0f, 46.0f);

    monitor_init(&state, &config);
    monitor_process_sample(&state, &abnormal, true, &events);
    EXPECT(events.count == 0U);
    monitor_process_sample(&state, &abnormal, true, &events);
    EXPECT(events.count == 3U);
    EXPECT(count_type(&events, MONITOR_EVENT_VOLTAGE) == 1U);
    EXPECT(count_type(&events, MONITOR_EVENT_POWER) == 1U);
    EXPECT(count_type(&events, MONITOR_EVENT_TEMPERATURE) == 1U);
}

static void test_invalid_samples_break_recovery_sequence(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement high = sample(270.0f, 1000.0f, 30.0f);
    Im1281bMeasurement normal = sample(230.0f, 1000.0f, 30.0f);

    monitor_init(&state, &config);
    monitor_process_sample(&state, &high, true, &events);
    monitor_process_sample(&state, &high, true, &events);
    EXPECT(monitor_voltage_state(&state) == MONITOR_VOLTAGE_HIGH);

    monitor_process_sample(&state, &normal, true, &events);
    monitor_process_sample(&state, NULL, false, &events);
    EXPECT(count_type(&events, MONITOR_EVENT_VOLTAGE) == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(count_type(&events, MONITOR_EVENT_VOLTAGE) == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(count_type(&events, MONITOR_EVENT_VOLTAGE) == 1U);
    EXPECT(!find_type(&events, MONITOR_EVENT_VOLTAGE)->entering_alarm);
}

static void test_communication_fault_is_independent(void)
{
    MonitorConfig config = default_config();
    MonitorState state;
    MonitorEvents events;
    Im1281bMeasurement normal = sample(230.0f, 1000.0f, 30.0f);

    monitor_init(&state, &config);
    monitor_process_sample(&state, NULL, false, &events);
    EXPECT(events.count == 0U);
    monitor_process_sample(&state, NULL, false, &events);
    EXPECT(events.count == 1U);
    EXPECT(events.items[0].type == MONITOR_EVENT_COMMUNICATION);
    EXPECT(events.items[0].entering_alarm);
    EXPECT(!events.items[0].has_measurement);
    monitor_process_sample(&state, NULL, false, &events);
    EXPECT(events.count == 0U);

    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(count_type(&events, MONITOR_EVENT_COMMUNICATION) == 0U);
    monitor_process_sample(&state, &normal, true, &events);
    EXPECT(count_type(&events, MONITOR_EVENT_COMMUNICATION) == 1U);
    EXPECT(!find_type(&events, MONITOR_EVENT_COMMUNICATION)->entering_alarm);
    EXPECT(find_type(&events, MONITOR_EVENT_COMMUNICATION)->has_measurement);
}

int main(void)
{
    test_power_requires_consecutive_samples();
    test_voltage_candidate_changes_reset_count();
    test_voltage_boundaries();
    test_hysteresis_boundaries();
    test_independent_simultaneous_events();
    test_invalid_samples_break_recovery_sequence();
    test_communication_fault_is_independent();

    if (failures != 0) {
        fprintf(stderr, "%d monitor test(s) failed\n", failures);
        return 1;
    }
    puts("monitor tests passed");
    return 0;
}
