#include "ping.h"
#include "jobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/types.h>
#include <errno.h>

int execute_ping(int argc, char **argv) {
    if (argc != 2) {
        fprintf(stderr, "ping: invalid syntax\n");
        return -1;
    }

    char *endptr;
    long sig_val = strtol(argv[1], &endptr, 10);
    if (*endptr != '\0' || sig_val < 0) {
        fprintf(stderr, "ping: invalid syntax\n");
        return -1;
    }

    int sig_to_send = sig_val % 64;
    const char *target_str = argv[0];
    pid_t target_pid = -1;

    if (target_str[0] == '%') {
        int job_num = atoi(&target_str[1]);
        Job *job = jobs_get_job_by_id(job_num);
        
        if (job == NULL) {
            fprintf(stderr, "ping: no such process found\n");
            return -1;
        }
        
        target_pid = -job->leader_pid; 
    } 

    else {
        pid_t pid = atoi(target_str);
        
        if (!jobs_is_pid_tracked(pid)) {
            fprintf(stderr, "ping: no such process found\n");
            return -1;
        }
        
        target_pid = pid;
    }

    if (kill(target_pid, sig_to_send) == -1) {
        if (errno == ESRCH) {
        fprintf(stderr, "ping: no such process found\n");
        } 
        else {
            perror("ping: kill");
        }
        return -1;
    }

    printf("Sent signal %ld to %s\n", sig_val, target_str);
    return 0;
}