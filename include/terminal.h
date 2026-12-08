#ifndef TERMINAL_H
#define TERMINAL_H

#include <sys/types.h>

void terminal_init_shell();
void terminal_give_to_job(pid_t pgid);
void terminal_claim_for_shell();

#endif