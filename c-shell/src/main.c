#include "prompt.h"
#include "lexer.h"
#include "token.h"
#include "parser.h"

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

        Token *tokens = NULL;

        if (lexer(line, &tokens) == -1) {
            fprintf(stderr, "cshell: invalid syntax\n");
            continue;
        }

        if (parse(tokens) == -1) {
            fprintf(stderr, "cshell: invalid syntax\n");
            continue;
        }

        // Token *current = tokens;

        // while(current != NULL) {
        //     printf("%s: [%s]\n", TokenTypeNames[current->type], current->value);
        //     current = current->next;
        // }

        free_tokens(tokens);

        // printf("%s\n", line);
    }

    free(line);

    return 0;
}