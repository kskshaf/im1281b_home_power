#include "notifier.h"

#include <string.h>

static void *notifier_worker(void *argument)
{
    Notifier *notifier = argument;

    pthread_mutex_lock(&notifier->mutex);
    for (;;) {
        MonitorEvent event;

        while (notifier->count == 0U && !notifier->stop_requested) {
            pthread_cond_wait(&notifier->available, &notifier->mutex);
        }
        if (notifier->count == 0U && notifier->stop_requested) {
            break;
        }

        event = notifier->queue[notifier->head];
        notifier->head = (notifier->head + 1U) % NOTIFIER_QUEUE_CAPACITY;
        notifier->count--;
        pthread_mutex_unlock(&notifier->mutex);

        (void)notifier->handler(&event, notifier->handler_context);

        pthread_mutex_lock(&notifier->mutex);
    }
    pthread_mutex_unlock(&notifier->mutex);
    return NULL;
}

NotifierResult notifier_init(Notifier *notifier, NotifierHandler handler,
                             void *handler_context)
{
    if (notifier == NULL || handler == NULL) {
        return NOTIFIER_ERROR;
    }

    memset(notifier, 0, sizeof(*notifier));
    if (pthread_mutex_init(&notifier->mutex, NULL) != 0) {
        return NOTIFIER_ERROR;
    }
    if (pthread_cond_init(&notifier->available, NULL) != 0) {
        pthread_mutex_destroy(&notifier->mutex);
        return NOTIFIER_ERROR;
    }
    notifier->handler = handler;
    notifier->handler_context = handler_context;
    notifier->initialized = true;
    return NOTIFIER_OK;
}

NotifierResult notifier_start(Notifier *notifier)
{
    if (notifier == NULL || !notifier->initialized || notifier->started ||
        notifier->stop_requested) {
        return NOTIFIER_ERROR;
    }
    if (pthread_create(&notifier->thread, NULL, notifier_worker, notifier) != 0) {
        return NOTIFIER_ERROR;
    }
    notifier->started = true;
    return NOTIFIER_OK;
}

NotifierResult notifier_enqueue(Notifier *notifier, const MonitorEvent *event)
{
    if (notifier == NULL || event == NULL || !notifier->initialized) {
        return NOTIFIER_ERROR;
    }

    pthread_mutex_lock(&notifier->mutex);
    if (notifier->stop_requested) {
        pthread_mutex_unlock(&notifier->mutex);
        return NOTIFIER_STOPPED;
    }
    if (notifier->count == NOTIFIER_QUEUE_CAPACITY) {
        pthread_mutex_unlock(&notifier->mutex);
        return NOTIFIER_FULL;
    }

    notifier->queue[(notifier->head + notifier->count) %
                    NOTIFIER_QUEUE_CAPACITY] = *event;
    notifier->count++;
    pthread_cond_signal(&notifier->available);
    pthread_mutex_unlock(&notifier->mutex);
    return NOTIFIER_OK;
}

NotifierResult notifier_stop(Notifier *notifier)
{
    if (notifier == NULL || !notifier->initialized) {
        return NOTIFIER_ERROR;
    }
    if (!notifier->started) {
        notifier->stop_requested = true;
        return NOTIFIER_OK;
    }

    pthread_mutex_lock(&notifier->mutex);
    notifier->stop_requested = true;
    pthread_cond_signal(&notifier->available);
    pthread_mutex_unlock(&notifier->mutex);

    if (pthread_join(notifier->thread, NULL) != 0) {
        return NOTIFIER_ERROR;
    }
    notifier->started = false;
    return NOTIFIER_OK;
}

void notifier_destroy(Notifier *notifier)
{
    if (notifier == NULL || !notifier->initialized) {
        return;
    }
    (void)notifier_stop(notifier);
    pthread_cond_destroy(&notifier->available);
    pthread_mutex_destroy(&notifier->mutex);
    notifier->initialized = false;
}
