#ifndef LEXER_H
#define LEXER_H

typedef enum {
    TOKEN_PIPE,
    TOKEN_AMP,
    TOKEN_SEMI,
    TOKEN_LT,
    TOKEN_GT,
    TOKEN_GTGT, 
    TOKEN_WORD
} tokenType;

typedef struct {
    tokenType type; // number
    char* value; // what word or char or char* wtever
} token;

int lexer(const char* line, token **tokens); //2d array of tokenns
void free_tokens(token *tokens, int count);

#endif