#include "types.h"
#include "param.h"
#include "spinlock.h"
#include "riscv.h"
#include "proc.h"
#include "defs.h"
#include "memlayout.h"

#ifdef MLFQ

const int mlfq_quantum[NQUEUE] = {1, 4, 8, 16};

static uint64 mlfq_clock = 0;
extern uint ticks;

extern struct proc proc[NPROC];

void mlfq_enqueue(struct proc *p, int queue) {
    p->mlfq_queue = queue;
    p->mlfq_ticks = 0;
    p->mlfq_enqueue_tick = mlfq_clock++;

    printk("MLFQTRACE pid=%d tick=%d queue=%d\n", p->pid, ticks, queue);
}

uint64 mlfq_next_tick_stamp(void) { 
    return mlfq_clock++; 
}

int mlfq_higher_queue_nonempty(int below_queue) {
  for(struct proc *p = proc; p < &proc[NPROC]; p++){
    if(p->state == RUNNABLE && p->mlfq_queue < below_queue)
      return 1;
  }
  return 0;
}

struct proc* mlfq_pick_next() {
    struct proc *best = 0;

    for (int q = 0; q < NQUEUE; q++) {
        for (struct proc* p = proc; p < &proc[NPROC]; p++) {
            acquire(&p->lock);
            if (p->state != RUNNABLE || p->mlfq_queue != q) {
                release(&p->lock);
                continue;
            }
            if(best == 0 || p->mlfq_enqueue_tick < best->mlfq_enqueue_tick) {
                if (best) release(&best->lock);
                best = p;
            }
            else {
                release(&p->lock);
            }
        }
        if (best) break;
    }
    return best;
}

int mlfq_tick(struct proc* p) {
    p->mlfq_ticks++;

    if (p->mlfq_ticks >= mlfq_quantum[p->mlfq_queue]) {
        int next_q = (p->mlfq_queue < NQUEUE - 1) ? p->mlfq_queue + 1 : NQUEUE - 1;
        mlfq_enqueue(p, next_q);
        return 1;
    }

    if (mlfq_higher_queue_nonempty(p->mlfq_queue)) return 1;

    return 0;
}

void mlfq_boost() {
  for(struct proc *p = proc; p < &proc[NPROC]; p++){
    acquire(&p->lock);
    if(p->state != UNUSED && p->state != ZOMBIE){
      mlfq_enqueue(p, 0);
    }
    release(&p->lock);
  }
}

#endif