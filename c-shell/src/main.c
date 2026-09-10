#include "prompt.h"
#include "lexer.h"
#include "token.h"
#include "parser.h"
#include "hop.h"
#include "reveal.h"
#include "peek.h"
#include "locate.h"
#include "execute.h"
#include "sequence.h"
#include "jobs.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stddef.h>
#include <stddef.h>
#include <unistd.h>
#include <sys/types.h>

static shellState *g_shell_for_jobs = NULL;

static void reprompt_wrapper(void) {
    if (g_shell_for_jobs != NULL) {
        display_prompt(g_shell_for_jobs);
    }
}

int main() {
    shellState shell;

    if(prompt_init(&shell) == -1) {
        return -1;
    }

    jobs_init();
    jobs_set_reprompt_callback(reprompt_wrapper);

     g_shell_for_jobs = &shell;

    char* line = NULL;
 
    size_t capacity = 0;

    while (1) {
        if (display_prompt(&shell) == -1) {
            return -1;
        }

        ssize_t input = getline(&line, &capacity, stdin);

        if (input == -1) {
            break;
        }

        Token *tokens = NULL;

        if (lexer(line, &tokens) == -1) {
            fprintf(stderr, "cshell: invalid syntax\n");
            free_tokens(tokens);
            continue;
        }

        if (tokens == NULL) {
            continue;
        }

        if (parse(tokens) == -1) {
            fprintf(stderr, "cshell: invalid syntax\n");
            free_tokens(tokens);
            continue;
        }

        jobs_set_foreground_busy(1);

        if (tokens->type == TOKEN_WORD && tokens->value != NULL && strcmp(tokens->value, "hop") == 0) {
            int argc = 0;
            Token *current = tokens->next;

            while (current != NULL) {
                if (current->type != TOKEN_WORD) {
                    break;
                }

                argc++;
                current = current->next;
            }

            char **argv = NULL;

            if (argc > 0) {
                argv = malloc((size_t)argc * sizeof(*argv));

                if (argv == NULL) {
                    fprintf(stderr, "cshell: memory allocation failed");
                    free_tokens(tokens);
                    continue;
                }

                current = tokens->next;

                for (int i = 0; i < argc; i++) {
                    argv[i] = current->value;
                    current = current->next;
                }
            }

            hop(&shell, argc, argv);

            free(argv);
        }

        else if (tokens->type == TOKEN_WORD && tokens->value != NULL && strcmp(tokens->value, "reveal") == 0) {
            int argc = 0;
            Token *current = tokens;

            while (current != NULL && current->type == TOKEN_WORD) {
                argc++;
                current = current->next; // flag parsing
            }

            if (argc > 0) {
                char **argv = malloc((size_t)argc * sizeof(*argv)); // store flags 
                if (argv == NULL) {
                    fprintf(stderr, "cshell: memory allocation failed");
                    free_tokens(tokens);
                    continue;
                }

                current = tokens;

                for (int i = 0; i < argc; i++) {
                    argv[i] = current->value;
                    current = current->next;
                }

                reveal(&shell, argc - 1, argv + 1);

                free(argv);
            }
        }

        else if (tokens->type == TOKEN_WORD && tokens->value != NULL && strcmp(tokens->value, "peek") == 0) {
            int argc = 0;

            Token *current = tokens;

            while (current != NULL && current->type == TOKEN_WORD) {
                argc++;
                current = current->next;
            }

            if (argc > 0) {
                char **argv = malloc((size_t)argc * sizeof(*argv));

                if (argv == NULL) {
                    fprintf(stderr, "cshell: memory allocation failed\n");
                    free_tokens(tokens);
                    continue;
                }

                current = tokens;

                for (int i = 0; i < argc; i++) {
                    argv[i] = current->value;
                    current = current->next;
                }

                execute_peek(argc - 1, argv + 1);
                // printf("\n");
                if (!last_byte_newline) {
                    printf("\n");
                }

                free(argv);
            }
        }

        else if (tokens->type == TOKEN_WORD && tokens->value != NULL && strcmp(tokens->value, "locate") == 0) {
            int argc = 0;
            Token *current = tokens;

            while (current != NULL && current->type == TOKEN_WORD) {
                argc++;
                current = current->next;
            }

            if (argc > 0) {
                char **argv = malloc((size_t)argc * sizeof(*argv));

                if (argv == NULL) {
                    fprintf(stderr, "cshell: memory allocation failed\n");
                    free_tokens(tokens);
                    continue;
                }

                current = tokens;

                for (int i = 0; i < argc; i++) {
                    argv[i] = current->value;
                    current = current->next;
                }

                execute_locate(argc - 1, argv + 1);

                free(argv);
            }
        }
        else {
            execute_sequence(tokens); // have everything given in input as linked list
        }

        jobs_set_foreground_busy(0);
        jobs_flush_pending();
        
        free_tokens(tokens);
    }

        // Token *current = tokens;

        // while(current != NULL) {
        //     printf("%s: [%s]\n", TokenTypeNames[current->type], current->value);
        //     current = current->next;
        // }

      

        // printf("%s\n", line);
    

    free(line);

    return 0;
}