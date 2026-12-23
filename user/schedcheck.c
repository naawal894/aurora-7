#include "kernel/types.h"
#include "kernel/aurora.h"
#include "user/user.h"

// Real CPU-bound processes wait on a barrier so measurement starts only
// after each has registered its priority. Run with 1 and multiple QEMU CPUs.
#define WORKERS 5
static struct aurora_snapshot snap;
static int children[WORKERS];

static void
cleanup(int count)
{
  for (int i = 0; i < count; i++)
    kill(children[i]);
  for (int i = 0; i < count; i++)
    wait(0);
}

static int
run_case(int aging)
{
  int ready[2], start[2], count = 0;
  if (pipe(ready) < 0 || pipe(start) < 0)
    return -1;
  for (int i = 0; i < WORKERS; i++) {
    int pid = fork();
    if (pid < 0) {
      cleanup(count);
      return -1;
    }
    if (pid == 0) {
      char byte = 'x';
      close(ready[0]);
      close(start[1]);
      if (ship_register(AURORA_ROLE_TELEMETRY, aging && i == 0 ? 3 : 0) < 0 ||
          write(ready[1], &byte, 1) != 1 || read(start[0], &byte, 1) != 1)
        exit(1);
      volatile uint work = 1;
      for (;;)
        work = work * 1664525 + 1013904223;
    }
    children[count++] = pid;
  }
  close(ready[1]);
  close(start[0]);
  char byte;
  for (int i = 0; i < WORKERS; i++)
    if (read(ready[0], &byte, 1) != 1) {
      cleanup(count);
      return -1;
    }
  for (int i = 0; i < WORKERS; i++)
    write(start[1], "x", 1);
  close(start[1]);
  close(ready[0]);

  // Parent also has priority 0 so it can observe the test under contention.
  pause(aging ? 300 : 120);
  if (ship_snapshot(&snap) < 0) {
    cleanup(count);
    return -1;
  }
  uint min = ~0U, max = 0;
  int seen = 0, promoted = 0;
  for (int i = 0; i < snap.task_count; i++) {
    struct aurora_task_info *p = &snap.tasks[i];
    for (int j = 0; j < WORKERS; j++) {
      if (p->pid != children[j])
        continue;
      seen++;
      if (p->run_ticks < min)
        min = p->run_ticks;
      if (p->run_ticks > max)
        max = p->run_ticks;
      // Aging is temporary now, so priority is back to 3 after the turn.
      // Worker 0 is background; it only runs if aging promoted it.
      if (j == 0 && p->run_ticks > 0)
        promoted = 1;
      printf("SCHED worker=%d priority=%d run=%u wait=%u\n", j, p->priority,
             p->run_ticks, p->wait_ticks);
    }
  }
  cleanup(count);
  if (seen != WORKERS || min == 0 || (!aging && max > min * 4 + 4) ||
      (aging && !promoted))
    return -1;
  return 0;
}

int
main(void)
{
  if (ship_register(AURORA_ROLE_NAVIGATION, 0) < 0 || run_case(0) < 0) {
    printf("SCHEDCHECK FAIL equal priority\n");
    exit(1);
  }
  printf("SCHEDCHECK PASS equal priority\n");
  if (run_case(1) < 0) {
    printf("SCHEDCHECK FAIL aging\n");
    exit(1);
  }
  printf("SCHEDCHECK PASS aging\n");
  exit(0);
}
