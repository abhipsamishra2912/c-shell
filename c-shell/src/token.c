#include "lexer.h"

#include <stdlib.h>

void free_tokens(Token *tokens)
{
    while (tokens != NULL) {

        Token *next = tokens->next;

        free(tokens->value);
        free(tokens);

        tokens = next;
    }
}