#ifndef JOBS_H
#define JOBS_H

#include "token.h"

#include <sys/types.h>

/* Call once at shell startup, before the main loop. Installs the
   SIGCHLD handler used to reap background jobs. */
void jobs_init(void);

/* Entry point used by execute_command when it sees a top-level '&'.
   Splits tokens on '&' into background jobs, and if there's a
   trailing command with no '&' after it, runs that one in the
   foreground (blocking) via execute_command. */
int execute_group(Token *tokens);
void jobs_set_reprompt_callback(void (*callback)(void));
void jobs_set_foreground_busy(int busy);
void jobs_flush_pending(void);

void jobs_print_activities(void);

int jobs_has_stopped();
void jobs_kill_all_sighup();
void jobs_register_stopped(pid_t *pids, char** process_names, int num_pids, int out_tmp, int *out_fds, int out_count);

#endif