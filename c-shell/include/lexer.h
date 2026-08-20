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
} TokenType;

extern const char* TokenTypeNames[];

typedef struct Token{
    TokenType type; // number
    char* value; // what word or char or char* wtever
    struct Token* next;
} Token;

int lexer(const char* line, Token **tokens); 

void free_tokens(Token *tokens);

#endif