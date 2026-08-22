#include "reveal.h"

#include <stdio.h>
#include <limits.h>
#include <string.h>
#include <unistd.h>
#include <dirent.h>
#include <sys/stat.h>
#include <stdlib.h>

// functions
/*parse_reveal_args
resolve_reveal_args
reveal directory(main one)*/

typedef struct RevealOptions {
    int show_hidden;
    int recursive;
    const char* path;
} RevealOptions;

static int compare_names(const void *a, const void *b) {
    const char *name_a = *(const char* const*)a;
    const char *name_b = *(const char* const*)b;

    return strcmp(name_a, name_b);
}

static int parse_reveal_args(int argc, char **argv, RevealOptions *options) {
    options->show_hidden = 0;
    options->recursive = 0;
    options->path = NULL;

    for (int i = 0; i < argc; i++) {
        const char *arg = argv[i]; // arg store curr argument

        if (arg[0] == '-') { // jst - for path
            if (strcmp(arg, "-") == 0) {
                if (options->path != NULL) { // if a path was already provided 
                    return -1;
                }
                options->path = arg; // path is jst -
                continue;
            }

            for (size_t j = 1; arg[j] != '\0'; j++) {
                if (arg[j] == 'a') {
                    options->show_hidden = 1;
                }
                else if (arg[j] == 't') {
                    options->recursive = 1;
                }
                else {              //flags 
                    return -1;
                }
            }

            continue;
        }

        if (options->path != NULL) {
            return -1; // still give smthng jst name then invqalid
            // jst name without - 
        }

        options->path = arg; // nothing provided means dir itself
    }

    return 0;
}

static int resolve_path(const shellState *shell, const char *argument, char *result, size_t result_size) {
    if (argument == NULL) { // argument is options.path
        if (getcwd(result, result_size) == NULL) {
            return -1;
        }
        return 0;
    }

    if (strcmp(argument, "~") == 0) {
        if (snprintf(result, result_size, "%s", shell->home) < 0) { // ls home
            return -1;
        }

        if (strlen(shell->home) >= result_size) {
            return -1; // error mostly not happening
        }
        return 0;
    }

    if (strcmp(argument, "-") == 0) {
        if (!shell->has_previous_dir) {
            return -1;
        }

        if (snprintf(result, result_size, "%s", shell->previous_dir) < 0) {
            return -1;
        }

        if (strlen(shell->previous_dir) >= result_size) {
            return -1;
        }

        return 0; //prev dir case ls
    }

    if (argument[0] == '/') {
        if (snprintf(result, result_size, "%s", argument) < 0) {
            return -1; 
        }
        // abs path
        if (strlen(argument) >= result_size) {
            return -1;
        }

        return 0;
    }

    char cwd[PATH_MAX];

    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        return -1;
    } 

    int written = snprintf(result, result_size, "%s/%s", cwd, argument); // final path

    if (written < 0 || (size_t)written >= result_size) {
        return -1;
    }

    return 0;
}

static int is_directory(const char *path){
    struct stat info;

    if (stat(path, &info) == -1) {
        return 0; // file info about path is put in info    
    }

    return S_ISDIR(info.st_mode);
}

static int reveal_directory(const char *path, int show_hidden, int recursive, const char *display_prefix) {
    DIR *dir = opendir(path); // return stream to dir 

    if (dir == NULL) {
        return -1;
    }

    char **names = NULL;
    size_t count = 0;
    size_t capacity = 0;

    struct dirent *entry; // return type of readdir

    while ((entry = readdir(dir)) != NULL) {
        const char *name = entry->d_name; // dname has null terminated filename
        if (!show_hidden && name[0] == '.') {
            continue; // hidden
        }

        if (count == capacity) {
            size_t new_capacity;

            if (capacity == 0) {
                new_capacity = 16;
            }
            else {
                new_capacity = capacity * 2;
            }

            char **new_names = realloc(names, new_capacity * sizeof(char *)); // names array sort of realloc as per req

            if (new_names == NULL) {
                for (size_t i = 0; i < count; i++) {
                    free(names[i]);
                }

                free(names);
                closedir(dir);

                return -1;
            } //error handling 

            names = new_names;
            capacity = new_capacity; //reading done memory allocation done 
        }

        names[count] = strdup(name); // strdup duplicate a string
        if (names[count] == NULL) {
            for (size_t i = 0; i < count; i++) {
                free(names[i]);
            }

            free(names);
            closedir(dir);

            return -1;
        }

        count++; // count now has no of files
    }

    closedir(dir); // files stored close dir

    qsort(names, count, sizeof(char *), compare_names);
     for (size_t i = 0; i < count; i++) {

        char full_path[PATH_MAX];

        int written = snprintf(full_path, sizeof(full_path), "%s/%s", path, names[i]); // path from dir

        if (written < 0 || (size_t)written >= sizeof(full_path)) {
            for (size_t j = 0; j < count; j++) {
                free(names[j]);
            }

            free(names);
            return -1;
        }

        struct stat info;

        if (stat(full_path, &info) == -1) {
            continue;
        } // next one

        if (S_ISDIR(info.st_mode)) {
            if (display_prefix == NULL) {
                printf("%s/\n", names[i]);
            }
            else {
                printf("%s/%s/\n", display_prefix, names[i]);
            }
        }
        else {
            if (display_prefix == NULL) {
                printf("%s\n", names[i]);
            }
            else {
                printf("%s/%s\n", display_prefix, names[i]);
            }
        }
    }

    if (!recursive) {
        for (size_t i = 0; i < count; i++) {
            free(names[i]);
        }

        free(names);

        return 0;
    }

    for (size_t i = 0; i < count; i++) {
        if (strcmp(names[i], ".") == 0 || strcmp(names[i], "..") == 0) {
            continue; // dont recurse on them -> infinite loop
        }

        char full_path[PATH_MAX];

         int written = snprintf(full_path, sizeof(full_path), "%s/%s", path, names[i]);

        if (written < 0 ||
            (size_t)written >= sizeof(full_path)) {
            continue;
        }

        struct stat info;

        if (stat(full_path, &info) == -1) {
            continue;
        }

        if (!S_ISDIR(info.st_mode)) {
            continue;
        }

        char new_prefix[PATH_MAX];

        if (display_prefix == NULL) {
            int written = snprintf(new_prefix, sizeof(new_prefix), "%s", names[i]);

            if (written < 0 || (size_t)written >= sizeof(new_prefix)) {
                continue;
            }
        }
        else {
            int written = snprintf(new_prefix, sizeof(new_prefix), "%s/%s", display_prefix, names[i]);

            if (written < 0 || (size_t)written >= sizeof(new_prefix)) {
                continue;
            }
        }

        if (reveal_directory(full_path, show_hidden, recursive, new_prefix) == -1) {
            continue;
        }
    }

    for (size_t i = 0; i < count; i++) {
        free(names[i]);
    }

    free(names);

    return 0;
}

int reveal(shellState* shell, int argc, char** argv) {
    if (shell == NULL) return -1;

    RevealOptions options;

    if (parse_reveal_args(argc, argv, &options) == -1) {
        fprintf(stderr, "reveal: invalid syntax\n"); // resolve flags
        return -1;
    }

    char path[PATH_MAX];

    if (resolve_path(shell, options.path, path, sizeof(path)) == -1) {
        fprintf(stderr, "reveal: no such directory\n");
        return -1;
    }

    if (!is_directory(path)) {
        fprintf(stderr, "reveal: no such directory\n");
        return -1;
    }

    if (reveal_directory(path, options.show_hidden, options.recursive, NULL) == -1) {
        fprintf(stderr, "reveal: no such directory\n");
        return -1;
    }

    return 0;
}