#ifndef TOKEN_H
#define TOKEN_H

typedef enum {
    TOKEN_PIPE,
    TOKEN_AMP,
    TOKEN_SEMI,
    TOKEN_LT,
    TOKEN_GT,
    TOKEN_GTGT, 
    TOKEN_WORD
} TokenType;

typedef struct Token{
    TokenType type; // number
    char* value; // what word or char or char* wtever
    struct Token* next;
} Token;

void free_tokens(Token *tokens);

void append_token(Token **head, Token **tail, Token* new_token);

#endif