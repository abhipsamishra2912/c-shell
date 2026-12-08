/*need 
username // done
hostname // done
currentpath // done
get cwd //done
replace home with ~
home is where u start
if cwd is not home ka child, show whole path // done
*/
// also did error handling in hostname and cwd

/*format: <username@hostname:currentpath>*/

#include "prompt.h"


#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>

// uid_t getuid(void) returns real user id of calling process
// 
int prompt_init(shellState* shell) {
    if (shell == NULL) return -1;

    if (getcwd(shell->home, sizeof(shell->home)) == NULL) {
        perror("cshell: getcwd");
        return -1;
    }

    uid_t uid = getuid(); 
    struct passwd *pw = getpwuid(uid);

    // printf("username: %s\n", pw->pw_name);
    if (pw == NULL) {
        fprintf(stderr, "cshell: unable to get user info\n");
        return -1;
    }
    
    if (strlen(pw->pw_name) >= sizeof(shell->username)) {
        fprintf(stderr, "cshell: username is too long\n");
        return -1;
    }

    strcpy(shell->username, pw->pw_name);

    if (gethostname(shell->hostname, sizeof(shell->hostname)) == -1) {
        perror("cshell: gethostname");
    }

    shell->hostname[sizeof(shell->hostname) - 1] = '\0';
    shell->has_previous_dir = 0;
    shell->previous_dir[0] = '\0';

    return 0;
}

int display_prompt(const shellState* shell) {
    if (shell == NULL) return -1;

    //printf("<%s@%s:%s>\n", pw->pw_name, hostname, home);

    char cwd[PATH_MAX];
    if (getcwd(cwd, sizeof(cwd)) == NULL) {
        perror("cshell: getcwd");
        return -1;
    }

    char display_path[PATH_MAX];
    size_t home_len = strlen(shell->home);

    if(strncmp(cwd, shell->home, home_len) == 0 && (cwd[home_len] == '\0' || cwd[home_len] == '/')) {
        // compare till home length and check cwd is home or inside home
        int written = snprintf(display_path, sizeof(display_path), "~%s", cwd + home_len); // read cwd after length of home

        if (written < 0 || (size_t)written >= sizeof(display_path)) {
            fprintf(stderr, "cshell: prompt path too long\n");
        }
    } 
    else {
        int written = snprintf(display_path, sizeof(display_path), "%s", cwd);

        if (written < 0 || (size_t)written >= sizeof(display_path)) {
            fprintf(stderr, "cshell: prompt path too long\n");
            return -1;
        }
    }

    if(printf("<%s@%s:%s> ", shell->username,shell->hostname, display_path) < 0) {
        return -1;
        //error
    }
    if (fflush(stdout) == EOF) return -1; // flush buffer, if not flushed then error

    return 0;
}