#include "resume.h"
#include "jobs.h"
#include "terminal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <signal.h>
#include <unistd.h>
#include <sys/wait.h>
#include <errno.h>

static volatile sig_atomic_t resume_timeout_fired = 0;

static void alarm_handler(int sig) {
    (void)sig;
    resume_timeout_fired = 1;
}

int execute_resume(int argc, char** argv) {
    if (argc < 2 || argv[0][0] != '%') {
        fprintf(stderr, "resume: invalid syntax\n");
        return -1;
    }

    int target_job = atoi(&argv[0][1]);
    int is_fg = 0;
    int timeout_sec = 0;

    if (strcmp(argv[1], "fg") == 0) {
        is_fg = 1;
        if (argc >= 4 && strcmp(argv[2], "--timeout") == 0) {
            timeout_sec = atoi(argv[3]);
            if (timeout_sec <= 0) {
                fprintf(stderr, "resume: invalid syntax\n");
                return -1;
            }
        } else if (argc > 2) {
            fprintf(stderr, "resume: invalid syntax\n");
            return -1; //catches trailing garbage
        }
    }
    else if (strcmp(argv[1], "bg") == 0) {
        if (argc > 2) {
            fprintf(stderr, "resume: invalid syntax\n");
            return -1;
        }
    }
    else {
        fprintf(stderr, "resume: invalid syntax\n");
        return -1;
    }

    Job* job = jobs_get_job_by_id(target_job);
    if (job == NULL) {
        fprintf(stderr, "resume: no such job\n");
        return -1;
    }

    struct sigaction sa, old_sa;
    if (timeout_sec > 0) {
        resume_timeout_fired = 0;
        sa.sa_handler = alarm_handler;
        sigemptyset(&sa.sa_mask);
        sa.sa_flags = 0; 
        sigaction(SIGALRM, &sa, &old_sa);
    }

    for (int i = 0; i < job->num_pids; i++) {
        if (job->pids[i] > 0) job->proc_state[i] = 'R';
    }

    if (is_fg) {
        for (int i = 0; i < job->num_pids; i++) {
            printf("%s", job->process_names[i] ? job->process_names[i] : "?");
            if (i < job->num_pids - 1) printf(" | ");
        }
    printf("\n");
    fflush(stdout);

    terminal_give_to_job(job->leader_pid);
    kill(-job->leader_pid, SIGCONT);

    if (timeout_sec > 0) alarm(timeout_sec);

    int is_stopped = 0;
    int timed_out_break = 0;                              // NEW

    for (int i = 0; i < job->num_pids && !timed_out_break; i++) {   // CHANGED condition
        if (job->pids[i] <= 0) continue;

        int status;
        pid_t w;

        for (;;) {                                        // NEW inner retry loop
            sigset_t block_mask, old_mask;
            sigemptyset(&block_mask);
            sigaddset(&block_mask, SIGCHLD);
            sigprocmask(SIG_BLOCK, &block_mask, &old_mask);

            w = waitpid(job->pids[i], &status, WUNTRACED);

            if (w == -1 && errno == EINTR) {
                if (resume_timeout_fired) {
                    sigprocmask(SIG_SETMASK, &old_mask, NULL);
                    timed_out_break = 1;
                    break;          // out of inner for(;;) only
                }
                sigprocmask(SIG_SETMASK, &old_mask, NULL);
                continue;           // spurious EINTR: retry same pid
            }

            if (w > 0) {
                if (WIFSTOPPED(status)) is_stopped = 1;
                else job->pids[i] = -1;
            }
            sigprocmask(SIG_SETMASK, &old_mask, NULL);
            break;                  // done with this pid
        }
    }

    if (timeout_sec > 0) {
        alarm(0);
        sigaction(SIGALRM, &old_sa, NULL);

        if (resume_timeout_fired) {
            fprintf(stderr, "resume: job timed out\n");
            kill(-job->leader_pid, SIGTERM);
            jobs_remove_job_public(job);
        }
    }

    if (is_stopped) {
        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] > 0) job->proc_state[i] = 'S';
        }
    }
    terminal_claim_for_shell();

} 
    else {
        printf("[%d] + Running    ", job->job_number);
        for (int i = 0; i < job->num_pids; i++) {
            printf("%s", job->process_names[i] ? job->process_names[i] : "?");
            if (i < job->num_pids - 1) printf(" | ");
        }
        printf("\n");
        fflush(stdout);

        kill(-job->leader_pid, SIGCONT);
    }
    return 0;
}