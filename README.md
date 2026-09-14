# C-Shell (cshell)

A lightweight, fully functional, and POSIX-compliant custom shell written in C. This project implements core shell mechanics, including lexical analysis, parsing, advanced process/job control, I/O redirection, pipelining, and custom system-level built-in commands.

---

## 1. How to Run the Code

The project uses a standard `Makefile` for compilation.

### Execution Steps
1.  **Compile the source code:**
    ```bash
    make
    ```
2.  **Run the shell:**
    ```bash
    ./shell.out
    ```
3.  **Clean binaries and object files:**
    ```bash
    make clean
    ```

---

## 2. Folder Structure

The project has a strict, modular C architecture.

```text
c-shell/
├── Makefile                # Build configuration and flags
├── shell.out               # Compiled executable
├── include/                # Header files (Definitions & Prototypes)
│   ├── jobs.h              # Job and process state definitions
│   ├── execute.h           # Execution and pipeline logic definitions
│   ├── dispatch.h          # Built-in command dispatcher
│   ├── lexer.h / parser.h  # String tokenization and AST parsing
│   └── ...                 # Other built-in headers (hop, reveal, etc.)
└── src/                    # Source files (Implementations)
    ├── main.c              # Core REPL loop and signal interception
    ├── jobs.c              # Job control, SIGCHLD handling, and reaping
    ├── execute.c           # Forking, pipelining, and fd redirection
    ├── lexer.c / parser.c  # Input processing
    ├── hop.c / frecency.c  # Directory traversal and ranking algorithms
    ├── reveal.c            # Directory listing and traversal
    ├── snoop.c / spy.c     # /proc integration and syscall tracing
    └── ...                 # Other built-in implementations
```

## 3. Design Choices & Architecture

### Job Control & Async-Signal-Safety
*   **Synchronous Reaping:** To prevent glibc memory corruption (deadlocks in `malloc`/`free` during async interrupts), `SIGCHLD` handlers do absolutely no heavy lifting. They strictly set a `volatile sig_atomic_t` flag.
*   **`EINTR` Interruption:** The `SA_RESTART` flag is intentionally disabled for `SIGCHLD`. This guarantees that blocking calls like `getline()` immediately exit with `EINTR` when a background process dies, allowing the `main` loop to immediately flush pending exit messages and reprint the prompt synchronously.
*   **Foreground Protection:** Blocking calls meant for foreground processes (e.g., `waitpid()`) manually catch `EINTR` and loop back to waiting, ensuring a dying background job never accidentally drops a running foreground job.
*   **Terminal Handoff:** Foreground processes are assigned their own process groups (`setpgid`) and given exclusive access to the terminal (`tcsetpgrp`). The shell ignores `SIGTTOU` to safely reclaim the terminal once the child exits or stops.

### Dual Command Tracking
The job struct independently tracks two string types for every process:
1.  **Bare Names:** Used for concise background exit messages (e.g., `sleep with pid 123 exited normally`).
2.  **Full Commands:** Preserved via `join_argv` for accurate `activities` and `fg`/`bg` resume outputs.

### Smart Directory Ranking (Frecency)
The `hop` command (a smarter `cd`) implements a "frecency" (frequency + recency) algorithm. To prevent massive Unix timestamps from completely overpowering the visit frequency, the timestamp is scaled/offset, and frequency is multiplied by a heavy deterministic weight. State is strictly heap-allocated to prevent stack overflows during deep directory traversals.

---

## 4. Features & Built-ins

*   **Pipelining & Redirection:** Supports arbitrary pipeline chains (`cmd1 | cmd2 | cmd3`) and complex I/O redirection (`<`, `>`, `>>`), including sequentially overriding output files (`> f1 > f2`).
*   **Background Processing:** Append `&` to run jobs asynchronously.
*   `hop`: Changes directories. Supports absolute/relative paths, `~` (home), `-` (previous), and fallbacks to the frecency database if a raw path match fails.
*   `reveal`: Lists directory contents. Supports `-a` (hidden files) and `-t` (recursive tree view).
*   `activities`: Displays a list of all active/stopped processes spawned by the shell.
*   `ping`: Sends signals (via `kill()`) to specific processes/jobs.
*   `snoop`: Traces system calls of a target PID using `ptrace`.
*   `spy`: Retrieves deep process information directly from the `/proc` filesystem.

---

## 5. Assumptions, Constraints & Limits

*   **Path Buffers:** All directory and file path manipulations are strictly constrained to the system's `PATH_MAX` (typically 4096 bytes) to prevent buffer overflows.
*   **Pipeline Length:** The number of commands chained together via pipes is dynamically allocated; it is limited only by the operating system's maximum allowed open file descriptors.
*   **Background Message Queue:** A maximum of `64` asynchronous exit messages can be safely queued concurrently before they are flushed to standard output.
*   **Frecency Capacity:** The tracking database for `hop` is constrained to `1024` unique directory entries per user.
*   **Syscall Tracing (`snoop`):** Operates under the assumption of an `x86_64` Linux kernel architecture. It maps standard Linux syscall IDs to human-readable strings via a predefined internal lookup table; unrecognized syscalls default to `syscall_[ID]`.
*   **Built-in Backgrounding:** Standard POSIX shell rules apply; built-in commands run in the parent process context. Appending `&` to a standalone shell built-in (e.g., `reveal &`) executes it synchronously.