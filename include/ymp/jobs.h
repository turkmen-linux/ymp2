#ifndef _ymp1_jobs_h
#define _ymp1_jobs_h

#include <pthread.h>

typedef struct _job {
    void (*callback)(void *, ...);
    void *args;
    void *ctx;
    int id;
} job;

typedef struct _jobs {
    job *jobs;
    int max;
    int current;
    int parallel;
    int finished;
    int total;
    pthread_cond_t cond;
} jobs;

#define MAX_JOB 1024 * 1024

void ymp1_jobs_unref(jobs *j);
void ymp1_jobs_add(jobs *j, void (*callback)(void *, ...), void *ctx, void *args, ...);
void ymp1_jobs_run(jobs *j);
jobs *ymp1_jobs_new(void);

#define jobs_unref ymp1_jobs_unref
#define jobs_add ymp1_jobs_add
#define jobs_run ymp1_jobs_run
#define jobs_new ymp1_jobs_new

#endif
