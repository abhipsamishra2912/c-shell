/*need 
username // done
hostname // done
currentpath
get cwd
replace home with ~
home is where u start
if cwd is not home ka child, show whole path
*/

/*format: <username@hostname:currentpath>*/

#include <stdio.h>
#include <unistd.h>
#include <sys/types.h>
#include <pwd.h>
#include <limits.h>
#include <stdlib.h>

// uid_t getuid(void) returns real user id of calling process
// 
int main() {
    uid_t uid = getuid(); 
    struct passwd *pw = getpwuid(uid);

    printf("username: %s\n", pw->pw_name);

    // limits has HOST_NAME_MAX
    char hostname[_SC_HOST_NAME_MAX + 1];

    if (gethostname(hostname, sizeof(hostname)) == 0) {
        // success 

    }
    else {
        printf("Error getting hostname\n");
    }

    printf("<%s@%s>\n", pw->pw_name, hostname);

    return 0;
}