#include "locate.h"

#include <stdio.h>
#include <stdlib.h>
#include <limits.h>
#include <stddef.h>
#include <sys/stat.h> // struct stat    
#include <unistd.h> // access
#include <string.h>

/*$PATH environment variable gives a list of folders.*/
//colon-separated list of directory paths where your shell searches for executable programs when you type a command.
// so here jst search for everything in whtever is in path

static int is_executable_file(char* filepath) {
    struct stat info; // stores data about files

    if (stat(filepath, &info) == -1) { // if data couldnt be written into info basically couldnt be found
        return 0; // 0 means not exec
    }

    if (!S_ISREG(info.st_mode)) {
        // check if a given file mode is regular file like
        // bin or text
        return 0;
    }
    
    return (access(filepath, X_OK) == 0);
    // X_OK whether file exists and grants execute permissions so if it succeds zero returned
    // this means executable
    // if executable return 1
}

static int print_absolute_path(const char *filepath) {
    char absolute_path[PATH_MAX];

    if (filepath[0] == '/') { // then already absolute
        if (snprintf(absolute_path, sizeof(absolute_path), "%s", filepath) < 0) {
            return -1; // so jst print it
        }
    }
    else {
        char cwd[PATH_MAX];

        if (getcwd(cwd, sizeof(cwd)) == NULL) {
            return -1; // cwd put in cwd array
        }

        if (snprintf(absolute_path, sizeof(absolute_path), "%s/%s", cwd, filepath) < 0) {
            return -1; // cwd/filepath reltive to cwd
        }
    }

    printf("%s\n", absolute_path);

    return 0;
}

static int locate_one(char* filename) {
    int found = 0;

    char cwd_path[PATH_MAX];

    int written = snprintf(cwd_path, sizeof(cwd_path), "./%s", filename); // now cwdpath has ./filename

    if (written >= 0 && (size_t)written < sizeof(cwd_path) && is_executable_file(cwd_path)) {// if write success and executable
        if (print_absolute_path(cwd_path) < 0) { 
            return -1;
        }
        found = 1; // found it
    }// on success
    // found in cwd

    const char* path_env = getenv("PATH"); // gets $PATH

    if (path_env != NULL) {
        char* path_copy = strdup(path_env); // duplicate this string and return pointer to it

        char *saveptr = NULL;

        char *directory = strtok_r(path_copy, ":", &saveptr); // splits path's return value by : 
        // savptr saves where strtok searched last
        // from pathcopy we replace each block with null term
        // and each block is saved to directory 

        while (directory != NULL) {
            char full_path[PATH_MAX];

            written = snprintf(full_path, sizeof(full_path), "%s/%s", directory, filename);

            if (written >= 0 && (size_t)written < sizeof(full_path) && is_executable_file(full_path)) {
                if (print_absolute_path(full_path) < 0) {
                    free(path_copy);
                    return -1;
                }
                found = 1;
            }
            directory = strtok_r(NULL, ":", &saveptr); // continues from saveptr
        }

        free(path_copy);
    }

    if (!found) {
        fprintf(stderr, "locate: command not found (%s)\n", filename);
    }
    
    return 0;
}

int execute_locate(int argc, char** argv) {
    if (argc == 0) {
        fprintf(stderr, "locate: invalid syntax\n");
        return -1;
    }
    

    for (int i = 0; i < argc; i++) { // locate for each
        if (locate_one(argv[i]) < 0) return -1;
    }

    return 0;
}