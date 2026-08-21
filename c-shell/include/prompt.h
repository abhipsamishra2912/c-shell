#ifndef PROMPT_H
#define PROMPT_H

#include <limits.h>

typedef struct shellState{
    char home[PATH_MAX];
    char username[LOGIN_NAME_MAX + 1];
    char hostname[HOST_NAME_MAX + 1];
    char previous_dir[PATH_MAX];
    int has_previous_dir;
}shellState;

int prompt_init(shellState* shell);
int display_prompt(const shellState* shell);
// forbid changes

#endif