#include "jobs.h"
#include "execute.h"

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
#define MAX_PENDING 64

static void (*reprompt_cb)(void) = NULL;
static volatile sig_atomic_t foreground_busy = 0;
static char pending_messages[MAX_PENDING][256];
static int pending_count = 0;

typedef struct Job {
    int job_number;
    pid_t *pids;
    int num_pids;
    int alive_count;
    pid_t leader_pid;
    char *command_name;

    /* Only used for non-pipeline (single command) background jobs,
       which use the same "write to temp file, copy on completion"
       trick as the foreground path in execute.c. -1 / NULL / 0 when
       not applicable (e.g. pipelines, or no output redirection). */
    int output_temp_fd;
    int *output_fds;
    int output_count;

    struct Job *next;
} Job;

static Job *job_head = NULL;
static Job *job_tail = NULL;
static int next_job_number = 1;

static void block_sigchld(sigset_t *old) {
    sigset_t set;
    sigemptyset(&set);
    sigaddset(&set, SIGCHLD);
    sigprocmask(SIG_BLOCK, &set, old);
}

static void restore_mask(sigset_t *old) {
    sigprocmask(SIG_SETMASK, old, NULL);
}

/* Caller must already hold SIGCHLD blocked (see block_sigchld above)
   before calling this, and until it is done using the returned Job. */
static Job *job_register(pid_t *pids, int num_pids, const char *command_name,
                          int output_temp_fd, int *output_fds, int output_count) {
    Job *job = malloc(sizeof(Job));

    if (job == NULL) {
        return NULL;
    }

    job->pids = pids;
    job->num_pids = num_pids;
    job->alive_count = num_pids;
    job->leader_pid = pids[0];
    job->command_name = command_name ? strdup(command_name) : NULL;
    job->output_temp_fd = output_temp_fd;
    job->output_fds = output_fds;
    job->output_count = output_count;
    job->next = NULL;
    job->job_number = next_job_number++;

    if (job_tail == NULL) {
        job_head = job_tail = job;
    } else {
        job_tail->next = job;
        job_tail = job;
    }

    return job;
}

/* Only called from within the SIGCHLD handler, so no extra locking
   needed here (the handler itself can't be re-entered by the same
   signal while it's running). */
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

/* Walks the job table and reaps ONLY pids we ourselves launched in
   the background (never touches foreground pids other code may be
   blocked on with its own waitpid). */
static void reap_registered_children(void) {
    Job *job = job_head;

    while (job != NULL) {
        Job *next_job = job->next;

        for (int i = 0; i < job->num_pids; i++) {
            if (job->pids[i] <= 0) {
                continue; /* already reaped */
            }

            int status;
            pid_t r = waitpid(job->pids[i], &status, WNOHANG);

            if (r > 0) {
                job->alive_count--;

                if (r == job->leader_pid) {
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

                    const char *result = WIFEXITED(status) ? "exited normally" : "exited abnormally";

                    char buf[256];
                    int len = snprintf(buf, sizeof(buf), "%s with pid %d %s\n",
                                        job->command_name ? job->command_name : "?",
                                        (int)r, result);

                    if (len > 0) {
                        if (foreground_busy) {
                            if (pending_count < MAX_PENDING) {
                                memcpy(pending_messages[pending_count], buf, sizeof(buf));
                                pending_count++;
                            }
                        } else {
                            write(STDOUT_FILENO, buf, (size_t)len);
                            if (reprompt_cb != NULL) {
                                reprompt_cb();
                            }
                        }
                    }
                }

                job->pids[i] = -1;
            }
        }

        if (job->alive_count <= 0) {
            job_remove(job);
            free(job->pids);
            free(job->command_name);
            free(job->output_fds);
            free(job);
        }

        job = next_job;
    }
}

static void sigchld_handler(int sig) {
    (void)sig;
    int saved_errno = errno;

    reap_registered_children();

    errno = saved_errno;
}

void jobs_init(void) {
    struct sigaction sa;

    sa.sa_handler = sigchld_handler;
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART; /* so getline() isn't broken by EINTR */

    sigaction(SIGCHLD, &sa, NULL);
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

static int launch_background_single(Token *seg_start) {
    int argc = 0;
    char **argv = build_argv(seg_start, &argc);

    if (argv == NULL) {
        fprintf(stderr, "cshell: invalid command\n");
        return -1;
    }

    char executable[PATH_MAX];

    if (find_command(argv[0], executable, sizeof(executable)) == -1) {
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        return -1;
    }

    int has_input = 0;
    Token *cur = seg_start;

    while (cur != NULL) {
        if (cur->type == TOKEN_LT) {
            has_input = 1;
            break;
        }
        if (cur->type == TOKEN_PIPE || cur->type == TOKEN_SEMI || cur->type == TOKEN_AMP) {
            break;
        }
        cur = cur->next;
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

    /* Background processes must not read from the terminal. */
    int devnull_fd = -1;

    if (!has_input) {
        devnull_fd = open("/dev/null", O_RDONLY);
    }

    sigset_t old_mask;
    block_sigchld(&old_mask);

    pid_t pid = fork();

    if (pid == -1) {
        perror("cshell: fork");
        restore_mask(&old_mask);

        if (input_fd != -1) close(input_fd);
        if (devnull_fd != -1) close(devnull_fd);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) close(output_fds[i]);
        free(output_fds);
        free(argv);
        return -1;
    }

    if (pid == 0) {
        sigset_t empty;
        sigemptyset(&empty);
        sigprocmask(SIG_SETMASK, &empty, NULL);

        if (input_fd != -1) {
            dup2(input_fd, STDIN_FILENO);
            close(input_fd);
        } else if (devnull_fd != -1) {
            dup2(devnull_fd, STDIN_FILENO);
            close(devnull_fd);
        }

        if (output_temp_fd != -1) {
            dup2(output_temp_fd, STDOUT_FILENO);
            close(output_temp_fd);
        }

        execv(executable, argv);
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        _exit(EXIT_FAILURE);
    }

    /* parent */
    if (input_fd != -1) close(input_fd);
    if (devnull_fd != -1) close(devnull_fd);

    pid_t *pids = malloc(sizeof(pid_t));

    if (pids == NULL) {
        restore_mask(&old_mask);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) close(output_fds[i]);
        free(output_fds);
        free(argv);
        return -1;
    }

    pids[0] = pid;

    Job *job = job_register(pids, 1, argv[0], output_temp_fd, output_fds, output_count);

    restore_mask(&old_mask);

    if (job == NULL) {
        free(pids);
        if (output_temp_fd != -1) close(output_temp_fd);
        for (int i = 0; i < output_count; i++) close(output_fds[i]);
        free(output_fds);
    } else {
        printf("[%d] %d\n", job->job_number, (int)pid);
        fflush(stdout);
    }

    free(argv);
    return 0;
}

static int launch_background_pipeline(Token *tokens) {
    int stage_count = 1;
    Token *current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_PIPE) stage_count++;
        if (current->type == TOKEN_SEMI || current->type == TOKEN_AMP) break;
        current = current->next;
    }

    int pipe_count = stage_count - 1;
    int (*pipes)[2] = NULL;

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

    if (pids == NULL) {
        fprintf(stderr, "cshell: memory allocation failed\n");
        for (int i = 0; i < pipe_count; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }
        free(pipes);
        return -1;
    }

    char *leader_name = NULL;
    Token *stage_start = tokens;

    sigset_t old_mask;
    block_sigchld(&old_mask);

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
            free(pipes);
            free(leader_name);
            return -1;
        }

        if (stage == 0) {
            leader_name = strdup(argv[0]);
        }

        char executable[PATH_MAX];
        int command_found = find_command(argv[0], executable, sizeof(executable));

        int has_input = 0;
        Token *check_token = stage_start;

        while (check_token != NULL && check_token != stage_end) {
            if (check_token->type == TOKEN_LT) {
                has_input = 1;
                break;
            }
            check_token = check_token->next;
        }

        int devnull_fd = -1;

        if (stage == 0 && !has_input) {
            devnull_fd = open("/dev/null", O_RDONLY);
        }

        pid_t pid = fork();

        if (pid == -1) {
            perror("cshell: fork");
            free(argv);
            if (devnull_fd != -1) close(devnull_fd);
            restore_mask(&old_mask);
            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }
            free(pids);
            free(pipes);
            free(leader_name);
            return -1;
        }

        if (pid == 0) {
            sigset_t empty;
            sigemptyset(&empty);
            sigprocmask(SIG_SETMASK, &empty, NULL);

            if (stage > 0) {
                if (dup2(pipes[stage - 1][0], STDIN_FILENO) == -1) {
                    perror("cshell: dup2");
                    _exit(EXIT_FAILURE);
                }
            } else if (devnull_fd != -1) {
                dup2(devnull_fd, STDIN_FILENO);
                close(devnull_fd);
            }

            if (stage < pipe_count) {
                if (dup2(pipes[stage][1], STDOUT_FILENO) == -1) {
                    perror("cshell: dup2");
                    _exit(EXIT_FAILURE);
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
                    _exit(EXIT_FAILURE);
                }
                if (result == -1) {
                    fprintf(stderr, "cshell: input redirection failed\n");
                    free(argv);
                    _exit(EXIT_FAILURE);
                }

                if (dup2(input_fd, STDIN_FILENO) == -1) {
                    perror("cshell: dup2");
                    close(input_fd);
                    free(argv);
                    _exit(EXIT_FAILURE);
                }
                close(input_fd);
            }

            Token *output_token = stage_start;

            while (output_token != NULL && output_token != stage_end) {
                if (output_token->type == TOKEN_GT || output_token->type == TOKEN_GTGT) {
                    Token *filename = output_token->next;
                    int flags = (output_token->type == TOKEN_GT)
                                    ? (O_WRONLY | O_CREAT | O_TRUNC)
                                    : (O_WRONLY | O_CREAT | O_APPEND);

                    int fd = open(filename->value, flags, 0644);

                    if (fd == -1) {
                        fprintf(stderr, "cshell: unable to create file for writing\n");
                        free(argv);
                        _exit(EXIT_FAILURE);
                    }

                    if (dup2(fd, STDOUT_FILENO) == -1) {
                        perror("cshell: dup2");
                        close(fd);
                        free(argv);
                        _exit(EXIT_FAILURE);
                    }
                    close(fd);
                    break;
                }
                output_token = output_token->next;
            }

            if (command_found == -1) {
                fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
                free(argv);
                _exit(EXIT_FAILURE);
            }

            execv(executable, argv);
            fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
            free(argv);
            _exit(EXIT_FAILURE);
        }

        /* parent */
        if (devnull_fd != -1) close(devnull_fd);

        pids[stage] = pid;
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

    Job *job = job_register(pids, stage_count, leader_name ? leader_name : "?", -1, NULL, 0);

    restore_mask(&old_mask);

    if (job == NULL) {
        free(pids);
    } else {
        printf("[%d] %d\n", job->job_number, (int)pids[0]);
        fflush(stdout);
    }

    free(leader_name);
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

        if (amp != NULL) {
            if (segment_has_pipe(seg_start, amp)) {
                launch_background_pipeline(seg_start);
            } else {
                launch_background_single(seg_start);
            }
            seg_start = amp->next;
        } else {
            execute_command(seg_start);
            return 0;
        }
    }

    return 0;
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