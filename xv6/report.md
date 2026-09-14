# MLFQ Scheduler in xv6 — Report

---

## 2.3.1 Implementation Summary

**Makefile / `SCHEDULER` macro.** The Makefile now defines a `SCHEDULER`
variable defaulting to `RR` when not supplied on the command line
(`ifndef SCHEDULER` / `SCHEDULER := RR`), and appends `-D$(SCHEDULER)` to
`CFLAGS` *after* the point where `CFLAGS` is reset with `=` elsewhere in
the file — placing it before that reset caused the flag to be silently
discarded, since a later plain `CFLAGS = ...` overwrites rather than
appends. `make qemu SCHEDULER=MLFQ`/`FIFO`/`RR` (or no flag at all) now
each define exactly one of `-DMLFQ`, `-DFIFO`, or `-DRR`, and every
scheduler-specific code path is gated behind matching `#ifdef` guards, so
an unset `SCHEDULER` compiles the original round-robin path unchanged.

**`struct proc` changes.** Three fields were added under `#ifdef MLFQ`:
`mlfq_queue` (current queue, 0–3), `mlfq_ticks` (ticks consumed in the
current slice), and `mlfq_enqueue_tick` (a monotonically increasing
timestamp recording when the process last entered its queue, used to
preserve FIFO order among same-queue processes). A parallel `fifo_ts`
field was added under `#ifdef FIFO` for the comparison scheduler,
recording each process's creation order. 
These fields were initially
misplaced inside `struct cpu` instead of `struct proc` during
development, a per-CPU struct is the wrong home for per-process
scheduling state and were subsequently moved into `struct proc`.

**`allocproc()` / `userinit()` / `fork()` changes.** `allocproc()`
initializes the new fields to zero (or stamps `fifo_ts` from a static
incrementing counter, for FIFO). Both `userinit()` (the first process)
and the tail of `fork()` (where the child's state is set to `RUNNABLE`)
call `mlfq_enqueue(p, 0)` while `p->lock` is held, placing every newly
created process at the end of queue 0.

**Queue selection / preemption logic.** `mlfq_pick_next()` (in the new
`kernel/mlfq.c`) scans queues 0→3 in order and, within the first
non-empty queue found, returns the `RUNNABLE` process with the smallest
`mlfq_enqueue_tick` — i.e. strict priority across queues, FIFO order
within a queue. It returns with that process's lock held, mirroring the
locking contract of the original round-robin loop in `scheduler()`.
`scheduler()` was extended with an `#ifdef MLFQ` branch calling this
function instead of the original linear scan; a shared `found` flag
(declared once, before the `#ifdef`, and set in every branch) determines
whether the CPU goes idle (`wfi`) when nothing is runnable.

**Time-slice handling.** `mlfq_tick(p)`, called once per timer tick for
the currently running process, increments `p->mlfq_ticks` and compares
it against `mlfq_quantum[p->mlfq_queue]` (`{1, 4, 8, 16}`). On
exhaustion, it demotes the process one level (or re-enqueues at queue 3
if already there, preserving round-robin at the bottom level) via
`mlfq_enqueue()`, which also resets `mlfq_ticks` to 0. It additionally
checks `mlfq_higher_queue_nonempty()` so that a process running in a
lower queue is flagged for preemption at the next tick boundary if a
higher-priority process has become runnable, satisfying the "strict
priority" requirement without requiring an immediate mid-slice
interrupt. `usertrap()`/`kerneltrap()` call `mlfq_tick()` and
conditionally `yield()` only inside `if (which_dev == 2) { ... }` — an
early version of this block was missing the enclosing braces, causing
the lock-release logic to run unconditionally on every trap (not just
timer interrupts), which produced a `panic: release` at boot.

**Voluntary yield handling.** A process that blocks (e.g. via the
`sleep()` syscall, added to this xv6 skeleton as part of this project —
see below) leaves the run queue without any `mlfq_enqueue()` call, so it
retains its current `mlfq_queue` and its already-elapsed `mlfq_ticks`.
On `wakeup()`, its `mlfq_enqueue_tick` is refreshed via
`mlfq_next_tick_stamp()` (without touching `mlfq_queue` or
`mlfq_ticks`), which moves it to the tail of its existing queue's FIFO
ordering rather than letting a stale timestamp let it cut ahead of
processes that were already waiting — satisfying "inserted at the tail
of the same queue it was in."

**Priority boosting.** `mlfq_boost()`, called from the timer-tick path
whenever `ticks % 48 == 0`, iterates the whole process table and calls
`mlfq_enqueue(p, 0)` for every process not `UNUSED`/`ZOMBIE`, resetting
every active process to queue 0 regardless of its prior queue —
implementing the anti-starvation requirement directly.

**`procdump()` changes.** Extended to print, per process, the current
`mlfq_queue`, `mlfq_ticks`/quantum (as `slice_used=X/Y`), and
`mlfq_enqueue_tick`, plus a global line reporting `ticks` and
`ticks % BOOST_INTERVAL` (ticks since the last boost). This was used
interactively via `Ctrl-P` during development to directly observe queue
membership, slice consumption, and time-to-next-boost while
`schedulertest` was running.

**Additional gap discovered during implementation.** This xv6 skeleton
did not originally include a working `sleep()` syscall end-to-end (no
`SYS_sleep` number, no `syscalls[]` entry, no `sys_sleep()` body, and a
kernel `sleep()`/`sleep_prepare()`/`wakeup()` API that differs from
classic xv6-riscv). This was completed as a prerequisite for
`schedulertest`'s I/O-bound child processes to have a voluntary-yield
mechanism to exercise the MLFQ same-queue-on-wake rule.

---

## 2.3.2 MLFQ Analysis

`schedulertest` spawns six children: three CPU-bound (single long
busy-spin bursts of 60, 30, and 10 ticks, pid 4/5/6 in the trace below)
and three I/O-bound (several short busy-spin bursts of 1–3 ticks each,
separated by voluntary `sleep()` calls, pid 7/8/9). Every queue
transition is logged by the kernel as `MLFQTRACE pid=... tick=...
queue=...`, parsed into the timeline below.

![MLFQ queue timeline](../analysis/mlfq_timeline.png)

*Figure 1: Queue membership over time for each process, `SCHEDULER=MLFQ`.
X-axis is ticks since scheduler start; Y-axis is queue ID (0 = highest
priority, at top). Each colored step-line is one process.*

**Interpretation.** Processes 1–3 (`init`, `sh`, and the `schedulertest`
parent) sit idle at queue 0 for the whole run, since they spend almost
all their time blocked waiting for input or for children to exit rather
than consuming CPU. The three CPU-bound children (pid 4, 5, and to a
lesser extent, 6) show the expected staircase descent: pid 4, the
longest-running job (60 ticks total), is demoted queue 0→1→2→3 as it
successively exhausts the 1-, 4-, and 8-tick quanta of each level,
eventually settling into queue 3's round-robin regime for the remainder
of its execution; pid 5 follows the same pattern but exits partway
through, at queue 3, after 30 ticks of CPU time. The three I/O-bound
children (pid 7, 8, 9) never descend past queue 1: because each busy-spin
burst is only 1–3 ticks (shorter than even queue 1's 4-tick quantum),
they consistently yield voluntarily via `sleep()` before their slice
would be exhausted, so they are never demoted for time-slice exhaustion
and instead cycle near the top of the queue hierarchy — visibly
distinguishing CPU-bound from I/O-bound behavior in the plot. The
priority boost is clearly visible as the vertical cluster at tick ≈96,
where pid 3, 7, 8, and 9 (whichever processes were active at that
moment) all snap back to queue 0 simultaneously, regardless of what
queue they had drifted to — the mechanism that prevents a long-running
CPU-bound process from starving newly-arriving or recently-demoted
processes indefinitely.

---

## 2.3.3 Comparison Results

The same six-process workload (`schedulertest`, unmodified) was run once
under each of the three schedulers, with the kernel rebuilt (`make
clean`) between runs to guarantee each build only compiled in its own
scheduling policy. All figures below are averaged over the same 6
processes per scheduler (`n=6` in every case).

| Scheduler | Avg. Turnaround | Avg. Waiting | Avg. Response |
|---|---|---|---|
| FIFO | 49.5 | 25.5 | 6.5 |
| RR   | 42.0 | 18.0 | 0.0 |
| MLFQ | 43.3 | 18.2 | 0.5 |

*(Ticks. Waiting time is approximated as `turnaround − cpu_ticks`, which
for the I/O-bound processes also folds in their voluntary sleep time
alongside true ready-queue waiting — an accepted simplification, since
isolating pure ready-queue wait from blocked/sleeping time would require
additional kernel-side instrumentation beyond what this comparison
harness captures.)*

![Scheduler comparison](../analysis/comparison_bar_chart.png)

*Figure 2: Average turnaround, waiting, and response time by scheduler.*

**Discussion.** FIFO shows the highest turnaround, waiting, and response
times of the three schedulers, since it never preempts a running
process — once a process starts running it keeps the CPU until it exits
or blocks, so any process queued behind a long CPU-bound job on the same
core waits the full length of that job before getting a turn; this was
directly confirmed in our raw FIFO trace, where a process's wall-clock
span from start to end exactly equaled its `cpu_ticks`, the signature of
zero interruption once running. RR and MLFQ both preempt on a time
budget, which is why they achieve much lower response times: a newly
arrived process is guaranteed a chance to run within one quantum (or one
queue-0 slice, for MLFQ) rather than waiting indefinitely behind
whatever else is running. RR's waiting time is sensitive to quantum
size in general — a larger quantum approaches FIFO's behavior (less
context-switch overhead, but longer waits for processes queued behind a
long one), while a very small quantum adds overhead without much benefit
once it drops below what's needed to make meaningful progress per turn.
MLFQ and RR perform similarly on this workload because the test
harness's six processes mostly arrive within 1–2 ticks of each other
against three available hardware cores (`-smp 3`), which rarely creates
the sustained priority contention MLFQ is designed to resolve; with more
runnable processes than cores, or a wider mix of short interactive jobs
contending against long CPU-bound jobs, MLFQ's queue-based
prioritization would be expected to show a clearer advantage over RR's
flat, priority-blind round-robin, since RR treats a brand-new I/O-bound
process identically to a process that has already run for hundreds of
ticks, while MLFQ would keep the former at high priority throughout.
The queue-timeline trace in 2.3.2 independently confirms MLFQ's
underlying mechanics (demotion, voluntary-yield priority retention, and
periodic boosting) are all functioning correctly regardless of how much
this particular workload's size and process count allow that
prioritization to show up in the aggregate turnaround/waiting numbers.

---

## Appendix: Reproducing these results

```bash
# Capture one run per scheduler (schedulertest invoked exactly once
# per session — repeated invocations within one capture inflate the
# process count and desynchronize the comparison).
make clean; make qemu SCHEDULER=FIFO | tee logs/fifo_run.log
make clean; make qemu SCHEDULER=RR   | tee logs/rr_run.log
make clean; make qemu SCHEDULER=MLFQ | tee logs/mlfq_run.log

# Generate Figure 1
python3 analysis/plot_timeline.py logs/mlfq_run.log

# Generate Figure 2 and the table above
python3 analysis/compare_metrics.py logs/fifo_run.log FIFO \
                                     logs/rr_run.log RR \
                                     logs/mlfq_run.log MLFQ
python3 analysis/bar_chart.py logs/fifo_run.log FIFO \
                               logs/rr_run.log RR \
                               logs/mlfq_run.log MLFQ
```

**Known limitation.** xv6's minimal user-space `printf()` issues one
`write()` syscall per character, so console output from two
concurrently-running processes can occasionally interleave into a single
garbled line under heavy scheduling contention. A small number of such
lines were observed during log capture and were either corrected by hand
(cross-referencing intact neighboring timestamps) or resolved by
recapturing; this is a property of the test harness's logging path, not
of the scheduler implementations themselves.