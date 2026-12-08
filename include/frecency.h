#ifndef FREQUENCY_H
#define FREQUENCY_H

#include <limits.h>
#include <stdlib.h>

#define PATH_MAX 4096

typedef struct FrecencyEntry {
    char path[PATH_MAX];
    long long frequency;
    long long last_visit;
} FrecencyEntry;

int update_frecency(const char* file_path, const char* directory);

int find_frecency(const char* file_path, const char* query, char* result, size_t result_size);

#endif