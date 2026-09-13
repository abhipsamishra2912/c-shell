#include "token.h"
#include "prompt.h"
#include "hop.h"
#include "frecency.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <string.h>
#include <sys/stat.h>

#define MAX_ENTRIES 1024

static long long current_time() {
    time_t now = time(NULL);

    if (now == (time_t) - 1) { // return on error
        return 0; //time failed 
    } 

    return (long long) now;
}

static int save_entries(const char* file_path, const FrecencyEntry *entries, size_t count) {
    FILE *file = fopen(file_path, "w");

    if (file == NULL) return -1;

    for(size_t i = 0; i < count; i++) {
        if (fprintf(file, "%s\t%lld\t%lld\n", entries[i].path, entries[i].frequency, entries[i].last_visit) < 0) {
            fclose(file);
            return -1;
        }
    }

    if (fclose(file) == EOF) {
        return -1;
    }// on suc ret 0 otherwise EOF

    return 0;
}

static int load_entries(const char* file_path, FrecencyEntry *entries, size_t *count) {
    FILE *file = fopen(file_path, "r");

    if (file == NULL) {
        *count = 0;
        return 0;
    }

    *count = 0;

    while(*count < MAX_ENTRIES) {
        FrecencyEntry* entry = &entries[*count];

        if (fscanf(file, "%4095[^\t]\t%lld\t%lld\n", entry->path, &entry->frequency, &entry->last_visit) != 3) {
            // regex: upto 4095 without a tab then tab then lld freq, tab lld last
            break;
        }

        (*count)++;
    }

    fclose(file);

    return 0;
}

int update_frecency(const char* file_path, const char* directory) {
    if (file_path == NULL || directory == NULL) return -1;

    FrecencyEntry *entries = malloc(sizeof(FrecencyEntry) * MAX_ENTRIES);
    size_t count = 0;

    if (load_entries(file_path, entries, &count) == -1) return -1;

    long long now = current_time();

    // int found = 0;
    // size_t best_index = 0;
    // long long best_score = 0;

    for (size_t i = 0; i < count; i++) {
        if (strcmp(entries[i].path, directory) == 0) {
            // if already present
            entries[i].frequency++;
            entries[i].last_visit = now;

            return save_entries(file_path, entries, count);
        }
    }

    // not found new entry
    if (count >= MAX_ENTRIES) return -1; // overflow

    if (snprintf(entries[count].path, sizeof(entries[count].path), "%s", directory) < 0) {
        return -1;
    } 

    entries[count].frequency = 1;
    entries[count].last_visit = now;

    count++;

    return save_entries(file_path, entries, count);

    free(entries);

    return 0;
}

static long long calculate_score(const FrecencyEntry *entry) {
    return (entry->frequency * 1000000UL) + (entry->last_visit - 1700000000ULL);
}

int find_frecency(const char* file_path, const char* query, char* result, size_t result_size) {
    if (file_path == NULL || query == NULL || result == NULL || result_size == 0) {
        return -1;
    }

    FrecencyEntry *entries = malloc(sizeof(FrecencyEntry) * MAX_ENTRIES);

    size_t count = 0;
    
    if (load_entries(file_path, entries, &count) == -1) return -1;

    int found = 0;
    size_t best_index = 0;
    unsigned long best_score = 0;

    for (size_t i = 0; i < count; i++) {
        if(strstr(entries[i].path, query) == NULL) continue; // match for substring not found

        struct stat info; // struct stat to save info about file

        if (stat(entries[i].path, &info) == -1) {
            continue; // saving info fails
        }

        if (!S_ISDIR(info.st_mode)) continue; // if not directory

        unsigned long score = calculate_score(&entries[i]);        

        if (!found || score > best_score) {
            found = 1;
            best_index = i;
            best_score = score;
        }
    }

    if(!found) return -1;

    if (snprintf(result, result_size, "%s", entries[best_index].path) < 0) return -1; //shouldnt fail
    // jst in case

    if (strlen(entries[best_index].path) >= result_size) return -1;

    free(entries);

    return 0;
}