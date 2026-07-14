#ifndef NOTIFIER_H
#define NOTIFIER_H

#include "monitor.h"

#include <pthread.h>
#include <stdbool.h>
#include <stddef.h>

#define NOTIFIER_QUEUE_CAPACITY 8U

typedef int (*NotifierHandler)(const MonitorEvent *event, void *context);

typedef enum {
    NOTIFIER_OK = 0,
    NOTIFIER_FULL,
    NOTIFIER_STOPPED,
    NOTIFIER_ERROR
} NotifierResult;

typedef struct {
    pthread_t thread;
    pthread_mutex_t mutex;
    pthread_cond_t available;
    MonitorEvent queue[NOTIFIER_QUEUE_CAPACITY];
    size_t head;
    size_t count;
    bool initialized;
    bool started;
    bool stop_requested;
    NotifierHandler handler;
    void *handler_context;
} Notifier;

NotifierResult notifier_init(Notifier *notifier, NotifierHandler handler,
                             void *handler_context);
NotifierResult notifier_start(Notifier *notifier);
NotifierResult notifier_enqueue(Notifier *notifier, const MonitorEvent *event);
NotifierResult notifier_stop(Notifier *notifier);
void notifier_destroy(Notifier *notifier);

#endif
