#include "notifier.h"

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

typedef struct {
    pthread_mutex_t mutex;
    pthread_cond_t condition;
    MonitorEvent received[NOTIFIER_QUEUE_CAPACITY + 1U];
    size_t count;
    bool blocked;
    bool release;
    pthread_t worker_thread;
} HandlerContext;

static int capture_event(const MonitorEvent *event, void *argument)
{
    HandlerContext *context = argument;

    pthread_mutex_lock(&context->mutex);
    context->worker_thread = pthread_self();
    if (context->count < NOTIFIER_QUEUE_CAPACITY + 1U) {
        context->received[context->count] = *event;
    }
    context->count++;
    context->blocked = true;
    pthread_cond_broadcast(&context->condition);
    while (!context->release) {
        pthread_cond_wait(&context->condition, &context->mutex);
    }
    pthread_mutex_unlock(&context->mutex);
    return 0;
}

static void context_init(HandlerContext *context, bool release)
{
    memset(context, 0, sizeof(*context));
    pthread_mutex_init(&context->mutex, NULL);
    pthread_cond_init(&context->condition, NULL);
    context->release = release;
}

static void context_destroy(HandlerContext *context)
{
    pthread_cond_destroy(&context->condition);
    pthread_mutex_destroy(&context->mutex);
}

static void test_order_and_event_copy(void)
{
    HandlerContext context;
    Notifier notifier;
    MonitorEvent event = {0};

    context_init(&context, true);
    EXPECT(notifier_init(&notifier, capture_event, &context) == NOTIFIER_OK);
    EXPECT(notifier_start(&notifier) == NOTIFIER_OK);

    for (int index = 0; index < 3; index++) {
        event.new_state = index;
        event.measurement.power = (float)(100 + index);
        EXPECT(notifier_enqueue(&notifier, &event) == NOTIFIER_OK);
    }
    event.new_state = 99;
    event.measurement.power = 999.0f;

    EXPECT(notifier_stop(&notifier) == NOTIFIER_OK);
    EXPECT(context.count == 3U);
    for (int index = 0; index < 3; index++) {
        EXPECT(context.received[index].new_state == index);
        EXPECT(context.received[index].measurement.power ==
               (float)(100 + index));
    }
    EXPECT(!pthread_equal(context.worker_thread, pthread_self()));
    EXPECT(notifier_enqueue(&notifier, &event) == NOTIFIER_STOPPED);
    notifier_destroy(&notifier);
    context_destroy(&context);
}

static void test_bounded_queue(void)
{
    HandlerContext context;
    Notifier notifier;
    MonitorEvent event = {0};

    context_init(&context, false);
    EXPECT(notifier_init(&notifier, capture_event, &context) == NOTIFIER_OK);
    EXPECT(notifier_start(&notifier) == NOTIFIER_OK);
    EXPECT(notifier_enqueue(&notifier, &event) == NOTIFIER_OK);

    pthread_mutex_lock(&context.mutex);
    while (!context.blocked) {
        pthread_cond_wait(&context.condition, &context.mutex);
    }
    pthread_mutex_unlock(&context.mutex);

    for (size_t index = 0U; index < NOTIFIER_QUEUE_CAPACITY; index++) {
        event.new_state = (int)index;
        EXPECT(notifier_enqueue(&notifier, &event) == NOTIFIER_OK);
    }
    EXPECT(notifier_enqueue(&notifier, &event) == NOTIFIER_FULL);

    pthread_mutex_lock(&context.mutex);
    context.release = true;
    pthread_cond_broadcast(&context.condition);
    pthread_mutex_unlock(&context.mutex);
    EXPECT(notifier_stop(&notifier) == NOTIFIER_OK);
    EXPECT(context.count == NOTIFIER_QUEUE_CAPACITY + 1U);
    notifier_destroy(&notifier);
    context_destroy(&context);
}

int main(void)
{
    test_order_and_event_copy();
    test_bounded_queue();

    if (failures != 0) {
        fprintf(stderr, "%d notifier test(s) failed\n", failures);
        return 1;
    }
    puts("notifier tests passed");
    return 0;
}
