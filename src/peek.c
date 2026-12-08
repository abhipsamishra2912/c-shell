#include "peek.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>

#define BUFFER_SIZE 4096

typedef struct PeekOptions {
    int number;
    int reverse;
} PeekOptions;

int last_byte_newline = 1;

static int parse_peek_args(int argc, char **argv, PeekOptions *options, int *first_file) {
    options->number = 0;
    options->reverse = 0;

    int i = 0;
    while (i < argc) {
        const char *arg = argv[i];

        if (arg[0] != '-' || strcmp(arg, "-") == 0) {
            break; 
        }

        for (int j = 1; arg[j] != '\0'; j++) {
            if (arg[j] == 'n') {
                options->number = 1;
            } else if (arg[j] == 'r') {
                options->reverse = 1;
            } else {
                fprintf(stderr, "peek: invalid option\n");
                return -1;
            }
        }
        i++;
    }

    *first_file = i;
    return 0;
}

static int write_all(const char *buffer, size_t count) {
    size_t written = 0;

    while (written < count) {
        ssize_t result = write(STDOUT_FILENO, buffer + written, count - written);
        // write to stdout from buff + writ to count - wri

        if (result < 0) return -1;
        // if fails
        written += result;
    }
    if (count > 0) {
        last_byte_newline = (buffer[count - 1] == '\n');
    }

    return 0;
}

static int print_file_normal(int fd) {
    char buffer[BUFFER_SIZE];
    ssize_t bytes_read;

    while ((bytes_read = read(fd, buffer, sizeof(buffer))) > 0) {
        if (write_all(buffer, bytes_read) < 0) 
            return -1;
    }
    return (bytes_read < 0) ? -1 : 0; // empty case ko do not tr8 as error
}

static int count_nonempty_lines(int fd, long long *count) {
    char buffer[BUFFER_SIZE];
    ssize_t bytes_read;
    int line_has_content = 0;
    *count = 0;

    if (lseek(fd, 0, SEEK_SET) == (off_t)-1) return -1;

    while ((bytes_read = read(fd, buffer, sizeof(buffer))) > 0) {
        for (ssize_t i = 0; i < bytes_read; i++) {
            if (buffer[i] == '\n') {
                if (line_has_content) 
                    (*count)++;
                line_has_content = 0;
            } 
            else {
                line_has_content = 1;
            }
        }
    }

    if (bytes_read < 0) return -1;
    if (line_has_content) (*count)++;

    if (lseek(fd, 0, SEEK_SET) == (off_t)-1) return -1; // move offset back to start otherwise function calling will fail

    return 0;
}

static int print_line(const char *line, size_t length, int number, long long line_number) {
    if (number) {
        char number_buffer[64];

        int n = snprintf(number_buffer, sizeof(number_buffer), "%lld ", line_number); // convert line no to string and put before

        if (n < 0 || (size_t)n >= sizeof(number_buffer) || write_all(number_buffer, n) < 0) {
            return -1;
        }
    }

    if (length > 0 && write_all(line, length) < 0) return -1;

    if (length == 0 || line[length - 1] != '\n') {
        if (write_all("\n", 1) < 0) return -1;
        // if it doesnt end with \n then add \n 
        // if empty also add \n
    }

    return 0;
}

static int reverse_regular_file(int fd, int number, long long *global_line_number) {
    long long total_nonempty = 0;
    long long start_number = *global_line_number;

    if (number) {
        if (count_nonempty_lines(fd, &total_nonempty) < 0)
            return -1;
    }

    off_t file_size = lseek(fd, 0, SEEK_END);
    if (file_size == (off_t)-1) return -1;

    off_t current_end = file_size;
    char *line = NULL;
    size_t line_size = 0, line_capacity = 0;
    long long printed_nonempty = 0;

    int have_found_any_delim = 0;   // true after the first '\n' in the WHOLE file scan

    while (current_end > 0) {
        off_t chunk_start = (current_end > BUFFER_SIZE) ? current_end - BUFFER_SIZE : 0;
        size_t chunk_size = (size_t)(current_end - chunk_start);

        if (lseek(fd, chunk_start, SEEK_SET) == (off_t)-1) { 
            free(line); 
            return -1; 
        }

        char buffer[BUFFER_SIZE];
        ssize_t bytes_read = read(fd, buffer, chunk_size);
        if (bytes_read < 0) { 
            free(line); 
            return -1; 
        }

        ssize_t right_bound = bytes_read; // exclusive end of the unflushed segment (buffer-relative)

        for (ssize_t i = bytes_read - 1; i >= 0; i--) {
            if (buffer[i] != '\n') continue;

            size_t seg_len = (size_t)(right_bound - (i + 1));
            int is_eof = !have_found_any_delim;
            have_found_any_delim = 1;

            if (!(is_eof && seg_len == 0 && line_size == 0)) {
                size_t new_size = seg_len + line_size;

                if (new_size > line_capacity) {
                    size_t new_cap = line_capacity == 0 ? 256 : line_capacity;

                    while (new_cap < new_size) {
                        new_cap *= 2;
                    }

                    char *new_line = realloc(line, new_cap);

                    if (!new_line) { 
                        free(line); 
                        return -1; 
                    }
                    line = new_line;
                    line_capacity = new_cap;
                }
                if (seg_len > 0) {
                    memmove(line + seg_len, line, line_size);
                    memcpy(line, buffer + i + 1, seg_len);

                    line_size = new_size;
                }

                int is_nonempty = 0;
                for (size_t j = 0; j < line_size; j++)
                    if (line[j] != '\n') { 
                        is_nonempty = 1; 
                        break; 
                }

                long long current_line_num = 0;
                if (number && is_nonempty)
                    current_line_num = start_number + total_nonempty - printed_nonempty;

                if (print_line(line, line_size, number && is_nonempty, current_line_num) < 0) {
                    free(line);
                    return -1;
                }
                if (is_nonempty) printed_nonempty++;
                line_size = 0;
            }

            right_bound = i;
        }

        size_t rem = (size_t)right_bound;
        if (rem > 0) {
            size_t new_size = rem + line_size;

            if (new_size > line_capacity) {
                size_t new_cap = line_capacity == 0 ? 256 : line_capacity;

                while (new_cap < new_size) {
                    new_cap *= 2;
                }

                char *new_line = realloc(line, new_cap);
                if (!new_line) { 
                    free(line); 
                    return -1; 
                }

                line = new_line;
                line_capacity = new_cap;
            }
            memmove(line + rem, line, line_size);
            memcpy(line, buffer, rem);
            // copy n bytes from src to dest even if overlap
                // cuz line already contains part of currline
                // like move existing to right and then put new onleft when readin gin reverse

            line_size = new_size;
        }

        current_end = chunk_start;
    }

    if (file_size > 0) {  // avoid printing blank line
        int is_nonempty = 0;
        for (size_t j = 0; j < line_size; j++)
            if (line[j] != '\n') { is_nonempty = 1; break; }

        long long current_line_num = 0;

        if (number && is_nonempty) // -n
            current_line_num = start_number + total_nonempty - printed_nonempty;

        if (print_line(line, line_size, number && is_nonempty, current_line_num) < 0) {
            free(line);
            return -1;
        }
        if (is_nonempty) printed_nonempty++;
    }

    *global_line_number += total_nonempty;
    free(line);
    return 0;
}
 
static int reverse_stream(int fd, int number, long long *global_line_number) {
    // file from stdin
    char *data = NULL;
    size_t data_size = 0;
    size_t data_capacity = 0;
    char buffer[BUFFER_SIZE];
    ssize_t bytes_read;

    while ((bytes_read = read(fd, buffer, sizeof(buffer))) > 0) {
        size_t new_size = data_size + (size_t)bytes_read;
        // update size
        if (new_size > data_capacity) {
            size_t new_cap = data_capacity == 0 ? BUFFER_SIZE : data_capacity;

            while (new_cap < new_size) {
                new_cap *= 2;
            }

            char *new_data = realloc(data, new_cap);
            if (!new_data) { 
                free(data); 
                return -1; 
            }

            data = new_data;
            data_capacity = new_cap;
        }

        memcpy(data + data_size, buffer, bytes_read); // copy form buffer to bytes_read
        data_size = new_size;
    }

    if (bytes_read < 0 || data_size == 0) {
        free(data);
        return bytes_read < 0 ? -1 : 0;
    }

    long long stream_nonempty = 0;
    if (number) { // if -n
        int has_content = 0;
        for (size_t i = 0; i < data_size; i++) {
            if (data[i] == '\n') {
                if (has_content) stream_nonempty++; 
                has_content = 0;
            } else {
                has_content = 1;
            }
        }
        if (has_content) stream_nonempty++;
    } //count no of non empty lines

    size_t end = data_size; // after we reached eof
    long long printed_nonempty = 0;

    while (end > 0) { // read lines from end till reach start
        size_t line_end = end;
        size_t start = line_end;

        while (start > 0 && data[start - 1] != '\n') {
            start--;
        } // one line

        size_t line_length = end - start;
        int is_nonempty = 0;
        for (size_t i = start; i < end; i++) {
            if (data[i] != '\n') { 
                is_nonempty = 1; 
                break; 
            }
        }

        long long current_line_num = 0;
        if (number && is_nonempty) {
            current_line_num = *global_line_number + stream_nonempty - printed_nonempty; // from b4 + total nonempty - printed alr
        }

        if (print_line(data + start, line_length, number && is_nonempty, current_line_num) < 0) {
            free(data);
            return -1;
        }

        if (is_nonempty) printed_nonempty++;

        if (start == 0) break;
        end = start - 1; // end is one line lesser
    }

    *global_line_number += stream_nonempty;
    free(data);
    return 0;
}

int process_file(const char *path, const PeekOptions *options, long long *global_line_number) {
    int fd;
    int is_stdin = (path == NULL || strcmp(path, "-") == 0); // if no pth name or -

    if (is_stdin) {
        fd = STDIN_FILENO; 
    } 
    else {
        struct stat info;
        if (stat(path, &info) == -1) {
            fprintf(stderr, "peek: no such file or directory\n"); // no match
            return -1;
        }

        if (S_ISDIR(info.st_mode)) {
            fprintf(stderr, "peek: is a directory\n");
            return -1;
        }

        fd = open(path, O_RDONLY);

        if (fd == -1) {
            fprintf(stderr, "peek: no such file or directory\n");
            return -1;
        }
    }

    int result = 0;

    if (options->reverse) {
        if (is_stdin) {
            result = reverse_stream(fd, options->number, global_line_number);
        } 
        else {
            result = reverse_regular_file(fd, options->number, global_line_number);
        }
    } 
    else if (options->number) { // -n with numbering
        char buffer[BUFFER_SIZE];
        char *line = NULL;

        size_t line_size = 0;
        size_t line_capacity = 0;
        ssize_t bytes_read;

        while ((bytes_read = read(fd, buffer, sizeof(buffer))) > 0) { // read return no of bytes
            for (ssize_t i = 0; i < bytes_read; i++) {
                if (line_size + 1 >= line_capacity) {
                    size_t new_cap = line_capacity == 0 ? 256 : line_capacity * 2;
                    // 0->256 and then double each time, cuz more eff

                    char *new_line = realloc(line, new_cap);

                    if (!new_line) { 
                        free(line);
                        if (!is_stdin) {
                            close(fd);
                        } 
                        return -1; 
                    }
                    line = new_line;
                    line_capacity = new_cap; 
                }

                line[line_size++] = buffer[i]; // add curr char to line

                if (buffer[i] == '\n') { //cmplt line read
                    int nonempty = 0;
                    for (size_t j = 0; j < line_size; j++) {
                        if (line[j] != '\n') { 
                            nonempty = 1; 
                            break; 
                        } // jst means that its a real line 
                    }

                    long long line_num;
                    if (nonempty) {
                        line_num = ++(*global_line_number);
                    }
                    else {
                        line_num = 0;
                    }
                    
                    if (print_line(line, line_size, options->number && nonempty, line_num) < 0) {
                        free(line); // failed 
                        if (!is_stdin) {
                            close(fd); // do not close stdin it belongs to shell 
                            // imp
                        }
                        return -1;
                    }
                    line_size = 0;
                }
            }
        }

        if (line_size > 0) { // for left over line at end of file
            int nonempty = 0;
            for (size_t j = 0; j < line_size; j++) {
                if (line[j] != '\n') { 
                    nonempty = 1; 
                    break; 
                }
            }
            long long line_num;
            if (nonempty) {
                line_num = ++(*global_line_number);
            }
            else {
                line_num = 0;
            }

            if (print_line(line, line_size, options->number && nonempty, line_num) < 0) {
                free(line); 
                if (!is_stdin) {
                    close(fd); 
                }
                return -1;
            }
        }

        free(line);
        if (bytes_read < 0) result = -1;
    } 
    else {
        result = print_file_normal(fd);
    }

    if (!is_stdin) close(fd);
    return result;
}

int execute_peek(int argc, char **argv) {
    // last_byte_newline = 1;
    PeekOptions options;
    int first_file;

    if (parse_peek_args(argc, argv, &options, &first_file) < 0) {
        return -1;
    }

    long long global_line_number = 0;

    if (first_file == argc) {
        return process_file(NULL, &options, &global_line_number);
    }

    for (int i = first_file; i < argc; i++) {
        process_file(argv[i], &options, &global_line_number); // if more than one file go one by one 
    }

    return 0;
}