#include "spy.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/stat.h>
#include <dirent.h>
#include <limits.h>

static const char* get_file_type(mode_t mode) {
    if (S_ISREG(mode))  return "REG";
    if (S_ISDIR(mode))  return "DIR";
    if (S_ISCHR(mode))  return "CHR";
    if (S_ISBLK(mode))  return "BLK";
    if (S_ISFIFO(mode)) return "FIFO";
    if (S_ISSOCK(mode)) return "SOCK";
    if (S_ISLNK(mode))  return "LNK";
    return "UNK";
}

static void print_entry(int pid, const char *fd, const char *path) {
    struct stat st;
    // CHECK: If stat fails (e.g. for pipes or sockets), print UNK instead of skipping!
    if (stat(path, &st) == 0) {
        printf("%-5d %-6s %-6s %s\n", pid, fd, get_file_type(st.st_mode), path);
    } else {
        printf("%-5d %-6s %-6s %s\n", pid, fd, "UNK", path);
    }
}

static void print_proc_link(int pid, const char *fd, const char *link_path) {
    char target[PATH_MAX];
    ssize_t len = readlink(link_path, target, sizeof(target) - 1);
    if (len != -1) {
        target[len] = '\0';
        print_entry(pid, fd, target);
    }
}

int execute_spy(int argc, char **argv) {
    if (argc > 1) {
        fprintf(stderr, "spy: invalid syntax\n");
        return -1;
    }

    int pid = (argc == 1) ? atoi(argv[0]) : getpid();
    char proc_path[PATH_MAX];
    snprintf(proc_path, sizeof(proc_path), "/proc/%d", pid);

    // CHECK 1: Does the process even exist?
    if (access(proc_path, F_OK) != 0) {
        fprintf(stderr, "spy: no such process\n");
        return -1;
    }

    // CHECK 2: Do we actually have permission to read its FDs?
    char fd_dir_path[PATH_MAX];
    snprintf(fd_dir_path, sizeof(fd_dir_path), "/proc/%d/fd", pid);
    DIR *dir = opendir(fd_dir_path);
    if (!dir) {
        fprintf(stderr, "spy: permission denied\n");
        return -1;
    }

    // NOW it is safe to print the header
    printf("PID   FD     TYPE   PATH\n");

    // 1. cwd
    char link_path[PATH_MAX];
    snprintf(link_path, sizeof(link_path), "/proc/%d/cwd", pid);
    print_proc_link(pid, "cwd", link_path);

    // 2. txt
    snprintf(link_path, sizeof(link_path), "/proc/%d/exe", pid);
    print_proc_link(pid, "txt", link_path);

    // 3. mem
    char maps_path[PATH_MAX];
    snprintf(maps_path, sizeof(maps_path), "/proc/%d/maps", pid);
    FILE *maps = fopen(maps_path, "r");
    if (maps) {
        char line[1024];
        char seen[1024][PATH_MAX];
        int seen_count = 0;

        while (fgets(line, sizeof(line), maps)) {
            char path[PATH_MAX] = {0};
            sscanf(line, "%*s %*s %*s %*s %*s %s", path);
            
            if (path[0] == '/') {
                int duplicate = 0;
                for (int i = 0; i < seen_count; i++) {
                    if (strcmp(seen[i], path) == 0) { duplicate = 1; break; }
                }
                if (!duplicate) {
                    strncpy(seen[seen_count++], path, PATH_MAX - 1);
                    print_entry(pid, "mem", path);
                }
            }
        }
        fclose(maps);
    }

    // 4. Numeric FDs
    char full_fd_path[PATH_MAX + 256];
    struct dirent *ent;
    while ((ent = readdir(dir)) != NULL) {
        if (ent->d_name[0] >= '0' && ent->d_name[0] <= '9') {
            snprintf(full_fd_path, sizeof(full_fd_path), "%s/%s", fd_dir_path, ent->d_name);
            print_proc_link(pid, ent->d_name, full_fd_path);
        }
    }
    closedir(dir);

    return 0;
}