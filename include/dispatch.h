#ifndef DISPATCH_H
#define DISPATCH_H

#include "token.h"
#include "prompt.h"

int execute_shell_command(shellState *shell, Token *tokens);

#endif