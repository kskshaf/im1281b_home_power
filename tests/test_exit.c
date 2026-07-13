#include "exit.h"

#include <signal.h>
#include <stdio.h>
#include <string.h>

int main(void)
{
    struct sigaction action;

    memset(&action, 0, sizeof(action));
    action.sa_handler = signal_handler;
    sigemptyset(&action.sa_mask);
    if (sigaction(SIGINT, &action, NULL) != 0 ||
        sigaction(SIGTERM, &action, NULL) != 0) {
        perror("sigaction");
        return 1;
    }

    keep_running = 1;
    if (raise(SIGTERM) != 0 || raise(SIGINT) != 0 || raise(SIGTERM) != 0) {
        perror("raise");
        return 1;
    }
    if (keep_running != 0) {
        fputs("signal handler did not request shutdown\n", stderr);
        return 1;
    }

    puts("exit tests passed");
    return 0;
}
