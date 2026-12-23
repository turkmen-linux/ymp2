#include <limits.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <core/variable.h>
#include <core/ymp.h>
#include <sys/sysinfo.h>
#include <utils/jobs.h>

typedef struct _worker_job {
    jobs *j;
    int id;
} worker_job;

static void *worker_thread(void *arg) {
    worker_job *jb = (worker_job *) arg;
    jobs *j = jb->j;
    // Each worker handles a fixed stride of the job array, allowing the job
    // list to be executed without a shared work counter.
    for (int i = jb->id; i < j->total; i += j->parallel) {
        // Check the shared failure flag under the lock before starting a job.
        pthread_mutex_lock(&j->lock);
        bool stop = j->failed && j->fail_stop;
        pthread_mutex_unlock(&j->lock);
        if (stop) {
            return NULL;
        }
        if (j->jobs[i].call((void *) j->jobs[i].ctx, (void *) j->jobs[i].args) > 0) {
            // Record failure atomically and snapshot fail_stop before unlocking.
            pthread_mutex_lock(&j->lock);
            j->failed = true;
            bool fail_stop = j->fail_stop;
            pthread_mutex_unlock(&j->lock);
            if (fail_stop) {
                return NULL;
            }
        }
        // Update the completion counter under the same lock.
        pthread_mutex_lock(&j->lock);
        j->finished++;
        pthread_mutex_unlock(&j->lock);
    }
    return NULL;
}

visible void jobs_unref(jobs *j) {
    // Accept NULL so cleanup paths can unconditionally release a manager.
    if (!j) {
        return;
    }
    free(j->jobs);
    pthread_cond_destroy(&j->cond);
    pthread_mutex_destroy(&j->lock);
    free(j);
}

visible void jobs_add(jobs *j, callback call, void *ctx, void *args, ...) {
    if (!j) {
        return;
    }
    if (j->total >= j->max) {
        // Grow into a temporary pointer so allocation failure keeps the
        // existing job array valid and marks the manager as failed.
        int new_max = j->max + 32;
        job *new_jobs = (job *) realloc(j->jobs, sizeof(job) * (size_t) new_max);
        if (!new_jobs) {
            j->failed = true;
            return;
        }
        j->jobs = new_jobs;
        j->max = new_max;
    }
    job new_job;
    new_job.call = call;
    new_job.args = args;
    new_job.ctx = ctx;
    new_job.id = j->total;
    j->jobs[j->total++] = new_job;
    j->current++;
    pthread_cond_signal(&j->cond);
}

visible void jobs_run(jobs *j) {
    if (!j || j->parallel <= 0) {
        return;
    }
    // Allocate all per-worker state in one block each, including a flag array
    // so only successfully created threads are joined.
    pthread_t *threads = (pthread_t *) calloc((size_t) j->parallel, sizeof(pthread_t));
    bool *started = (bool *) calloc((size_t) j->parallel, sizeof(bool));
    worker_job *jb = (worker_job *) calloc((size_t) j->parallel, sizeof(worker_job));
    if (!threads || !started || !jb) {
        free(threads);
        free(started);
        free(jb);
        j->failed = true;
        return;
    }
    for (int i = 0; i < j->parallel; ++i) {
        jb[i].j = j;
        jb[i].id = i;
        if (pthread_create(&threads[i], NULL, worker_thread, (void *) &jb[i]) == 0) {
            started[i] = true;
        } else {
            // A missing worker is a failure, but continue joining the others.
            pthread_mutex_lock(&j->lock);
            j->failed = true;
            pthread_mutex_unlock(&j->lock);
        }
    }
    for (int i = 0; i < j->parallel; ++i) {
        if (started[i]) {
            pthread_join(threads[i], NULL);
        }
    }
    free(jb);
    free(started);
    free(threads);
}

visible jobs *jobs_new() {
    jobs *j = (jobs *) calloc(1, sizeof(jobs));
    if (!j) {
        return NULL;
    }
    j->max = 32;
    j->current = 0;
    j->finished = 0;
    j->total = 0;
    j->parallel = get_nprocs_conf();
    j->failed = false;
    j->fail_stop = true;
    j->jobs = (job *) calloc((size_t) j->max, sizeof(job));
    // Initialize synchronization primitives only after all allocations succeed.
    if (!j->jobs) {
        free(j);
        return NULL;
    }
    pthread_cond_init(&j->cond, NULL);
    pthread_mutex_init(&j->lock, NULL);
    return j;
}
