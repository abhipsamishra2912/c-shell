#include "lexer.h"
#include "token.h"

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

void append_token(Token **head, Token **tail, Token* new_token) {
    if (*head == NULL) {
        *head = new_token;
        *tail = new_token;
    }
    else {
        (*tail)->next = new_token;
        *tail = new_token;
    }
}