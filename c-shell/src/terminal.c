#include "terminal.h"

#include <signal.h>
#include <unistd.h>

static void dummy_handler(int sig) {
    (void)sig;
}

void terminal_init_shell() {
    signal(SIGINT, dummy_handler); // ctrl c
    signal(SIGTSTP, dummy_handler); // ctrl z
    signal(SIGTTOU, SIG_IGN);  // when background job wants to write to terminal
}

void terminal_give_to_job(pid_t pgid) {
    tcsetpgrp(STDIN_FILENO, pgid); // gives pgid access to terminal through stdin
}

void terminal_claim_for_shell() {
    tcsetpgrp(STDIN_FILENO, getpgrp()); // give access to calling process
}