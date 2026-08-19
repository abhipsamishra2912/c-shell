#include "prompt.h"

int main() {
    shellState shell;

    if(prompt_init(&shell) == -1) {
        return -1;
    }
    if (display_prompt(&shell) == -1) {
        return -1;
    }

    return 0;
}