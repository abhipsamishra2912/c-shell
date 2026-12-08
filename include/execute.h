#ifndef EXECUTE_H
#define EXECUTE_H

#include <stddef.h>

#include "token.h"

#define EXEC_SUCCESS 0
#define EXEC_COMMAND_NOT_FOUND -1
#define EXEC_PROGRAM_FAILED 1

int execute_command(Token *tokens);

int copy_file(int source_fd, int destination_fd);
int prepare_input(Token *tokens, int *temp_fd);
int prepare_output(Token *tokens, int **output_fds, int *output_count);
int find_command(const char *command, char *result, size_t size);
char **build_argv(Token *start, int *argc);
Token *find_stage_end(Token *start);

#endif