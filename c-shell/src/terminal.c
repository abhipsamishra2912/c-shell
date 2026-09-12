#include "terminal.h"

#include <signal.h>
#include <unistd.h>

static void prompt_signal_handler(int sig) {
    (void)sig;
    write(STDOUT_FILENO, "\n", 1); // when ctrl c or z
}

void terminal_init_shell() {
    signal(SIGINT, prompt_signal_handler); // ctrl c
    signal(SIGTSTP, prompt_signal_handler); // ctrl z
    signal(SIGTTOU, SIG_IGN);  // when background job wants to write to terminal
}

void terminal_give_to_job(pid_t pgid) {
    tcsetpgrp(STDIN_FILENO, pgid); // gives pgid access to terminal through stdin
}

void terminal_claim_for_shell() {
    tcsetpgrp(STDIN_FILENO, getpgrp()); // give access to calling process
}