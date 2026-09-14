#include "kernel/types.h"
#include "kernel/stat.h"
#include "user/user.h"

static int burn(int nticks) {
  int start = uptime();
  while(uptime() - start < nticks){
    for(volatile int i = 0; i < 5000; i++);
  }
  return uptime() - start;
}

static void itoa(int val, char *buf, int *pos) {
  char tmp[12];
  int i = 0, neg = 0;
  if(val < 0){ neg = 1; val = -val; }
  if(val == 0) tmp[i++] = '0';
  while(val > 0){ tmp[i++] = '0' + (val % 10); val /= 10; }
  if(neg) tmp[i++] = '-';
  while(i > 0) buf[(*pos)++] = tmp[--i];
}

static void log_sched(const char *event, int pid, int tick, int cpu_ticks, int has_cpu) {
  char buf[128];
  int pos = 0;
  const char *prefix = "SCHED pid=";
  for(const char *c = prefix; *c; c++) buf[pos++] = *c;
  itoa(pid, buf, &pos);
  const char *ev = " event=";
  for(const char *c = ev; *c; c++) buf[pos++] = *c;
  for(const char *c = event; *c; c++) buf[pos++] = *c;
  const char *tk = " tick=";
  for(const char *c = tk; *c; c++) buf[pos++] = *c;
  itoa(tick, buf, &pos);
  if(has_cpu){
    const char *ct = " cpu_ticks=";
    for(const char *c = ct; *c; c++) buf[pos++] = *c;
    itoa(cpu_ticks, buf, &pos);
  }
  buf[pos++] = '\n';
  write(1, buf, pos);
}

static void cpu_bound_child(int burst_ticks) {
  int start = uptime();
  log_sched("start", getpid(), start, 0, 0);

  int used = burn(burst_ticks);

  log_sched("end", getpid(), uptime(), used, 1);
  exit(0);
}

static void io_bound_child(int burst_ticks, int sleep_ticks, int rounds) {
  int start = uptime();
  log_sched("start", getpid(), start, 0, 0);

  int total_cpu = 0;
  for(int r = 0; r < rounds; r++){
    total_cpu += burn(burst_ticks);
    if(r < rounds - 1) sleep(sleep_ticks);
  }

  log_sched("end", getpid(), uptime(), total_cpu, 1);
  exit(0);
}

int main(int argc, char *argv[]) {
  struct {
    int io;           // 0 = cpu-bound 1 = io-bound
    int burst;
    int sleept;
    int rounds;
  } jobs[] = {
    {0, 60, 0, 0},   // long CPU hogsink to queue 3
    {0, 30, 0, 0},   // medium CPU hog
    {0, 10, 0, 0},   // short CPU job, may finish before demotion
    {1, 2, 5, 8},    // I/O-bound: short bursts, frequent sleeps stays near queue 0
    {1, 3, 8, 6},    // I/O-bound different rhythm
    {1, 1, 3, 10},   // very bursty IO bound
  };
  
  int n = sizeof(jobs) / sizeof(jobs[0]);

  for(int i = 0; i < n; i++){
    int arrival = uptime();
    int pid = fork();
    if(pid < 0){
      printf("fork failed\n");
      exit(1);
    }
    if(pid == 0){
      // child
      if(jobs[i].io)
        io_bound_child(jobs[i].burst, jobs[i].sleept, jobs[i].rounds);
      else
        cpu_bound_child(jobs[i].burst);
      // unreachable
    }
    // parent
    log_sched("arrival", pid, arrival, 0, 0);
  }

  for(int i = 0; i < n; i++){
    int status;
    int pid = wait(&status);
    log_sched("complete", pid, uptime(), 0, 0);
  }

  exit(0);
}