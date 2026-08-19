#include "prompt.h"
#include <stdio.h>
#include <stdlib.h>

int main() {
    shellState shell;

    if(prompt_init(&shell) == -1) {
        return -1;
    }

    char* line = NULL;
    /*If *lineptr is set to NULL before the call, then getline() will allocate a buffer for storing the line.  
    This buffer should be freed by the user program even if getline() failed.*/
    size_t capacity = 0;

    while(1) {
        if (display_prompt(&shell) == -1) {
            return -1;
        }
        // on success getline returns the number of characters
        // on failure -1

        ssize_t input = getline(&line, &capacity, stdin);
        // last is file stream
        if (input == -1) break;
    }
    
    free(line);

    return 0;
}