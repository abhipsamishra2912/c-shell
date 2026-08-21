#include "hop.h"

#include <stdio.h>
#include <limits.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

static int get_current_directory(char *buffer, size_t size) {
    if (getcwd(buffer, size) == NULL) {
        perror("hop: getcwd");
        return -1;
    }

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

    return 0;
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

        if(snprintf(shell->previous_dir, sizeof(shell->previous_dir), "%s", current_dir)) return -1;

        shell->has_previous_dir = 1;

        return 0;
    }

    if (change_directory(shell, arg) == -1) {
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