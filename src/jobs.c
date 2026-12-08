#include "jobs.h"
#include "execute.h"
#include "dispatch.h"
#include "hop.h"
#include "reveal.h"
#include "peek.h"
#include "locate.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <sys/wait.h>
#include <sys/types.h>

extern shellState *g_shell_for_jobs;

static Job *job_head = NULL; //pointer to first job
static Job *job_tail = NULL; // last job
static int next_job_number = 1; // job number global throughout one execution of shell

#define MAX_PENDING 64

Job* jobs_get_job_by_id(int job_number) {
    Job* job = job_head;
    while (job != NULL) {
        if (job->job_number == job_number) return job;
        job = job->next;
    }
    return NULL;
}

static void (*reprompt_cb)(void) = NULL; // pointer to a function that prints the shell prompt
static volatile sig_atomic_t foreground_busy = 0; // 1 if job in fg else 0
// data type: guaranteed to be read/written unexpectedly so the signal handler can safely access it
static volatile sig_atomic_t pending_reap = 0;
static char pending_messages[MAX_PENDING][256];
static int pending_count = 0;

static int run_child_builtin(int argc, char **argv) {
    if (strcmp(argv[0], "hop") == 0) return hop(g_shell_for_jobs, argc - 1, argv + 1);
    if (strcmp(argv[0], "reveal") == 0) return reveal(g_shell_for_jobs, argc - 1, argv + 1);
    if (strcmp(argv[0], "peek") == 0) return execute_peek(argc - 1, argv + 1);
    if (strcmp(argv[0], "locate") == 0) return execute_locate(argc - 1, argv + 1);
    if (strcmp(argv[0], "activities") == 0) {
        jobs_print_activities();
        return 0;
    }
    return -999; //not a builtin
}

static void block_sigchld(sigset_t *old) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD); // add sigchld to set
    sigprocmask(SIG_BLOCK, &set, old); // union of set annd old is blocked
}
// temporarily blocks SIGCHLD so the handler cannot run while modifying the job list

static void restore_mask(sigset_t *old) {
    sigprocmask(SIG_SETMASK, old, NULL); // set of blocked signals is set to old
}
// puts the previous signal mask back, so SIGCHLD can be delivered normally again.

static Job *job_register(pid_t *pids, char **process_names, char **full_commands, int num_pids, int output_temp_fd, int *output_fds, int output_count) {
    Job *job = malloc(sizeof(Job));
    if (job == NULL) return NULL;

    job->pids = pids;
    job->process_names = process_names;
    job->full_commands = full_commands; 
    job->proc_state = malloc((size_t)num_pids * sizeof(char));

    if (job->proc_state == NULL) {
        free(job);
        return NULL;
    }
    for (int i = 0; i < num_pids; i++) job->proc_state[i] = 'R';

    job->leader_recorded = 0;
    job->leader_exited_ok = 0;
    job->num_pids = num_pids;
    job->alive_count = num_pids;
    job->leader_pid = pids[0];
    job->output_temp_fd = output_temp_fd;
    job->output_fds = output_fds;
    job->output_count = output_count;
    job->next = NULL;
    job->job_number = next_job_number++;

    if (job_tail == NULL) job_head = job_tail = job;
    else {
        job_tail->next = job;
        job_tail = job;
    }
    return job;
}

static void job_remove(Job *target) {
    Job *prev = NULL;
    Job *cur = job_head;

    while (cur != NULL) {
        if (cur == target) {
            if (prev == NULL) {
                job_head = cur->next;
            } else {
                prev->next = cur->next;
            }
            if (job_tail == cur) {
                job_tail = prev;
            }
            return;
        }
        prev = cur;
        cur = cur->next;
    }
}

static void free_job(Job *job) {
    free(job->pids);
    for (int i = 0; i < job->num_pids; i++) {
        free(job->process_names[i]);
    }
    free(job->process_names);
    free(job->proc_state);
    free(job->output_fds);
    
    if (job->full_commands) {
        for (int i = 0; i < job->num_pids; i++) {
            if (job->full_commands[i]) {
                free(job->full_commands[i]);
            }
        }
        free(job->full_commands);
    }

    free(job);
}

void jobs_free_job_public(Job* target) { 
    free_job(target); 
}

static void reap_registered_children(void) {
    Job *job = job_head;

    while (job != NULL) {
        Job *next_job = job->next;

        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] <= 0) {
                continue;
            }

            int status;
            pid_t r = waitpid(job->pids[i], &status, WNOHANG | WUNTRACED);

            if (r > 0) {
                if (WIFSTOPPED(status)) {
                    job->proc_state[i] = 'S';
                    continue;
                }
                if (WIFCONTINUED(status)) {
                    job->proc_state[i] = 'R';
                    continue;
                }

                job->alive_count--;
                job->pids[i] = -1;

                if (i == 0) {
                    job->leader_recorded = 1;
                    job->leader_exited_ok = WIFEXITED(status);
                }
            }
        }

        if (job->alive_count <= 0) {
            if (job->output_temp_fd != -1) {
                for (int k = 0; k < job->output_count; k++) {
                    if (lseek(job->output_temp_fd, 0, SEEK_SET) == (off_t)-1) {
                        break;
                    }
                    copy_file(job->output_temp_fd, job->output_fds[k]);
                }
                close(job->output_temp_fd);
                job->output_temp_fd = -1;
            }

            for (int k = 0; k < job->output_count; k++) {
                close(job->output_fds[k]);
            }
            job->output_count = 0;

            const char *result = (job->leader_recorded && job->leader_exited_ok) ? "exited normally" : "exited abnormally";
            const char *name = job->process_names[0] ? job->process_names[0] : "?";

            char buf[256];
            int len = snprintf(buf, sizeof(buf), "%s with pid %d %s\n", name, (int)job->leader_pid, result);

            if (len > 0) {
                if (foreground_busy) {
                    if (pending_count < MAX_PENDING) {
                        memcpy(pending_messages[pending_count], buf, sizeof(buf));
                        pending_count++;
                    }
                } else {
                    write(STDOUT_FILENO, buf, (size_t)len);
                    // if (reprompt_cb != NULL) {
                    //     reprompt_cb();
                    // }
                }
            }

            job_remove(job);
            free_job(job);
        }

        job = next_job;
    }
}

static void sigchld_handler(int sig) {
    (void)sig;
    
    pending_reap = 1;
}

void jobs_init(void) { // set sigchld for all 
    struct sigaction sa;

    sa.sa_handler = sigchld_handler; // when SIGCHLD occurs call sigchld_handler
    sigemptyset(&sa.sa_mask); 

    sa.sa_flags = 0;

    sigaction(SIGCHLD, &sa, NULL);
}

void jobs_set_reprompt_callback(void (*callback)(void)) {
    reprompt_cb = callback;
}

void jobs_set_foreground_busy(int busy) {
    foreground_busy = busy;
}

void jobs_flush_pending(void) {
    char local[MAX_PENDING][256];
    int count;

    sigset_t old;
    block_sigchld(&old);

    if (pending_reap) {
        reap_registered_children();
        pending_reap = 0;
    }

    count = pending_count;
    for (int i = 0; i < count; i++) {
        memcpy(local[i], pending_messages[i], sizeof(local[i]));
    }
    pending_count = 0;

    restore_mask(&old);

    for (int i = 0; i < count; i++) {
        write(STDOUT_FILENO, local[i], strlen(local[i]));
    }
}

void jobs_print_activities(void) {
    sigset_t old;
    block_sigchld(&old);

    Job *job = job_head;

    while (job != NULL) {
        printf("[%d] pgid %d\n", job->job_number, (int)job->leader_pid);

        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] <= 0) {
                continue; 
            }

            const char* name;
            if (job->process_names[i]) {
                name = job->process_names[i];
            }
            else name = "?";
            
            const char *state;
            if(job->proc_state[i] == 'S') {
                state = "Stopped";
            } 
            else state = "Running";

            printf("  %d %s %s\n", (int)job->pids[i], name, state);
        }

        job = job->next;
    }

    restore_mask(&old);
}

static int segment_has_pipe(Token *seg_start, Token *seg_boundary) {
    Token *cur = seg_start;

    while (cur != NULL && cur != seg_boundary) {
        if (cur->type == TOKEN_PIPE) {
            return 1;
        }
        cur = cur->next;
    }

    return 0;
}

void jobs_remove_job_public(Job* target) {
    job_remove(target);
}

static int launch_background_single(Token *seg_start) {
    int argc = 0;
    char **argv = build_argv(seg_start, &argc); // keep arguments ready for execv

    if (argv == NULL) {
        fprintf(stderr, "cshell: invalid command\n");
        return -1;
    }

    int is_builtin = (strcmp(argv[0], "hop") == 0 || strcmp(argv[0], "reveal") == 0 ||
     strcmp(argv[0], "peek") == 0 || strcmp(argv[0], "locate") == 0 ||  strcmp(argv[0], "activities") == 0);
    char executable[PATH_MAX];
    
    if (!is_builtin && find_command(argv[0], executable, sizeof(executable)) == -1) {
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        return -1;
    }


    int has_input = 0;
    Token *curr = seg_start;

    while (curr != NULL) {
        if (curr->type == TOKEN_LT) {
            has_input = 1;
            break;
        }
        if (curr->type == TOKEN_PIPE || curr->type == TOKEN_SEMI || curr->type == TOKEN_AMP) {
            break;
        }
        curr = curr->next;
    }

    int input_fd = -1;

    if (has_input) {
        int r = prepare_input(seg_start, &input_fd);
        if (r == -2) {
            fprintf(stderr, "cshell: no such file or directory\n");
            free(argv);
            return -1;
        }
        if (r == -1) {
            fprintf(stderr, "cshell: input redirection failed\n");
            free(argv);
            return -1;
        }
    }

    int *output_fds = NULL;
    int output_count = 0;

    if (prepare_output(seg_start, &output_fds, &output_count) != 0) {
        fprintf(stderr, "cshell: unable to create file for writing\n");
        if (input_fd != -1) close(input_fd);
        free(argv);
        return -1;
    }

    int output_temp_fd = -1;

    if (output_count > 0) {
        char tmpl[] = "/tmp/cshell-output-XXXXXX";
        output_temp_fd = mkstemp(tmpl);

        if (output_temp_fd == -1) {
            fprintf(stderr, "cshell: unable to create file for writing\n");
            if (input_fd != -1) close(input_fd);
            for (int i = 0; i < output_count; i++) close(output_fds[i]);
            free(output_fds);
            free(argv);
            return -1;
        }
        unlink(tmpl);
    }
// same as execute normal
    sigset_t old_mask; // sigset data type represent signals
    block_sigchld(&old_mask); // old_mask will store the shell's current signal mask

    // SIGCHLD is sent to the shell when one of its child processes exits stops continues
    // we block it here so that we can fork child and register it as a job

    // int sync_pipe[2];
    // pipe(sync_pipe);
    pid_t pid = fork(); // create child

    if (pid == -1) {
        perror("cshell: fork");
        restore_mask(&old_mask); // if fails

        if (input_fd != -1) close(input_fd);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) {
            close(output_fds[i]);
        }
        free(output_fds);
        free(argv);
        return -1;
    }

    if (pid == 0) { //child
        sigset_t empty;
        sigemptyset(&empty); //make it contain no signals
        sigprocmask(SIG_SETMASK, &empty, NULL); // replace the child's current blocked signal mask with the empty set

        signal(SIGINT, SIG_DFL);
        signal(SIGTSTP, SIG_DFL);
        signal(SIGTTIN, SIG_DFL); // Allows process to be Stopped
        signal(SIGTTOU, SIG_DFL);
        // SIGTTIN Normally sent to a background process group that tries to read from the terminal

        //SIGTTOU Normally sent to a background process group that tries to perform certain terminal operations
        //ignore them so can manage process groups/job control without itself getting stopped unexpectedly.

        // close(sync_pipe[1]);
        // char buf;
        // read(sync_pipe[0], &buf, 1);   // blocks until parent closes/writes
        // close(sync_pipe[0]);
        setpgid(0, 0); // put child into own process group

        if (input_fd != -1) {
            dup2(input_fd, STDIN_FILENO); 
            close(input_fd);
        } 

        if (output_temp_fd != -1) {
            dup2(output_temp_fd, STDOUT_FILENO);
            close(output_temp_fd);
        }

        if (is_builtin) {
            int res = run_child_builtin(argc, argv);
            free(argv);
            _exit((res == -1) ? 1 : res); // Exit child safely with code
        } else {
            execv(executable, argv);
            fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
            free(argv);
            _exit(1);
        }

        execv(executable, argv);
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        _exit(1);
    }

    // child done setpgid back to parent
    setpgid(pid, pid);

    if (input_fd != -1) close(input_fd);

    pid_t *pids = malloc(sizeof(pid_t)); // allocate pid array
    char** process_names;
    char** full_commands = malloc(sizeof(char *));

    if (pids != NULL)
        process_names = malloc(sizeof(char *));
    else
        process_names = NULL; // allocate space for process name 

    if (pids == NULL || process_names == NULL) { // in case any allocation fails
        restore_mask(&old_mask);
        free(pids);
        free(process_names);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) close(output_fds[i]);
        free(output_fds);
        free(argv);
        return -1;
    }

    pids[0] = pid; // set to parent pid
    process_names[0] = strdup(argv[0]); // save separate copy of string to precoessnames
    full_commands[0] = join_argv(argv, argc);

    Job *job = job_register(pids, process_names, full_commands, 1, output_temp_fd, output_fds, output_count);
    // saves child as a background job

    restore_mask(&old_mask);

    if (job == NULL) {
        free(pids);
        free(process_names[0]);
        free(process_names);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) close(output_fds[i]);
        free(output_fds);
    } 
    else {
        printf("[%d] %d\n", job->job_number, (int)pid);
        fflush(stdout);
        // close(sync_pipe[1]);           // releases the child
        // close(sync_pipe[0]);
    }

    free(argv);
    return 0;
}

static int launch_background_pipeline(Token *tokens) { // both pipeline and &
    int stage_count = 1;
    Token *current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_PIPE) stage_count++;
        if (current->type == TOKEN_SEMI || current->type == TOKEN_AMP) break;
        current = current->next;
    } // count how many pipeline stages

    int pipe_count = stage_count - 1; // no of pipes
    int (*pipes)[2] = NULL; // pipes array every elem has 2 file descriptors

    if (pipe_count > 0) {
        pipes = malloc((size_t)pipe_count * sizeof(*pipes));

        if (pipes == NULL) {
            fprintf(stderr, "cshell: memory allocation failed\n");
            return -1;
        }

        for (int i = 0; i < pipe_count; i++) {
            if (pipe(pipes[i]) == -1) {
                for (int j = 0; j < i; j++) {
                    close(pipes[j][0]);
                    close(pipes[j][1]);
                }
                free(pipes);
                return -1;
            }
        }
    }

    pid_t *pids = malloc((size_t)stage_count * sizeof(pid_t));
    char **process_names;
    if (pids != NULL) {
        process_names = malloc((size_t)stage_count * sizeof(char *));
    } 
    else process_names = NULL;

    char **full_commands = malloc((size_t)stage_count * sizeof(char *));
    
    if (pids == NULL || process_names == NULL) {
        fprintf(stderr, "cshell: memory allocation failed\n");
        for (int i = 0; i < pipe_count; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }
        free(pipes);
        free(pids);
        free(process_names);
        return -1;
    }

    for (int i = 0; i < stage_count; i++) {
        process_names[i] = NULL;
    }

    Token *stage_start = tokens;

    sigset_t old_mask;
    block_sigchld(&old_mask);

    //int sync_pipe[2];

    for (int stage = 0; stage < stage_count; stage++) {
        Token *stage_end = find_stage_end(stage_start);

        int argc = 0;
        char **argv = build_argv(stage_start, &argc);

        if (argv == NULL) {
            fprintf(stderr, "cshell: invalid command\n");
            restore_mask(&old_mask);
            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }
            free(pids);
            for (int i = 0; i < stage_count; i++) free(process_names[i]);
            free(process_names);
            free(pipes);
            return -1;
        }

        process_names[stage] = strdup(argv[0]);
        full_commands[stage] = join_argv(argv, argc);

        int is_builtin = (strcmp(argv[0], "hop") == 0 || strcmp(argv[0], "reveal") == 0 ||
         strcmp(argv[0], "peek") == 0 || strcmp(argv[0], "locate") == 0 || strcmp(argv[0], "activities") == 0);

        char executable[PATH_MAX];

        int command_found = 0;

        if (!is_builtin) {
            command_found = find_command(argv[0], executable, sizeof(executable));
        }

        int has_input = 0;
        Token *check_token = stage_start;

        while (check_token != NULL && check_token != stage_end) {
            if (check_token->type == TOKEN_LT) {
                has_input = 1;
                break;
            }
            check_token = check_token->next;
        }

        // pipe(sync_pipe);
        pid_t pid = fork();

        // basically 
        // block sigchld -> fork children -> register job -> unblock sigchld

        if (pid == -1) {
            perror("cshell: fork");
            free(argv);
            restore_mask(&old_mask);
            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }
            free(pids);
            for (int i = 0; i < stage_count; i++) free(process_names[i]);
            free(process_names);
            free(pipes);
            return -1;
        }

        if (pid == 0) {
            sigset_t empty;
            sigemptyset(&empty);
            sigprocmask(SIG_SETMASK, &empty, NULL);
            // The child inherited the shell's blocked SIGCHLD mask restores the empty signal mask.

            signal(SIGINT, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);
            signal(SIGTTIN, SIG_DFL); //allows process to be Stopped
            signal(SIGTTOU, SIG_DFL);

            // close(sync_pipe[1]);
            // char buf;
            // read(sync_pipe[0], &buf, 1);   // blocks until parent closes/writes
            // close(sync_pipe[0]);

            if (stage == 0) {
                setpgid(0, 0);
            } 
            else {
                setpgid(0, pids[0]);
            }

            if (stage > 0) {
                if (dup2(pipes[stage - 1][0], STDIN_FILENO) == -1) {
                    perror("cshell: dup2");
                    _exit(1);
                }
            }
            // no prev pipe no stdin connection

            if (stage < pipe_count) {
                if (dup2(pipes[stage][1], STDOUT_FILENO) == -1) {
                    perror("cshell: dup2");
                    _exit(1);
                }
            }

            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }

            if (has_input) {
                int input_fd = -1;
                int result = prepare_input(stage_start, &input_fd);

                if (result == -2) {
                    fprintf(stderr, "cshell: no such file or directory\n");
                    free(argv);
                    _exit(1); //terminates immediately
                }
                if (result == -1) {
                    fprintf(stderr, "cshell: input redirection failed\n");
                    free(argv);
                    _exit(1);
                }

                if (dup2(input_fd, STDIN_FILENO) == -1) {
                    perror("cshell: dup2");
                    close(input_fd);
                    free(argv);
                    _exit(1);
                }
                close(input_fd);
            }

            Token *output_token = stage_start;

            while (output_token != NULL && output_token != stage_end) {
                if (output_token->type == TOKEN_GT || output_token->type == TOKEN_GTGT) {
                    Token *filename = output_token->next;
                    int flags;
                    if (output_token->type == TOKEN_GT) {
                        flags = (O_WRONLY | O_CREAT | O_TRUNC);
                    }
                    else {
                        flags = (O_WRONLY | O_CREAT | O_APPEND);
                    }

                    int fd = open(filename->value, flags, 0644);

                    if (fd == -1) {
                        fprintf(stderr, "cshell: unable to create file for writing\n");
                        free(argv);
                        _exit(1);
                    }

                    if (dup2(fd, STDOUT_FILENO) == -1) {
                        perror("cshell: dup2");
                        close(fd);
                        free(argv);
                        _exit(1);
                    }
                    close(fd);
                    // break;
                }
                output_token = output_token->next;
            }

            if (is_builtin) {
                int res = run_child_builtin(argc, argv);
                free(argv);
                _exit((res == -1) ? 1 : res);
            } 
            else {
                if (command_found == -1) {
                    fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
                    free(argv);
                    _exit(1);
                }

                execv(executable, argv); // Only run execv on real files

                fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
                free(argv);
                _exit(1);
            }
        }

        pids[stage] = pid;

        if (stage == 0) { // process group set by parent
            setpgid(pid, pid);
        } 
        else {
            setpgid(pid, pids[0]);
        }

        free(argv);

        if (stage_end != NULL && stage_end->type == TOKEN_PIPE) {
            stage_start = stage_end->next;
        }
    }

    for (int i = 0; i < pipe_count; i++) {
        close(pipes[i][0]);
        close(pipes[i][1]);
    }
    free(pipes);

    // Update the function call
    Job *job = job_register(pids, process_names, full_commands, stage_count, -1, NULL, 0);
    //registers whole pipeline as one job

    restore_mask(&old_mask);
// restore, shell allows sigchld again
    if (job == NULL) {
        free(pids);
        for (int i = 0; i < stage_count; i++) free(process_names[i]);
        free(process_names);
    } 
    else {
        printf("[%d] %d\n", job->job_number, (int)pids[0]);
        fflush(stdout);
    //     close(sync_pipe[1]);           // releases the child
    //     close(sync_pipe[0]);
    }

    return 0;
}

int execute_group(Token *tokens) {
    Token *seg_start = tokens;

    while (seg_start != NULL && seg_start->type == TOKEN_WORD) {
        Token *cur = seg_start;
        Token *amp = NULL;

        while (cur != NULL) {
            if (cur->type == TOKEN_AMP) {
                amp = cur;
                break;
            }
            if (cur->type == TOKEN_SEMI) {
                break;
            }
            cur = cur->next;
        }

        if (amp != NULL) { // amp detected
            if (segment_has_pipe(seg_start, amp)) { //check for pipe bw start and amp
                launch_background_pipeline(seg_start);
            } 
            else {
                launch_background_single(seg_start); // only & so its supposed to run in background without waiting
            }
            seg_start = amp->next;
        } 
        else {
            execute_command(seg_start); // neither so call normal 
            return 0;
        }
    }

    return 0;
}

// SIGCHLD is a signal sent to parent  when one of its children is finished/stopped

int jobs_has_stopped(void) {
    Job *job = job_head;
    while (job != NULL) {
        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] > 0 && job->proc_state[i] == 'S') {
                return 1;
            }
        }
        job = job->next;
    }
    return 0;
}

void jobs_kill_all_sighup(void) {
    Job *job = job_head;
    while (job != NULL) {
        if (job->leader_pid > 0) {
            kill(-job->leader_pid, SIGHUP); 
        }
        job = job->next;
    }
}

void jobs_register_stopped(pid_t *pids, char **process_names, char **full_commands, int num_pids, int out_tmp, int *out_fds, int out_count) {
    Job *job = job_register(pids, process_names, full_commands, num_pids, out_tmp, out_fds, out_count);
    if (job != NULL) {
        for (int i = 0; i < num_pids; i++) job->proc_state[i] = 'S'; 
        
        printf("[%d] + Stopped    ", job->job_number);
        for (int i = 0; i < num_pids; i++) {
            printf("%s", full_commands[i] ? full_commands[i] : "?");
            if (i < num_pids - 1) printf(" | ");
        }
        printf("\n");
        fflush(stdout);
    }
}

int jobs_is_pid_tracked(pid_t pid) {
    Job *job = job_head;
    while (job != NULL) {
        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] == pid) return 1;
        }
        job = job->next;
    }
    return 0;
}