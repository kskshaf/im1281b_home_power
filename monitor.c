#include "monitor.h"

#include <string.h>

static void tracker_init(MonitorTracker *tracker, int initial_state)
{
    tracker->confirmed = initial_state;
    tracker->candidate = initial_state;
    tracker->candidate_count = 0U;
}

void monitor_init(MonitorState *state, const MonitorConfig *config)
{
    if (state == NULL || config == NULL) {
        return;
    }

    memset(state, 0, sizeof(*state));
    state->config = *config;
    if (state->config.confirmation_samples == 0U) {
        state->config.confirmation_samples = 1U;
    }
    tracker_init(&state->voltage, MONITOR_VOLTAGE_NORMAL);
    tracker_init(&state->power, MONITOR_LEVEL_NORMAL);
    tracker_init(&state->temperature, MONITOR_LEVEL_NORMAL);
    tracker_init(&state->communication, MONITOR_COMMUNICATION_OK);
}

static void reset_candidate(MonitorTracker *tracker)
{
    tracker->candidate = tracker->confirmed;
    tracker->candidate_count = 0U;
}

static bool is_entering_alarm(MonitorEventType type, int new_state)
{
    switch (type) {
    case MONITOR_EVENT_VOLTAGE:
        return new_state != MONITOR_VOLTAGE_NORMAL;
    case MONITOR_EVENT_POWER:
    case MONITOR_EVENT_TEMPERATURE:
        return new_state == MONITOR_LEVEL_HIGH;
    case MONITOR_EVENT_COMMUNICATION:
        return new_state == MONITOR_COMMUNICATION_FAULT;
    default:
        return false;
    }
}

static void emit_event(MonitorEvents *events, MonitorEventType type,
                       int previous_state, int new_state,
                       const Im1281bMeasurement *measurement)
{
    MonitorEvent *event;

    if (events->count >= MONITOR_MAX_EVENTS_PER_SAMPLE) {
        return;
    }

    event = &events->items[events->count++];
    memset(event, 0, sizeof(*event));
    event->type = type;
    event->previous_state = previous_state;
    event->new_state = new_state;
    event->entering_alarm = is_entering_alarm(type, new_state);
    event->has_measurement = measurement != NULL;
    if (measurement != NULL) {
        event->measurement = *measurement;
    }
}

static void update_tracker(MonitorTracker *tracker, int target_state,
                           size_t confirmation_samples,
                           MonitorEventType event_type,
                           const Im1281bMeasurement *measurement,
                           MonitorEvents *events)
{
    int previous_state;

    if (target_state == tracker->confirmed) {
        reset_candidate(tracker);
        return;
    }

    if (target_state != tracker->candidate) {
        tracker->candidate = target_state;
        tracker->candidate_count = 1U;
    } else {
        tracker->candidate_count++;
    }

    if (tracker->candidate_count < confirmation_samples) {
        return;
    }

    previous_state = tracker->confirmed;
    tracker->confirmed = target_state;
    reset_candidate(tracker);
    emit_event(events, event_type, previous_state, target_state, measurement);
}

static MonitorVoltageState classify_voltage(const MonitorState *state,
                                            double voltage)
{
    const MonitorConfig *config = &state->config;
    MonitorVoltageState confirmed = (MonitorVoltageState)state->voltage.confirmed;

    if (voltage <= config->voltage_power_off) {
        return MONITOR_VOLTAGE_POWER_OFF;
    }
    if (confirmed == MONITOR_VOLTAGE_POWER_OFF &&
        voltage <= config->voltage_power_off + config->voltage_hysteresis) {
        return MONITOR_VOLTAGE_POWER_OFF;
    }
    if (voltage < config->voltage_low) {
        return MONITOR_VOLTAGE_LOW;
    }
    if (confirmed == MONITOR_VOLTAGE_LOW &&
        voltage < config->voltage_low + config->voltage_hysteresis) {
        return MONITOR_VOLTAGE_LOW;
    }
    if (voltage >= config->voltage_high) {
        return MONITOR_VOLTAGE_HIGH;
    }
    if (confirmed == MONITOR_VOLTAGE_HIGH &&
        voltage >= config->voltage_high - config->voltage_hysteresis) {
        return MONITOR_VOLTAGE_HIGH;
    }
    return MONITOR_VOLTAGE_NORMAL;
}

static MonitorLevelState classify_high_level(double value, double threshold,
                                             double hysteresis,
                                             int confirmed_state)
{
    if (value > threshold) {
        return MONITOR_LEVEL_HIGH;
    }
    if (confirmed_state == MONITOR_LEVEL_HIGH &&
        value > threshold - hysteresis) {
        return MONITOR_LEVEL_HIGH;
    }
    return MONITOR_LEVEL_NORMAL;
}

void monitor_process_sample(MonitorState *state,
                            const Im1281bMeasurement *measurement,
                            bool valid, MonitorEvents *events)
{
    MonitorVoltageState voltage_state;
    MonitorLevelState power_state;
    MonitorLevelState temperature_state;

    if (events != NULL) {
        events->count = 0U;
    }
    if (state == NULL || events == NULL || (valid && measurement == NULL)) {
        return;
    }

    if (!valid) {
        reset_candidate(&state->voltage);
        reset_candidate(&state->power);
        reset_candidate(&state->temperature);
        update_tracker(&state->communication, MONITOR_COMMUNICATION_FAULT,
                       state->config.confirmation_samples,
                       MONITOR_EVENT_COMMUNICATION, NULL, events);
        return;
    }

    update_tracker(&state->communication, MONITOR_COMMUNICATION_OK,
                   state->config.confirmation_samples,
                   MONITOR_EVENT_COMMUNICATION, measurement, events);

    voltage_state = classify_voltage(state, measurement->voltage);
    power_state = classify_high_level(measurement->power,
                                      state->config.power_high,
                                      state->config.power_hysteresis,
                                      state->power.confirmed);
    temperature_state = classify_high_level(measurement->temperature,
                                            state->config.temp_high,
                                            state->config.temp_hysteresis,
                                            state->temperature.confirmed);

    update_tracker(&state->voltage, voltage_state,
                   state->config.confirmation_samples,
                   MONITOR_EVENT_VOLTAGE, measurement, events);
    update_tracker(&state->power, power_state,
                   state->config.confirmation_samples,
                   MONITOR_EVENT_POWER, measurement, events);
    update_tracker(&state->temperature, temperature_state,
                   state->config.confirmation_samples,
                   MONITOR_EVENT_TEMPERATURE, measurement, events);
}

MonitorVoltageState monitor_voltage_state(const MonitorState *state)
{
    return state == NULL ? MONITOR_VOLTAGE_NORMAL
                         : (MonitorVoltageState)state->voltage.confirmed;
}

MonitorLevelState monitor_power_state(const MonitorState *state)
{
    return state == NULL ? MONITOR_LEVEL_NORMAL
                         : (MonitorLevelState)state->power.confirmed;
}

MonitorLevelState monitor_temperature_state(const MonitorState *state)
{
    return state == NULL ? MONITOR_LEVEL_NORMAL
                         : (MonitorLevelState)state->temperature.confirmed;
}

MonitorCommunicationState monitor_communication_state(const MonitorState *state)
{
    return state == NULL ? MONITOR_COMMUNICATION_OK
                         : (MonitorCommunicationState)state->communication.confirmed;
}
