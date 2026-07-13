#ifndef MONITOR_H
#define MONITOR_H

#include "protocol.h"

#include <stdbool.h>
#include <stddef.h>

typedef enum {
    MONITOR_VOLTAGE_NORMAL = 0,
    MONITOR_VOLTAGE_POWER_OFF,
    MONITOR_VOLTAGE_LOW,
    MONITOR_VOLTAGE_HIGH
} MonitorVoltageState;

typedef enum {
    MONITOR_LEVEL_NORMAL = 0,
    MONITOR_LEVEL_HIGH
} MonitorLevelState;

typedef enum {
    MONITOR_COMMUNICATION_OK = 0,
    MONITOR_COMMUNICATION_FAULT
} MonitorCommunicationState;

typedef enum {
    MONITOR_EVENT_VOLTAGE = 0,
    MONITOR_EVENT_POWER,
    MONITOR_EVENT_TEMPERATURE,
    MONITOR_EVENT_COMMUNICATION
} MonitorEventType;

typedef struct {
    double voltage_power_off;
    double voltage_low;
    double voltage_high;
    double power_high;
    double temp_high;
    double voltage_hysteresis;
    double power_hysteresis;
    double temp_hysteresis;
    size_t confirmation_samples;
} MonitorConfig;

typedef struct {
    MonitorEventType type;
    int previous_state;
    int new_state;
    bool entering_alarm;
    bool has_measurement;
    Im1281bMeasurement measurement;
} MonitorEvent;

#define MONITOR_MAX_EVENTS_PER_SAMPLE 4U

typedef struct {
    MonitorEvent items[MONITOR_MAX_EVENTS_PER_SAMPLE];
    size_t count;
} MonitorEvents;

typedef struct {
    int confirmed;
    int candidate;
    size_t candidate_count;
} MonitorTracker;

typedef struct {
    MonitorConfig config;
    MonitorTracker voltage;
    MonitorTracker power;
    MonitorTracker temperature;
    MonitorTracker communication;
} MonitorState;

void monitor_init(MonitorState *state, const MonitorConfig *config);
void monitor_process_sample(MonitorState *state,
                            const Im1281bMeasurement *measurement,
                            bool valid, MonitorEvents *events);
MonitorVoltageState monitor_voltage_state(const MonitorState *state);
MonitorLevelState monitor_power_state(const MonitorState *state);
MonitorLevelState monitor_temperature_state(const MonitorState *state);
MonitorCommunicationState monitor_communication_state(const MonitorState *state);

#endif
