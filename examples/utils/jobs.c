#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>

#include <utils/jobs.h>

// Example callback function
int example_callback(void *args) {
    int *num = (int *) args;
    printf("Job executed with argument: %d\n", *num);
    return 0;
}

// Queue ten parallel jobs, run them, and clean up caller-owned arguments.
int main() {
    // Create a new job manager
    jobs *job_manager = jobs_new();
    if (job_manager == NULL) {
        fprintf(stderr, "Failed to create job manager\n");
        return EXIT_FAILURE;
    }

    // Add jobs to the job manager; each stores a pointer to its integer arg.
    int *args[10];
    for (int i = 0; i < 10; i++) {
        int *arg = calloc(1, sizeof(int));
        if (!arg) {
            return EXIT_FAILURE;
        }
        args[i] = arg;
        *arg = i;  // Set the argument for the job
        jobs_add(job_manager, (callback) example_callback, arg, NULL);
    }

    // Run the jobs in the job manager
    jobs_run(job_manager);

    // The job manager does not own the arguments passed to jobs_add
    for (int i = 0; i < 10; i++) {
        free(args[i]);
    }

    // Release the resources used by the job manager
    jobs_unref(job_manager);

    return EXIT_SUCCESS;
}
