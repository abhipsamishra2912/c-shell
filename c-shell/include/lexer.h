#ifndef LEXER_H
#define LEXER_H

#include "token.h"

extern const char* TokenTypeNames[];

int lexer(const char* line, Token **tokens); 

void free_tokens(Token *tokens);

#endif