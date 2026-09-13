#include "dispatch.h"
#include "hop.h"
#include "reveal.h"
#include "peek.h"
#include "locate.h"
#include "execute.h"
#include "sequence.h"
#include "jobs.h"
#include "resume.h"
#include "ping.h"
#include "spy.h"
#include "snoop.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int build_builtin_argv(Token *tokens, char ***argv_out) {
    int argc = 0;
    Token *current = tokens;

    while (current != NULL && current->type == TOKEN_WORD) {
        argc++;
        current = current->next;
    }

    *argv_out = NULL;

    if (argc == 0) {
        return 0;
    }

    char **argv = malloc((size_t)argc * sizeof(*argv));

    if (argv == NULL) {
        fprintf(stderr, "cshell: memory allocation failed\n");
        return -1;
    }

    current = tokens;

    for (int i = 0; i < argc; i++) {
        argv[i] = current->value;
        current = current->next;
    }

    *argv_out = argv;
    return argc;
}

int execute_shell_command(shellState *shell, Token *tokens) {
    if (tokens == NULL || tokens->type != TOKEN_WORD) {
        return -1;
    }

    // hop
    if (strcmp(tokens->value, "hop") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) {
            return -1;
        }

        int result = hop(shell, argc, argv);

        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // reveal
    if (strcmp(tokens->value, "reveal") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) {
            return reveal(shell, 0, NULL);
        }

        int result = reveal(shell, argc, argv);

        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // peek
    if (strcmp(tokens->value, "peek") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) {
            return execute_peek(0, NULL);
        }

        int result = execute_peek(argc, argv);

        if (!last_byte_newline) {
            printf("\n");
        }

        free(argv);
        return (result == -1) ? 1 : 0;
    }

    //locate
    if (strcmp(tokens->value, "locate") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) {
            return execute_locate(0, NULL);
        }

        int result = execute_locate(argc, argv);

        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // activities
    if (strcmp(tokens->value, "activities") == 0 &&
        tokens->next == NULL) {

        jobs_print_activities();
        return 0;
    }

    // resume
    if (strcmp(tokens->value, "resume") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) {
            return -1;
        }

        int result = execute_resume(argc, argv);
        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // ping for e4
    if (strcmp(tokens->value, "ping") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);

        if (argc < 0) return -1;
        
        int result = execute_ping(argc, argv);
        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // spy f1
    if (strcmp(tokens->value, "spy") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);
        if (argc < 0) return -1;
        
        int result = execute_spy(argc, argv);
        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // snoop f2
    if (strcmp(tokens->value, "snoop") == 0) {
        char **argv = NULL;
        int argc = build_builtin_argv(tokens->next, &argv);
        if (argc < 0) return -1;
        
        int result = execute_snoop(argc, argv);
        free(argv);
        return (result == -1) ? 1 : 0;
    }

    // otherwise
    return execute_command(tokens);
}