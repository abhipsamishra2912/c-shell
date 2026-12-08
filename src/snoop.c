#include "snoop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/ptrace.h>
#include <sys/wait.h>
#include <sys/user.h>
#include <time.h>
#include <errno.h>
#include <signal.h>

#define MAX_SYSCALLS 500

typedef struct {
    int sys_num;
    int count;
    double total_time;
    int first_occurrence;
} SyscallStat;

static const char* get_syscall_name(int sys_num, char *buf) {
    switch (sys_num) {
        case 0: return "read"; case 1: return "write"; case 2: return "open";
        case 3: return "close"; case 4: return "stat"; case 5: return "fstat";
        case 8: return "lseek"; case 9: return "mmap"; case 10: return "mprotect";
        case 11: return "munmap"; case 12: return "brk"; case 14: return "rt_sigprocmask";
        case 35: return "nanosleep"; case 39: return "getpid"; case 57: return "fork";
        case 59: return "execve"; case 60: return "exit"; case 61: return "wait4";
        case 231: return "exit_group";
        default:
            sprintf(buf, "syscall_%d", sys_num);
            return buf;
    }
}

static int compare_stats(const void *a, const void *b) {
    SyscallStat *s1 = (SyscallStat *)a;
    SyscallStat *s2 = (SyscallStat *)b;
    if (s1->count != s2->count) return s2->count - s1->count;
    return s1->first_occurrence - s2->first_occurrence;
}

int execute_snoop(int argc, char **argv) {
    if (argc < 1) {
        fprintf(stderr, "snoop: invalid syntax\n");
        return -1;
    }

    pid_t pid = -1;
    int is_attached = 0;

    if (strcmp(argv[0], "-p") == 0) {
        if (argc != 2) {
            fprintf(stderr, "snoop: invalid syntax\n");
            return -1;
        }
        pid = atoi(argv[1]);
        if (kill(pid, 0) == -1) {
            fprintf(stderr, "snoop: no such process\n");
            return -1;
        }
        if (ptrace(PTRACE_ATTACH, pid, NULL, NULL) == -1) {
            perror("snoop: ptrace attach");
            return -1;
        }
        is_attached = 1;
        waitpid(pid, NULL, 0); 
    } else {
        pid = fork();
        if (pid == 0) {
            ptrace(PTRACE_TRACEME, 0, NULL, NULL);
            execvp(argv[0], argv);
            fprintf(stderr, "snoop: command not found\n");
            exit(EXIT_FAILURE); 
        }
        waitpid(pid, NULL, 0); 
    }

    SyscallStat stats[MAX_SYSCALLS] = {0};
    int in_syscall = 0;
    int occurrence_counter = 0;
    int valid_syscalls_recorded = 0; // Tracks if we actually traced anything
    struct timespec start_time, end_time;

    while (1) {
        // CHECK: Break if ptrace fails (e.g. process died unexpectedly)
        if (ptrace(PTRACE_SYSCALL, pid, NULL, NULL) == -1) break;
        
        int status;
        // CHECK: Break if waitpid fails
        if (waitpid(pid, &status, 0) == -1) break; 
        
        if (WIFEXITED(status) || WIFSIGNALED(status)) break;

        struct user_regs_struct regs;
        // CHECK: Break if we can't read registers
        if (ptrace(PTRACE_GETREGS, pid, NULL, &regs) == -1) break; 

        long orig_rax = regs.orig_rax;
        if (orig_rax >= 0 && orig_rax < MAX_SYSCALLS) {
            if (!in_syscall) {
                clock_gettime(CLOCK_MONOTONIC, &start_time);
                in_syscall = 1;
            } else {
                clock_gettime(CLOCK_MONOTONIC, &end_time);
                double elapsed = (end_time.tv_sec - start_time.tv_sec) + 
                                 (end_time.tv_nsec - start_time.tv_nsec) / 1e9;
                
                stats[orig_rax].sys_num = orig_rax;
                stats[orig_rax].count++;
                stats[orig_rax].total_time += elapsed;
                if (stats[orig_rax].count == 1) {
                    stats[orig_rax].first_occurrence = occurrence_counter++;
                }
                valid_syscalls_recorded = 1;
                in_syscall = 0;
            }
        }
    }

    if (is_attached) ptrace(PTRACE_DETACH, pid, NULL, NULL);

    // CHECK: Only print the table if we successfully traced actual syscalls!
    if (valid_syscalls_recorded) {
        qsort(stats, MAX_SYSCALLS, sizeof(SyscallStat), compare_stats);
        printf("%-13s %-7s %s\n", "syscall", "calls", "time");
        for (int i = 0; i < MAX_SYSCALLS; i++) {
            if (stats[i].count > 0) {
                char buf[32];
                printf("%-13s %-7d %.3fs\n", 
                       get_syscall_name(stats[i].sys_num, buf), 
                       stats[i].count, 
                       stats[i].total_time);
            }
        }
    }

    return 0;
}