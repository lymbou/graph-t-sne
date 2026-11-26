#ifndef HW1_PARALLEL_CLI_H
#define HW1_PARALLEL_CLI_H
#include "work.h"

typedef struct {
    int step;
    const char *label, *csv_name;
    void *context;
    int (*initialize)(void *, int, executor_t *);
    int (*finish)(void *); /* May be NULL for a runtime-managed team. */
} parallel_backend_t;

/* Shared reading, numerical checks and output; each backend owns its threads. */
int parallel_cli(int argc, char **argv, const parallel_backend_t *backend);
#endif
