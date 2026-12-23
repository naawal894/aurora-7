#include "kernel/types.h"
#include "kernel/aurora.h"
#include "user/user.h"

static struct aurora_snapshot snapshot;

int
main(void)
{
  int found = 0;
  if (ship_register(0, 0) != -1 || ship_register(1, -1) != -1 ||
      ship_register(6, 0) != -1 || ship_register(1, 4) != -1) {
    printf("auroratest FAIL invalid arguments\n");
    exit(1);
  }
  if (ship_snapshot((void *)-1) != -1) {
    printf("auroratest FAIL invalid snapshot pointer\n");
    exit(1);
  }
  if (ship_register(AURORA_ROLE_SHIELDS, AURORA_PRIORITY_HIGH) != 0 ||
      ship_snapshot(&snapshot) != 0) {
    printf("auroratest FAIL valid syscall\n");
    exit(1);
  }
  for (int i = 0; i < snapshot.task_count; i++) {
    struct aurora_task_info *p = &snapshot.tasks[i];
    if (p->pid == getpid() && p->role == AURORA_ROLE_SHIELDS &&
        p->priority == AURORA_PRIORITY_HIGH && p->state == 4)
      found = 1;
  }
  if (!found) {
    printf("auroratest FAIL missing process snapshot\n");
    exit(1);
  }
  printf("auroratest PASS validation and process snapshot\n");

  // --- Phase 3: freeze / thaw tests ---
  if (freeze(-1) != -1 || freeze(0) != -1 || freeze(99999) != -1 ||
      thaw(-1) != -1 || thaw(99999) != -1) {
    printf("auroratest FAIL invalid freeze/thaw pid\n");
    exit(1);
  }
  if (freeze(getpid()) != -1 || freeze(1) != -1) {
    printf("auroratest FAIL protected freeze target\n");
    exit(1);
  }

  // Test sleeping process: block on a pipe read so state stays SLEEPING (2)
  // deterministically (pause() wakes every tick via wakeup(&ticks)).
  int fds[2];
  if (pipe(fds) < 0) {
    printf("auroratest FAIL pipe\n");
    exit(1);
  }
  int spid = fork();
  if (spid < 0) {
    printf("auroratest FAIL fork sleeping\n");
    exit(1);
  }
  if (spid == 0) {
    char c;
    close(fds[1]);
    ship_register(AURORA_ROLE_TELEMETRY, AURORA_PRIORITY_NORMAL);
    read(fds[0], &c, 1); // sleeps until parent closes or writes
    close(fds[0]);
    exit(0);
  }
  close(fds[0]);
  pause(3);
  if (thaw(spid) != -1) {
    printf("auroratest FAIL thaw when not frozen\n");
    close(fds[1]);
    kill(spid);
    wait(0);
    exit(1);
  }
  if (freeze(spid) != 0 || freeze(spid) != -1) {
    printf("auroratest FAIL freeze/double-freeze sleeping\n");
    close(fds[1]);
    kill(spid);
    wait(0);
    exit(1);
  }
  if (ship_snapshot(&snapshot) != 0) {
    printf("auroratest FAIL snapshot after freeze\n");
    close(fds[1]);
    kill(spid);
    wait(0);
    exit(1);
  }
  int s_ok = 0;
  for (int i = 0; i < snapshot.task_count; i++) {
    struct aurora_task_info *p = &snapshot.tasks[i];
    if (p->pid == spid && p->frozen == 1 && p->state == 2)
      s_ok = 1;
  }
  if (!s_ok) {
    printf("auroratest FAIL frozen sleeping state not preserved\n");
    close(fds[1]);
    kill(spid);
    wait(0);
    exit(1);
  }
  if (thaw(spid) != 0 || thaw(spid) != -1) {
    printf("auroratest FAIL thaw sleeping\n");
    close(fds[1]);
    kill(spid);
    wait(0);
    exit(1);
  }
  close(fds[1]);
  wait(0);

  // Test killing a frozen CPU-bound process: kill() must clear frozen and reap.
  int kpid = fork();
  if (kpid < 0) {
    printf("auroratest FAIL fork cpu child\n");
    exit(1);
  }
  if (kpid == 0) {
    ship_register(AURORA_ROLE_SHIELDS, AURORA_PRIORITY_NORMAL);
    volatile uint x = 1;
    for (;;)
      x = x * 1664525 + 1013904223;
  }
  pause(3);
  if (freeze(kpid) != 0) {
    printf("auroratest FAIL freeze cpu child\n");
    kill(kpid);
    wait(0);
    exit(1);
  }
  if (kill(kpid) != 0 || wait(0) != kpid) {
    printf("auroratest FAIL kill frozen child\n");
    exit(1);
  }
  printf("auroratest PASS freeze and thaw\n");
  exit(0);
}
