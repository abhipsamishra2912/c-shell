#ifndef JOBS_H
#define JOBS_H

#include "token.h"

#include <sys/types.h>

/* Call once at shell startup, before the main loop. Installs the
   SIGCHLD handler used to reap background jobs. */
void jobs_init(void);

/* Entry point used by execute_command when it sees a top-level '&'.
   Splits tokens on '&' into background jobs, and if there's a
   trailing command with no '&' after it, runs that one in the
   foreground (blocking) via execute_command. */
int execute_group(Token *tokens);
void jobs_set_reprompt_callback(void (*callback)(void));
void jobs_set_foreground_busy(int busy);
void jobs_flush_pending(void);

void jobs_print_activities(void);

int jobs_has_stopped();
void jobs_kill_all_sighup();
void jobs_register_stopped(pid_t *pids, char **process_names, char **full_commands, int num_pids, int out_tmp, int *out_fds, int out_count);

typedef struct Job {
    int job_number;
    pid_t *pids;
    char **process_names; // one per pid
    char *proc_state; 
    char** full_commands;
    int num_pids;
    int alive_count;
    pid_t leader_pid;     // also the pgid

    int leader_recorded;   /* NEW */
    int leader_exited_ok;

    // only used for non-pipeline background jobs
    int output_temp_fd;
    int *output_fds;
    int output_count;

    struct Job *next;
} Job;

Job* jobs_get_job_by_id(int job_number);
void jobs_remove_job_public(Job* target);

int jobs_is_pid_tracked(pid_t pid);

char* join_argv(char **argv, int argc);

void jobs_free_job_public(Job* target);

#endif