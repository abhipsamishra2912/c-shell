#include "execute.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <limits.h>

static int is_executable(const char *path) {
    struct stat info;

    if (stat(path, &info) == -1) {
        return 0;
    }

    if (!S_ISREG(info.st_mode)) {
        return 0;
    }

    return access(path, X_OK) == 0;
}

static int make_absolute_path(const char *path, char *result, size_t size) {
    if (path[0] == '/') {
        int written = snprintf(result, size, "%s", path);

        if (written < 0 || (size_t)written >= size) {
            return -1;
        }

        return 0;
    }

    char cwd[PATH_MAX];

    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        return -1;
    }

    int written = snprintf(result, size, "%s/%s", cwd, path);

    if (written < 0 || (size_t)written >= size) {
        return -1;
    }

    return 0;
}

static int search_path(const char *command, char *result, size_t size) {
    const char *path_env = getenv("PATH");

    if (path_env == NULL) {
        return -1;
    }

    char *path_copy = strdup(path_env);

    if (path_copy == NULL) {
        return -1;
    }

    char *saveptr = NULL;
    char *directory = strtok_r(path_copy, ":", &saveptr);

    while (directory != NULL) {
        char candidate[PATH_MAX];

        int written;

        if (directory[0] == '\0') {
            written = snprintf(candidate, sizeof(candidate), "./%s", command);
        } 
        else {
            written = snprintf(candidate, sizeof(candidate), "%s/%s", directory, command);
        }

        if (written >= 0 && (size_t)written < sizeof(candidate) && is_executable(candidate)) {
            if (make_absolute_path(candidate, result, size) == -1) {
                free(path_copy);
                return -1;
            }

            free(path_copy);
            return 0;
        }

        directory = strtok_r(NULL, ":", &saveptr);
    }

    free(path_copy);
    return -1;
}

static int find_command(const char *command, char *result, size_t size) {
    if (command[0] == '%') {
        const char *name = command + 1;
        if (*name == '\0') {
            return -1;
        }
        return search_path(name, result, size);
    }

    if (strchr(command, '/') != NULL) {
        if (!is_executable(command)) {
            return -1;
        }
        return make_absolute_path(command, result, size);
    }

    char local_path[PATH_MAX];

    int written = snprintf(local_path, sizeof(local_path), "./%s", command);

    if (written >= 0 && (size_t)written < sizeof(local_path) && is_executable(local_path)) {
        return make_absolute_path(local_path, result, size);
    }

    return search_path(command, result, size);
}

int execute_command(Token *tokens) {
    if (tokens == NULL || tokens->type != TOKEN_WORD) {
        return -1;
    }

    int argc = 0;
    Token *current = tokens;

    while (current != NULL && current->type == TOKEN_WORD) {
        argc++;
        current = current->next;
    }

    if (argc == 0) {
        return -1;
    }

    char **argv = malloc((size_t)(argc + 1) * sizeof(*argv));

    if (argv == NULL) {
        fprintf(stderr, "cshell: memory allocation failed\n");
        return -1;
    }

    current = tokens;

    for (int i = 0; i < argc; i++) {
        argv[i] = current->value;
        current = current->next;
    }

    argv[argc] = NULL;

    char executable[PATH_MAX];

    if (find_command(argv[0], executable, sizeof(executable)) == -1) {
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        return -1;
    }

    pid_t pid = fork();

    if (pid == -1) {
        perror("cshell: fork");
        free(argv);
        return -1;
    }

    if (pid == 0) {
        execv(executable, argv);
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        exit(EXIT_FAILURE);
    }

    int status;

    if (waitpid(pid, &status, 0) == -1) {
        perror("cshell: waitpid");
        free(argv);
        return -1;
    }

    free(argv);

    return 0;
}