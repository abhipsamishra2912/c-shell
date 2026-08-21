#include "lexer.h"
#include "token.h"

#include <ctype.h>
#include <stdlib.h>
#include <string.h>

// skip_whitespace using isspace
// make  isoperator 
// isword if not operator whitespace, quote or escaped

const char* TokenTypeNames[] = {
    "TOKEN_PIPE",
    "TOKEN_AMP",
    "TOKEN_SEMI",
    "TOKEN_LT",
    "TOKEN_GT",
    "TOKEN_GTGT",
    "TOKEN_WORD"
};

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

int is_operator_char(char c) {
    return c == '|' || c == '&' || c == ';' || c == '<' || c == '>';
}

int add_operator(const char *line, size_t *index, Token **head, Token **tail) {
    char c = line[*index];

    TokenType type;
    const char *value;
    
    if (c == '>' && line[*index + 1] == '>') {
        type = TOKEN_GTGT;
        value = ">>";
        *index += 2;
    } 
    else {
        switch (c) {
            case '|':
                type = TOKEN_PIPE;
                value = "|";
                break;

            case '&':
                type = TOKEN_AMP;
                value = "&";
                break;

            case ';':
                type = TOKEN_SEMI;
                value = ";";
                break;

            case '<':
                type = TOKEN_LT;
                value = "<";
                break;

            case '>':
                type = TOKEN_GT;
                value = ">";
                break;

            default:
                return -1;
        }

        *index += 1;
    }

    Token *token = malloc(sizeof(Token));

    if (token == NULL) {
        return -1;
    }

    token->type = type;
    token->value = strdup(value); // returns pointer to new string 
    // copy of original string
    token->next = NULL;

    if (token->value == NULL) {
        free(token);
        return -1;
    }

    append_token(head, tail, token);

    return 0;
}

int add_word(const char *value, size_t length, Token **head, Token **tail) {
    char *word = malloc(length + 1);

    if (word == NULL) {
        return -1;
    }

    memcpy(word, value, length);
    word[length] = '\0';

    Token *token = malloc(sizeof(Token));

    if (token == NULL) {
        free(word);
        return -1;
    }

    token->type = TOKEN_WORD;
    token->value = word;
    token->next = NULL;

    append_token(head, tail, token);

    return 0;
}

int append_char(char **buffer, size_t *length, size_t *capacity, char c) {
    if (*length + 2 > *capacity) {
        size_t new_capacity;

        if (*capacity == 0) {
            new_capacity = 16;
        } else {
            new_capacity = *capacity * 2;
        }

        char *new_buffer = realloc(*buffer, new_capacity); // bigger memory block but dont replace prev 

        if (new_buffer == NULL) {
            return -1;
        }

        *buffer = new_buffer;
        *capacity = new_capacity;
    }

    (*buffer)[*length] = c;
    (*length)++;
    (*buffer)[*length] = '\0';

    return 0;
}


int lexer(const char *line, Token **tokens) {
    if (line == NULL || tokens == NULL) {
        return -1;
    }

    *tokens = NULL;

    Token *tail = NULL;

    size_t i = 0;

    while (line[i] != '\0') {// for the whole input
        if (isspace((unsigned char)line[i])) {
            i++;
            continue;
        }

        if (is_operator_char(line[i])) {
            if (add_operator(line, &i, tokens, &tail) == -1) {
                free_tokens(*tokens); // in token.c later
                *tokens = NULL;
                return -1;
            }
            continue;
        }

        char *buffer = NULL; // same thing for all words 
        // free before using
        size_t length = 0;
        size_t capacity = 0;

        while (line[i] != '\0') { // for each word cuz we went through spaces
            char c = line[i];

            if (isspace((unsigned char)c)) {
                break; 
            }

            if (is_operator_char(c)) {
                break; 
            }

            if (c == '\\') {
                i++;
                if (line[i] == '\0' || line[i] == '\n') { // if next is terminated 
                    free(buffer);
                    free_tokens(*tokens);
                    *tokens = NULL;
                    return -1;
                }
                if (append_char(&buffer, &length, &capacity, line[i]) == -1) {
                    free(buffer);
                    free_tokens(*tokens);
                    *tokens = NULL;
                    return -1;
                }
                i++;
                continue;
            }

            if (c == '\'') {
                i++;
                while (line[i] != '\0' && line[i] != '\'') {
                    if (append_char( &buffer, &length, &capacity, line[i]) == -1) {
                        free(buffer);
                        free_tokens(*tokens);
                        *tokens = NULL;
                        return -1;
                    }
                    i++;
                }

                if (line[i] == '\0') {
                    free(buffer);
                    free_tokens(*tokens);
                    *tokens = NULL;
                    return -1;
                }
                i++;
                continue;
            }

            if (c == '"') {
                i++;
                while (line[i] != '\0' && line[i] != '"') {
                    if (line[i] == '\\') {
                        if (line[i + 1] == '\0') {
                            free(buffer);
                            free_tokens(*tokens);
                            *tokens = NULL;
                            return -1; // terminate then done
                            // error basically
                        }
                        if (line[i + 1] == '"' || line[i + 1] == '\\') { // quote close or escape
                            if (append_char(&buffer, &length, &capacity, line[i + 1]) == -1) {
                                free(buffer);
                                free_tokens(*tokens);
                                *tokens = NULL;
                                return -1;
                                // special char inside
                            }
                            i += 2;
                            continue;
                        }

                        if (append_char(&buffer, &length, &capacity, '\\') == -1) { // anything else stays same
                            free(buffer);
                            free_tokens(*tokens);
                            *tokens = NULL;
                            return -1;
                        }
                        i++;
                        if (append_char(&buffer, &length, &capacity, line[i]) == -1) {
                            free(buffer); // add next
                            free_tokens(*tokens);
                            *tokens = NULL;
                            return -1;
                        }
                        i++;
                        continue;
                    }

                    if (append_char(&buffer, &length, &capacity, line[i]) == -1) {
                        free(buffer); // if not \ then just add whtever
                        free_tokens(*tokens);
                        *tokens = NULL;
                        return -1;
                    }
                    i++;
                }

                if (line[i] == '\0') {
                    free(buffer);
                    free_tokens(*tokens);
                    *tokens = NULL;
                    return -1;
                    // error case no closing "
                }
                i++;
                continue;
            }

            if (append_char(&buffer, &length, &capacity, c) == -1) {
                free(buffer);
                free_tokens(*tokens);
                *tokens = NULL;
                return -1; // normal letter just add to buffer to make word
            }
            i++;
        }

        if (buffer == NULL) {
            buffer = strdup("");
            if (buffer == NULL) {
                free_tokens(*tokens);
                *tokens = NULL;
                return -1;
            }
        }

        if (add_word(buffer, length, tokens, &tail) == -1) {
            free(buffer);
            free_tokens(*tokens);
            *tokens = NULL;
            return -1;
        }

        free(buffer);
    }

    return 0;
}