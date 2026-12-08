#include "execute.h"
#include "jobs.h"
#include "terminal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/stat.h>
#include <limits.h>
#include <fcntl.h>
#include <errno.h>

char* join_argv(char **argv, int argc) {
    size_t len = 0;
    for (int i = 0; i < argc; i++) {
        len += strlen(argv[i]) + 1; 
    }
    char *res = malloc(len);
    res[0] = '\0';
    for (int i = 0; i < argc; i++) {
        strcat(res, argv[i]);
        if (i < argc - 1) strcat(res, " ");
    }
    return res;
}

int copy_file(int source_fd, int destination_fd) {
    char buffer[4096];  // read 4096 bytes in one go
    ssize_t bytes_read;

    while ((bytes_read = read(source_fd, buffer, sizeof(buffer))) > 0) { //reads up to count bytes from fd into buffer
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

int prepare_input(Token *tokens, int *temp_fd) {
    char template[] = "/tmp/cshell-input-XXXXXX";

    int fd = mkstemp(template); //create unique temporary file by filling XXXXXX

    if (fd == -1) {
        return -1;
    }

    unlink(template); // delets name from filesystem 
    // if no processes have that file open the file is deleted 
    // but file will remain open till last fd is open
    // basically theres no such name in file system but fd is still open

    Token *current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_LT) {
            current = current->next;

            if (current == NULL || current->type != TOKEN_WORD) {
                close(fd); // no more filenames
                return -1;
            }

            int input_fd = open(current->value, O_RDONLY);  // open file keep fd

            if (input_fd == -1) {
                close(fd);
                return -2;
            }

            if (copy_file(input_fd, fd) == -1) { // copy every files content to tmp file
                close(input_fd); // close it
                close(fd); // close temp
                return -1;
            }

            close(input_fd);
        }
        else if (current->type == TOKEN_WORD) {
            // do nothing 
        }
        else if (current->type == TOKEN_GT || current->type == TOKEN_GTGT) {
            current = current->next;   //skip the filename word too
        }
        else {
            break;
        }

        current = current->next;
    }

    if (lseek(fd, 0, SEEK_SET) == (off_t)-1) { // move temp files position back to beginning
        close(fd);
        return -1;
    }
    *temp_fd = fd;

    return 0;
}

int prepare_output(Token *tokens, int **output_fds, int *output_count) {
    int count = 0;

    Token *current = tokens;

    // First count output redirections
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
// malloc just for file descriptors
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
                flags = O_WRONLY | O_CREAT | O_TRUNC; // truncate
            } 
            else {
                flags = O_WRONLY | O_CREAT | O_APPEND; // append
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

            fds[index] = fd; // save each files fd to fd array
            index++;
        }

        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI || current->type == TOKEN_AMP) {
            break; // for c4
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
// s_isreg rteurns 0 for text file, binary executable 
    if (!S_ISREG(info.st_mode)) {
        return 0; 
    }

    return access(path, X_OK) == 0; // execute permission check
}

static int make_absolute_path(const char *path, char *result, size_t size) {
    if (path[0] == '/') { //already absolute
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
 // same as locate 
    if (written < 0 || (size_t)written >= size) {
        return -1;
    }

    return 0;
}

static int search_path(const char *command, char *result, size_t size) {// same as locate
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

int find_command(const char *command, char *result, size_t size) {
    if (command[0] == '%') { // dont search cwd go to PATH
        const char *name = command + 1; // next ptr goes to command name
        if (*name == '\0') { // done
            return -1;
        }
        return search_path(name, result, size);
    }

    if (strchr(command, '/') != NULL) { // strchr returns first occurence of int(second arg)
        if (!is_executable(command)) {
            return -1;
        } 
        return make_absolute_path(command, result, size);
    }

    char local_path[PATH_MAX];

    int written = snprintf(local_path, sizeof(local_path), "./%s", command); // command to ./command
    // like man to ./man

    if (written >= 0 && (size_t)written < sizeof(local_path) && is_executable(local_path)) {
        return make_absolute_path(local_path, result, size); // saves absolute path into local path array
    }

    return search_path(command, result, size);
}

static int count_command_words(Token *start) {
    int count = 0;
    Token *current = start;

    while (current != NULL && current->type == TOKEN_WORD) {
        count++;
        current = current->next;
    }
    return count;
}

Token* find_stage_end(Token *start) {
    Token *current = start;

    while (current != NULL) {
        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI || current->type == TOKEN_AMP) {
            break;
        }
        current = current->next;
    }

    return current;
}

char **build_argv(Token *start, int *argc) {
    *argc = count_command_words(start);

    if (*argc == 0) {
        return NULL;
    }

    char **argv = malloc((size_t)(*argc + 1) * sizeof(*argv)); 

    if (argv == NULL) {
        return NULL;
    }

    Token *current = start;

    for (int i = 0; i < *argc; i++) {
        argv[i] = current->value;
        current = current->next;
    }

    argv[*argc] = NULL;

    return argv;
}

static int execute_pipeline(Token *tokens) {
    int stage_count = 1;

    Token *current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_PIPE) {
            stage_count++;
        }

        if (current->type == TOKEN_SEMI || current->type == TOKEN_AMP) {
            break;
        }

        current = current->next;
    }

    int pipe_count = stage_count - 1;

    int (*pipes)[2] = NULL; // pointer to array of two integers
    // each pipe has two fds one for read and for write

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
                // creates pipes if any fails then close existing ones
                free(pipes);
                return -1;
            }
        }
    }

    pid_t *pids = malloc((size_t)stage_count * sizeof(*pids)); // for every cmnd create child so store pids

    if (pids == NULL) {
        fprintf(stderr, "cshell: memory allocation failed\n");
        for (int i = 0; i < pipe_count; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }

        free(pipes);
        return -1;
    }

    char **proc_names = malloc((size_t)stage_count * sizeof(char *));
    if (proc_names == NULL) {
        for (int i = 0; i < pipe_count; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }
        free(pipes);
        return -1;
    }

    char **full_commands = malloc((size_t)stage_count * sizeof(char *));
    if (full_commands == NULL) {
        for (int i = 0; i < pipe_count; i++) {
            close(pipes[i][0]);
            close(pipes[i][1]);
        }
        free(pipes);
        return -1;
    }
    
    Token *stage_start = tokens;

    for (int stage = 0; stage < stage_count; stage++) {
        Token *stage_end = find_stage_end(stage_start);

        int argc = 0;

        char **argv = build_argv(stage_start, &argc);

        if (argv == NULL) {
            fprintf(stderr, "cshell: invalid command\n");
            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }
            free(pids);
            free(pipes);

            return -1;
        }

        char executable[PATH_MAX];

        proc_names[stage] = strdup(argv[0]);
        full_commands[stage] = join_argv(argv, argc);

        int command_found = find_command(argv[0], executable,sizeof(executable));
        // put absolute path of command in executable

        pid_t pid = fork();

        if (pid == -1) {// failed
            perror("cshell: fork");

            free(argv);

            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
            }

            free(pids);
            free(pipes);

            return -1;
        }

        if (pid == 0) { //child
            if (stage == 0) {
                setpgid(0, 0);
            } else {
                setpgid(0, pids[0]);
            }

            signal(SIGINT, SIG_DFL);
            signal(SIGTSTP, SIG_DFL);
            signal(SIGTTIN, SIG_DFL);
            signal(SIGTTOU, SIG_IGN);

            pid_t pgid = (stage == 0) ? getpid() : pids[0];
            terminal_give_to_job(pgid);

            if (stage > 0) { // if this is not first command => stdin comes from last commands stdout or last pipes read
                if (dup2(pipes[stage - 1][0], STDIN_FILENO) == -1) {
                    // last stages 0 has its read end
                    perror("cshell: dup2");
                    exit(EXIT_FAILURE);
                }
            }

            if (stage < pipe_count) { // except last store eachs write end in pipes[1]
                if (dup2(pipes[stage][1], STDOUT_FILENO) == -1) {
                    perror("cshell: dup2");
                    exit(EXIT_FAILURE);
                }
            }

            for (int i = 0; i < pipe_count; i++) {
                close(pipes[i][0]);
                close(pipes[i][1]);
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

            if (has_input) {
                int input_fd = -1;

                int result = prepare_input(stage_start, &input_fd);

                if (result == -2) {
                    fprintf(stderr, "cshell: no such file or directory\n");

                    free(argv);
                    exit(EXIT_FAILURE);
                }

                if (result == -1) {
                    fprintf(stderr, "cshell: input redirection failed\n");
                    free(argv);
                    exit(EXIT_FAILURE);
                }

                if (dup2(input_fd,STDIN_FILENO) == -1) {
                    perror("cshell: dup2");

                    close(input_fd);
                    free(argv);
                    exit(EXIT_FAILURE);
                }

                close(input_fd);
            }

            Token *output_token = stage_start;

            while (output_token != NULL && output_token != stage_end) {
                if (output_token->type == TOKEN_GT || output_token->type == TOKEN_GTGT) {
                    Token *filename = output_token->next;
                    int flags;

                    if (output_token->type == TOKEN_GT) {
                        flags = O_WRONLY | O_CREAT | O_TRUNC;
                    } 
                    else {
                        flags = O_WRONLY | O_CREAT | O_APPEND;
                    }

                    int fd = open(filename->value, flags, 0644);

                    if (fd == -1) {
                        fprintf( stderr, "cshell: unable to create file for writing\n");
                        free(argv);
                        exit(EXIT_FAILURE);
                    }

                    if (dup2(fd, STDOUT_FILENO) == -1) {
                        perror("cshell: dup2");

                        close(fd);
                        free(argv);
                        exit(EXIT_FAILURE);
                    }
                    close(fd);
                }

                output_token = output_token->next;
            }

            if (command_found == -1) {
                fprintf(stderr, "cshell: command not found (%s)\n", argv[0] );
                free(argv);
                exit(EXIT_FAILURE);
            }

            execv(executable, argv);
// cuz execv only returns if fail
            fprintf( stderr, "cshell: command not found (%s)\n", argv[0]);

            free(argv);
            exit(EXIT_FAILURE);
        }

        pids[stage] = pid;

        if (stage == 0) {
            setpgid(pid, pid);
        } else {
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

    terminal_give_to_job(pids[0]);

    int is_stopped = 0;
    for (int i = 0; i < stage_count; i++) {
        int status;
        while (waitpid(pids[i], &status, WUNTRACED) == -1) {
            if (errno == EINTR) continue; 
            perror("cshell: waitpid"); 
            break;
        }
        
        if (WIFSTOPPED(status)) {
            is_stopped = 1;
        }
    }

    terminal_claim_for_shell();

    if (is_stopped) {
        jobs_register_stopped(pids, proc_names, full_commands, stage_count, -1, NULL, 0);
    } else {
        free(pids);
        for(int i = 0; i < stage_count; i++) {
            free(proc_names[i]);
            free(full_commands[i]);
        }
        free(proc_names);
        free(full_commands);
    }

    // free(pids);
    free(pipes);

    return 0;
}

int execute_command(Token *tokens) { 
    if (tokens == NULL || tokens->type != TOKEN_WORD) {
        return -1;
    }
    
    Token *amp_check = tokens;

    while (amp_check != NULL) {
        if (amp_check->type == TOKEN_AMP) {
            return execute_group(tokens); // in jobs for d2
        }
        if (amp_check->type == TOKEN_SEMI) {
            break;
        }
        amp_check = amp_check->next;
    }

    Token *check = tokens;

    while (check != NULL) {
        if (check->type == TOKEN_PIPE) {
            return execute_pipeline(tokens); // piping in c4 
        }

        if (check->type == TOKEN_SEMI || check->type == TOKEN_AMP) {
            break; //done
        }
        check = check->next;
    }

//count command args
    int argc = 0;

    Token *current = tokens;

    while (current != NULL && current->type == TOKEN_WORD) {
        argc++;
        current = current->next;
    }

    if (argc == 0) {
        return -1; // redundant check
        // delete later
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

    argv[argc] = NULL; // last

//find executable
// C1
    char executable[PATH_MAX]; // executable has absolute path of executable now

    if (find_command(argv[0], executable, sizeof(executable)) == -1) {
        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]);
        free(argv);
        return -1;
    }

// for input c2
    int has_input = 0;

    current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_LT) {
            has_input = 1; 
            break;
        }
        if (current->type == TOKEN_PIPE || current->type == TOKEN_SEMI || current->type == TOKEN_AMP) { // not here pipeline will handle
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

//output c3

    int *output_fds = NULL;
    int output_count = 0;

    int output_result = prepare_output(tokens, &output_fds, &output_count);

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
    // this temporary file.
  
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

    pid_t pid = fork(); // create a child process

    if (pid == -1) { // fork failed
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
// close all fds free every malloc
        return -1;
    }

    if (pid == 0) { // if it is child process
        setpgid(0, 0); // first child gets its own pid for e1
        
        signal(SIGINT, SIG_DFL);
        signal(SIGTSTP, SIG_DFL);
        signal(SIGTTOU, SIG_IGN);
        signal(SIGTTIN, SIG_DFL);

        terminal_give_to_job(getpid());

        if (input_fd != -1) {
            if (dup2(input_fd, STDIN_FILENO) == -1) { // allocates a new file descriptor that refers to same open file descriptor
                // input is old stdin is new
                // so basically stdin now comes from inputfd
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
            if (dup2(output_temp_fd, STDOUT_FILENO) == -1) { // redirect output from stdout to outputfd
                perror("cshell: dup2");
                close(output_temp_fd);
                free(argv);
                exit(EXIT_FAILURE);
            }

            close(output_temp_fd);
        }

        execv(executable, argv); // finally execute 
        // executable has executable path
        // and argv has what to run in that program

        fprintf(stderr, "cshell: command not found (%s)\n", argv[0]); // if it fails

        free(argv);
        exit(EXIT_FAILURE);
    }

    setpgid(pid, pid); // second child gets first pid for e1
    // back to parent

    terminal_give_to_job(pid);

    if (input_fd != -1) {
        close(input_fd);
    }

    int status;
    //parent waiting for child
    pid_t w;
    while ((w = waitpid(pid, &status, WUNTRACED)) == -1) {
        if (errno == EINTR) continue;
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

    terminal_claim_for_shell();

    if (WIFSTOPPED(status)) {
        pid_t *saved_pids = malloc(sizeof(pid_t));
        char **saved_names = malloc(sizeof(char*));
        char **saved_full = malloc(sizeof(char*));
        saved_pids[0] = pid;
        saved_names[0] = join_argv(argv, argc);
        saved_full[0] = join_argv(argv, argc);

        jobs_register_stopped(saved_pids, saved_names, saved_full, 1, output_temp_fd, output_fds, output_count);
        //prevent parent from closing these FDs, the job tracker owns them now
        output_temp_fd = -1;
        output_count = 0;
        output_fds = NULL;
    }

    if (output_temp_fd != -1) {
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
        close(output_fds[i]); // each file
    }

    free(output_fds);
    free(argv);

    return 0;
}