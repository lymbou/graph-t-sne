/* Experimental queue batching; baseline remains src/pthread_pool.c.
 * Only grain=1 dispatches claim multiple original jobs per mutex acquisition.
 * Callback ranges and per-worker scratch ownership stay unchanged. */
#include "pthread_pool.h"
#include "pthread_batch_policy.h"
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { struct pthread_pool *pool; int id; } worker_t;
struct pthread_pool {
    pthread_t *threads;
    worker_t *worker;
    pthread_mutex_t mutex;
    pthread_cond_t available, finished;
    int workers, created, stop, remaining, failed;
    uint64_t generation;
    int64_t next, count, grain, claim_size;
    work_fn function;
    void *argument;
};

static void *worker_main(void *argument) {
    worker_t *self=argument;
    pthread_pool_t *p=self->pool;
    uint64_t seen=0;
    pthread_mutex_lock(&p->mutex);
    for (;;) {
        /* A predicate loop handles both early and spurious wakeups. */
        while (!p->stop && seen==p->generation)
            pthread_cond_wait(&p->available,&p->mutex);
        if (p->stop) break;
        seen=p->generation;
        while (p->next<p->count && !p->failed) {
            int64_t begin=p->next;
            int64_t length=p->count-begin;
            if (length>p->claim_size) length=p->claim_size;
            int64_t end=begin+length;
            p->next=end;
            work_fn function=p->function;
            void *arg=p->argument;
            int64_t grain=p->grain;
            pthread_mutex_unlock(&p->mutex);
            int failed=0;
            /* One reservation, original callbacks: no shared scratch slot and
               no change to reduction blocks or per-cell arithmetic. */
            for (int64_t i=begin; i<end; ) {
                int64_t size=end-i;
                if (size>grain) size=grain;
                if (function(arg,self->id,i,i+size)) { failed=1; break; }
                i+=size;
            }
            pthread_mutex_lock(&p->mutex);
            if (failed) p->failed=1;
        }
        if (--p->remaining==0) pthread_cond_signal(&p->finished);
    }
    pthread_mutex_unlock(&p->mutex);
    return NULL;
}

static int dispatch(void *context, int64_t count, int64_t grain, work_fn fn, void *arg) {
    pthread_pool_t *p=context;
    pthread_mutex_lock(&p->mutex);
    p->next=0; p->count=count; p->grain=grain; p->function=fn; p->argument=arg;
    p->claim_size=grain*queue_batch_jobs(count,grain,p->workers);
    p->failed=0; p->remaining=p->workers; ++p->generation;
    pthread_cond_broadcast(&p->available);
    while (p->remaining) pthread_cond_wait(&p->finished,&p->mutex);
    int result=p->failed ? -1 : 0;
    pthread_mutex_unlock(&p->mutex);
    return result;
}

int pthread_pool_create(int workers, pthread_pool_t **out, executor_t *executor) {
    if (!out || !executor || workers<1 || workers>256) return -1;
    *out=NULL; *executor=(executor_t){0};
    pthread_pool_t *p=calloc(1,sizeof(*p));
    if (!p) return -1;
    p->workers=workers;
    p->threads=calloc((size_t)workers,sizeof(*p->threads));
    p->worker=calloc((size_t)workers,sizeof(*p->worker));
    if (!p->threads || !p->worker) goto fail;
    if (pthread_mutex_init(&p->mutex,NULL)) goto fail;
    if (pthread_cond_init(&p->available,NULL)) { pthread_mutex_destroy(&p->mutex); goto fail; }
    if (pthread_cond_init(&p->finished,NULL)) {
        pthread_cond_destroy(&p->available); pthread_mutex_destroy(&p->mutex); goto fail;
    }
    for (int i=0; i<workers; ++i) {
        p->worker[i]=(worker_t){p,i};
        int rc=pthread_create(&p->threads[i],NULL,worker_main,&p->worker[i]);
        if (rc) {
            fprintf(stderr,"pthread_create: %s\n",strerror(rc));
            pthread_pool_destroy(p);
            return -1;
        }
        ++p->created;
    }
    *out=p; *executor=(executor_t){.workers=workers,.context=p,.dispatch=dispatch};
    return 0;
fail:
    free(p->threads); free(p->worker); free(p);
    return -1;
}

int pthread_pool_destroy(pthread_pool_t *p) {
    if (!p) return 0;
    pthread_mutex_lock(&p->mutex);
    p->stop=1;
    pthread_cond_broadcast(&p->available);
    pthread_mutex_unlock(&p->mutex);
    for (int i=0; i<p->created; ++i) {
        int rc=pthread_join(p->threads[i],NULL);
        /* Do not free shared memory if a worker could still be running. */
        if (rc) { fprintf(stderr,"pthread_join: %s\n",strerror(rc)); return -1; }
    }
    pthread_cond_destroy(&p->finished); pthread_cond_destroy(&p->available);
    pthread_mutex_destroy(&p->mutex);
    free(p->threads); free(p->worker); free(p);
    return 0;
}
