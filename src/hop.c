#include "hop.h"
#include "frecency.h"

#include <stdio.h>
#include <limits.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <pwd.h>

static int get_current_directory(char *buffer, size_t size) {
    if (getcwd(buffer, size) == NULL) {
        perror("hop: getcwd");
        return -1;
    }

    return 0;
}

static int get_frecency_file(char *buffer, size_t size) {
    const char* user_home = getenv("HOME");

    if (user_home == NULL) return -1;

    int written = snprintf(buffer, size, "%s/.cshell_frecency", user_home);

    if (written < 0 || (size_t)written >= size) {
        return -1;
    }

    return 0;
}

static int record_successful_hop(shellState* shell, const char *old_dir) {
    char frecency_file[PATH_MAX];

    if (get_frecency_file(frecency_file, sizeof(frecency_file)) == -1) return 0;

    char new_dir[PATH_MAX];

    if (get_current_directory(new_dir, sizeof(new_dir)) == -1) return -1;

    if (snprintf(shell->previous_dir, sizeof(shell->previous_dir), "%s", old_dir) < 0) {
        return -1;
    }

    shell->has_previous_dir = 1;

    if(update_frecency(frecency_file, new_dir) == -1) return 0;

    return 0;
}

static int change_directory(shellState* shell, const char* path) {
    char old_dir[PATH_MAX];

    if(get_current_directory(old_dir, sizeof(old_dir)) == -1) {
        return -1;
    }

    if(chdir(path) == -1) return -1;

    snprintf(shell->previous_dir, sizeof(shell->previous_dir), "%s", old_dir);

    shell->has_previous_dir = 1;

    return record_successful_hop(shell, old_dir);;
}

static int hop_one(shellState* shell, const char* arg) {
    if (strcmp(arg, "~") == 0) {
        if(change_directory(shell, shell->home) == -1) {
            fprintf(stderr, "hop: no such directory\n");
            return -1;
        }
        return 0;
    }

    if (strcmp(arg, ".") == 0) {
        return 0; //same dir
    }

    if (strcmp(arg, "..") == 0) {
        if (change_directory(shell, "..") == -1) {
            fprintf(stderr, "hop: no such directory\n");
            return -1;
        }
        return 0;
    }

    if (strcmp(arg, "-") == 0) {
        if (!shell->has_previous_dir) return 0;

        char current_dir[PATH_MAX];

        if (get_current_directory(current_dir, sizeof(current_dir)) == -1) {
            return -1;
        }

        if (chdir(shell->previous_dir) == -1) {
            fprintf(stderr, "hop: no such directory\n");
            return -1;
        }

        char frecency_file[PATH_MAX];
        if (get_frecency_file(frecency_file, sizeof(frecency_file)) == 0) {
            update_frecency(frecency_file, shell->previous_dir);
        }
        
        if(snprintf(shell->previous_dir, sizeof(shell->previous_dir), "%s", current_dir) < 0) return -1;

        shell->has_previous_dir = 1;

        return 0;
    }

    if (change_directory(shell, arg) == -1) { // if normal changing fails
        char frecency_file[PATH_MAX];
        char resolved[PATH_MAX];

        if (get_frecency_file(frecency_file, sizeof(frecency_file)) == 0 &&
            find_frecency(frecency_file, arg, resolved, sizeof(resolved)) == 0) {
            if (change_directory(shell, resolved) == 0) { // change to frecency fallback
                return 0;
            }
        }

        fprintf(stderr, "hop: no such directory\n");
        return -1;
    }

    return 0;
}

int hop(shellState* shell, int argc, char** argv) {
    if (shell == NULL) {
        return -1;
    }

    if (argc == 0) {
        return hop_one(shell, "~"); // cd ~ same work as cd
    }

    for (int i = 0; i < argc; i++) {
        if(hop_one(shell, argv[i]) == -1) return -1;
    }

    return 0;
}