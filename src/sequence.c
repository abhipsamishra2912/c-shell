#include <stdio.h>
#include <stdlib.h>

#include "sequence.h"
#include "execute.h"
#include "dispatch.h"

static Token *find_semicolon(Token* tokens) {
    Token* current = tokens;

    while (current != NULL) {
        if (current->type == TOKEN_SEMI) {
            return current;
        }
        current = current->next;
    }

    return NULL;
}

int execute_sequence(shellState *shell, Token *tokens) {
    Token *start = tokens;

    while (start != NULL) {
        Token *semi = find_semicolon(start);
        Token *next = NULL;

        if (semi != NULL) {
            next = semi->next;
            semi->next = NULL;
        }

        int result = execute_shell_command(shell, start);

        if (semi != NULL) {
            semi->next = next;
        }

        if (result == EXEC_COMMAND_NOT_FOUND) {
            return -1;
        }

        if (next == NULL) {
            break;
        }

        start = next;
    }

    return 0;
}