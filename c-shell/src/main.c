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

static void dummy_handler(int sig) {
    (void)sig; // interrupt blocking system calls  for e2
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

    signal(SIGINT, dummy_handler);
    signal(SIGTSTP, dummy_handler);
    signal(SIGTTOU, SIG_IGN); // ignore necessary to use tcsetpgrp

    terminal_init_shell();

    while (1) {
        if (display_prompt(&shell) == -1) {
            return -1;
        }

        ssize_t input = getline(&line, &capacity, stdin);

        if (input == -1) {
            if (errno == EINTR) {
                printf("\n");
                clearerr(stdin); 
                continue;        
            }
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