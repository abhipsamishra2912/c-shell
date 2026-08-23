#include "execute.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <limits.h>
#include <fcntl.h>
#include <errno.h>

static int copy_file(int source_fd, int destination_fd) {
    char buffer[4096];
    ssize_t bytes_read;

    while ((bytes_read = read(source_fd, buffer, sizeof(buffer))) > 0) {
        ssize_t total_written = 0;

        while (total_written < bytes_read) {
            ssize_t bytes_written = write(destination_fd, buffer + total_written, (size_t)(bytes_read - total_written));
            if (bytes_written == -1) {
                return -1;
            }
            total_written += bytes_written;
        }
    }

    if (bytes_read == -1) {
        return -1;
    }

    return 0;
}

static int prepare_input(Token *tokens, int *temp_fd) {
    char template[] = "/tmp/cshell-input-XXXXXX";

    int fd = mkstemp(template);

    if (fd == -1) {
        return -1;
    }

    unlink(template);

    Token *current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_LT) {
            current = current->next;

            if (current == NULL || current->type != TOKEN_WORD) {
                close(fd);
                return -1;
            }

            int input_fd = open(current->value, O_RDONLY);

            if (input_fd == -1) {
                close(fd);
                return -2;
            }

            if (copy_file(input_fd, fd) == -1) {
                close(input_fd);
                close(fd);
                return -1;
            }

            close(input_fd);
        }

        else if (current->type == TOKEN_WORD) {
        }

        else {
            break;
        }

        current = current->next;
    }

    if (lseek(fd, 0, SEEK_SET) == (off_t)-1) {
        close(fd);
        return -1;
    }
    *temp_fd = fd;

    return 0;
}

static int prepare_output(Token *tokens, int **output_fds, int *output_count) {
    int count = 0;

    Token *current = tokens;

    /* First count output redirections */
    while (current != NULL) {
        if (current->type == TOKEN_GT || current->type == TOKEN_GTGT) {
            if (current->next == NULL || current->next->type != TOKEN_WORD) {
                return -1;
            }

            count++;
        }

        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI || current->type == TOKEN_AMP) {
            break;
        }

        current = current->next;
    }

    if (count == 0) {
        *output_fds = NULL;
        *output_count = 0;
        return 0;
    }

    int *fds = malloc((size_t)count * sizeof(int));

    if (fds == NULL) {
        return -1;
    }

    current = tokens;
    int index = 0;

    while (current != NULL && index < count) {
        if (current->type == TOKEN_GT || current->type == TOKEN_GTGT) {
            Token *filename = current->next;

            int flags;

            if (current->type == TOKEN_GT) {
                flags = O_WRONLY | O_CREAT | O_TRUNC;
            } 
            else {
                flags = O_WRONLY | O_CREAT | O_APPEND;
            }

            int fd = open(filename->value, flags, 0644);

            if (fd == -1) {

                // Close files already opened
                for (int i = 0; i < index; i++) {
                    close(fds[i]);
                }

                free(fds);
                return -2;
            }
            fds[index] = fd;
            index++;
        }

        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI || current->type == TOKEN_AMP) {
            break;
        }
        current = current->next;
    }
    *output_fds = fds;
    *output_count = count;

    return 0;
}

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

int execute_command(Token *tokens)
{
    if (tokens == NULL || tokens->type != TOKEN_WORD) {
        return -1;
    }
//count command args
    int argc = 0;

    Token *current = tokens;

    while (current != NULL && current->type == TOKEN_WORD) {
        argc++;
        current = current->next;
    }

    if (argc == 0) {
        return -1;
    }

    // make argv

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

//find executable

    char executable[PATH_MAX];

    if (find_command(argv[0], executable, sizeof(executable)) == -1) {
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        return -1;
    }

// for input

    int has_input = 0;

    current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_LT) {
            has_input = 1;
            break;
        }

        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI ||
            current->type == TOKEN_AMP) {
            break;
        }
        current = current->next;
    }

    int input_fd = -1;

    if (has_input) {
        int result = prepare_input(tokens, &input_fd);

        if (result == -2) {
            fprintf(stderr,"cshell: no such file or directory\n");
            free(argv);
            return -1;
        }

        if (result == -1) {
            fprintf(stderr,"cshell: input redirection failed\n");
            free(argv);
            return -1;
        }
    }

//output

    int *output_fds = NULL;
    int output_count = 0;

    int output_result = prepare_output(tokens, &output_fds,&output_count);

    if (output_result == -2) {
        fprintf(stderr, "cshell: unable to create file for writing\n");

        if (input_fd != -1) {
            close(input_fd);
        }

        free(argv);
        return -1;
    }

    if (output_result == -1) {
        fprintf(stderr, "cshell: unable to create file for writing\n");
        if (input_fd != -1) {
            close(input_fd);
        }
        free(argv);
        return -1;
    }
    
    // So the child writes its complete output into
    //   this temporary file.
  
    int output_temp_fd = -1;

    if (output_count > 0) {
        char template[] = "/tmp/cshell-output-XXXXXX";
        output_temp_fd = mkstemp(template); // generates unique temp filename from arg
        // returns fd xxx.. is replaced

        if (output_temp_fd == -1) {
            fprintf(stderr, "cshell: unable to create file for writing\n");

            if (input_fd != -1) {
                close(input_fd);
            }

            for (int i = 0; i < output_count; i++) {
                close(output_fds[i]);
            }

            free(output_fds);
            free(argv);

            return -1;
        }

        unlink(template);
    }

    pid_t pid = fork();

    if (pid == -1) {
        perror("cshell: fork");

        if (input_fd != -1) {
            close(input_fd);
        }

        if (output_temp_fd != -1) {
            close(output_temp_fd);
        }

        for (int i = 0; i < output_count; i++) {
            close(output_fds[i]);
        }

        free(output_fds);
        free(argv);

        return -1;
    }

    if (pid == 0) {
        if (input_fd != -1) {
            if (dup2(input_fd, STDIN_FILENO) == -1) {
                perror("cshell: dup2");
                close(input_fd);

                if (output_temp_fd != -1) {
                    close(output_temp_fd);
                }

                free(argv);
                exit(EXIT_FAILURE);
            }

            close(input_fd);
        }

        if (output_temp_fd != -1) {
            if (dup2(output_temp_fd, STDOUT_FILENO) == -1) {
                perror("cshell: dup2");
                close(output_temp_fd);

                free(argv);
                exit(EXIT_FAILURE);
            }

            close(output_temp_fd);
        }

        execv(executable, argv);

        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);

        free(argv);
        exit(EXIT_FAILURE);
    }

    if (input_fd != -1) {
        close(input_fd);
    }

    int status;

    if (waitpid(pid, &status, 0) == -1) {
        perror("cshell: waitpid");

        if (output_temp_fd != -1) {
            close(output_temp_fd);
        }

        for (int i = 0; i < output_count; i++) {
            close(output_fds[i]);
        }

        free(output_fds);
        free(argv);

        return -1;
    }

    if (output_temp_fd != -1) {
        if (lseek(output_temp_fd, 0, SEEK_SET) == (off_t)-1) {
            perror("cshell: lseek");

            close(output_temp_fd);

            for (int i = 0; i < output_count; i++) {
                close(output_fds[i]);
            }

            free(output_fds);
            free(argv);

            return -1;
        }

        for (int i = 0; i < output_count; i++) {
            if (lseek(output_temp_fd, 0, SEEK_SET) == (off_t)-1) {
                perror("cshell: lseek");
                break;
            }

            if (copy_file(output_temp_fd, output_fds[i]) == -1) {
                perror("cshell: write");
                break;
            }
        }

        close(output_temp_fd);
    }

    for (int i = 0; i < output_count; i++) {
        close(output_fds[i]);
    }

    free(output_fds);
    free(argv);

    return 0;
}