#include "parser.h"

#include <stdlib.h>
// start with parsing word if not word -1
// recursively call separate parse function for each type thereafter
// static so not visible to external


static int parse_line(Token **current);
static int parse_arg(Token **current);
static int parse_cmd(Token **current);
static int parse_tgt(Token **current);
static int parse_bg(Token **current);

static void advance(Token** current) {
    *current = (*current) -> next;
}

static int parse_line(Token **current) {
    if (*current == NULL) {
        return 0;
    }

    if((*current)->type != TOKEN_WORD) {
        return -1;
    }

    advance(current);
    return parse_arg(current);
}


static int parse_arg(Token** current) {
    if (*current == NULL) return 0;

    switch((*current)->type) {
        case TOKEN_WORD:
            advance(current);
            return parse_arg(current);
        
        case TOKEN_LT:
            advance(current);
            return parse_tgt(current);

        case TOKEN_GT:
            advance(current);
            return parse_tgt(current);

        case TOKEN_GTGT:
            advance(current);
            return parse_tgt(current);
        
        case TOKEN_PIPE:
            advance(current);
            return parse_cmd(current);

        case TOKEN_SEMI:
            advance(current);
            return parse_cmd(current);

        case TOKEN_AMP:
            advance(current);
            return parse_bg(current);

        default:
            return -1;
    }
}


static int parse_cmd(Token** current) {
    if (*current == NULL) return -1;

    if ((*current)->type != TOKEN_WORD) {
        return -1;
    }

    advance(current);
    return parse_arg(current);
}

static int parse_tgt(Token** current) {
    if (*current == NULL) return -1;

    if ((*current)->type != TOKEN_WORD) {
        return -1;
    }

    advance(current);
    return parse_arg(current);
}

static int parse_bg(Token ** current) {
    if (*current == NULL) {
        return 0;
    }

    if((*current)->type != TOKEN_WORD) {
        return -1;
    }

    advance(current);
    return parse_arg(current);    
}

int parse(Token* tokens) {
    Token* current = tokens;
    
    if(parse_line(&current) == -1) {
        return -1;
    }

    if (current != NULL) return -1;

    return 0;
}