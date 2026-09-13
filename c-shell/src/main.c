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
#include "dispatch.h"
#include "terminal.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stddef.h>
#include <stddef.h>
#include <unistd.h>
#include <sys/types.h>
#include <signal.h>
#include <errno.h>

shellState *g_shell_for_jobs = NULL;

static void reprompt_wrapper() {
    if (g_shell_for_jobs != NULL) {
        display_prompt(g_shell_for_jobs);
    }
}

#include <unistd.h> // For write() and STDOUT_FILENO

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

    terminal_init_shell();

    int consecutive_eof = 0;

    while (1) {
        jobs_flush_pending(); 

        if (display_prompt(&shell) == -1) {
            return -1;
        }

        ssize_t input = getline(&line, &capacity, stdin);

        if (input == -1) {
            if (feof(stdin)) {
                if (jobs_has_stopped() && consecutive_eof == 0) {
                    printf("\ncshell: there are stopped jobs\n");
                    consecutive_eof = 1;
                    clearerr(stdin); 
                    continue;
                }

                jobs_kill_all_sighup(); 
                printf("\n"); 
                break;
            }
            else if (errno == EINTR) {
                clearerr(stdin); 
                continue;        
            }
            else {
                perror("cshell: getline");
                break;
            }
        }
        consecutive_eof = 0;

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
            
        execute_sequence(&shell, tokens); // have everything given in input as linked list
        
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