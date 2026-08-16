/*need 
username // done
hostname // done
currentpath // done
get cwd //done
replace home with ~
home is where u start
if cwd is not home ka child, show whole path
*/
// also did error handling in hostname and cwd

/*format: <username@hostname:currentpath>*/

#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>

// uid_t getuid(void) returns real user id of calling process
// 
int main() {
    uid_t uid = getuid(); 
    struct passwd *pw = getpwuid(uid);

    // printf("username: %s\n", pw->pw_name);

    // limits has HOST_NAME_MAX
    char hostname[HOST_NAME_MAX + 1];

    if (gethostname(hostname, sizeof(hostname)) == 0) {
        // success 

    }
    else {
        printf("Error getting hostname\n");
    }

    // printf("<%s@%s>\n", pw->pw_name, hostname);

    char home[PATH_MAX];
    
    if (getcwd(home, sizeof(home)) != NULL) {
        // success
    }
    else {
        printf("Error getting home directory\n");
    }

    printf("<%s@%s:%s>\n", pw->pw_name, hostname, home);

    char cwd[1024];
    if (getcwd(cwd, sizeof(cwd)) != NULL) {
        // success
    }
    else {
        printf("Error getting current working directory\n");
    }

    char display[PATH_MAX];
    if(strncmp(cwd, home, strlen(home)) == 0 && (cwd[strlen(home)] == '\0' || cwd[strlen(home)] == '/')) {
        // compare till home length and check cwd is home or inside home
        snprintf(display, sizeof(display), "~%s", cwd + strlen(home)); // read cwd after length of home
    } 
    else {
        snprintf(display, sizeof(display), "%s", cwd);
        // just use cwd 
    }

    printf("<%s@%s:%s>\n", pw->pw_name, hostname, display);

    return 0;
}