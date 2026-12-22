#include "kernel/types.h"
#include "kernel/aurora.h"
#include "user/user.h"

static char *
role_name(int role)
{
  static char *names[] = {"SYSTEM", "NAV", "LIFE", "SHIELDS", "REPAIR",
                          "TELEMETRY"};
  if (role < 0 || role > AURORA_ROLE_TELEMETRY)
    return "UNKNOWN";
  return names[role];
}

static char *
state_name(int state)
{
  static char *names[] = {"UNUSED", "USED", "SLEEP", "READY", "RUNNING",
                          "ZOMBIE"};
  if (state < 0 || state > 5)
    return "?";
  return names[state];
}

static void
subsystem(int role, int priority, int work)
{
  volatile uint checksum = 0;

  if (ship_register(role, priority) < 0) {
    printf("shipdemo: subsystem registration failed\n");
    exit(1);
  }

  // Alternate CPU work and sleep. This makes RUNNING, RUNNABLE, and SLEEPING
  // states visible in a single short demonstration.
  for (int cycle = 0; cycle < 7; cycle++) {
    for (int i = 0; i < work; i++)
      checksum = checksum * 17 + i + role;
    pause(4 + role);
  }
  if (checksum == 0xffffffff)
    printf("impossible checksum\n");
  exit(0);
}

static void
draw_console(struct aurora_snapshot *snapshot)
{
  printf("\033[2J\033[H");
  printf("+==========================================================+\n");
  printf("|             AURORA-7 SPACECRAFT KERNEL                  |\n");
  printf("|     Priority Scheduler + Live Process Telemetry         |\n");
  printf("+==========================================================+\n");
  printf(" tick=%u  last-dispatched-pid=%d  critical-tasks=%d\n\n", snapshot->ticks,
         snapshot->active_pid, snapshot->critical_tasks);
  printf(" PID  ROLE       STATE    PRI  RUN   WAIT  PROCESS\n");
  printf(" --------------------------------------------------\n");
  for (int i = 0; i < snapshot->task_count; i++) {
    struct aurora_task_info *task = &snapshot->tasks[i];
    if (task->role == AURORA_ROLE_NONE)
      continue;
    printf(" %d    %s", task->pid, role_name(task->role));
    if (task->role < AURORA_ROLE_REPAIR)
      printf("       ");
    else
      printf("  ");
    printf("%s", state_name(task->state));
    if (task->state == 2) // SLEEPING in kernel/proc.h
      printf("    ");
    else
      printf("    ");
    printf("%d    %u    %u    %s\n", task->priority, task->run_ticks,
           task->wait_ticks, task->name);
  }
  printf("\n policy: critical first | round-robin ties | aging every 80 ticks\n");
  printf(" press Ctrl-P for xv6's raw process dump; dashboard refreshes shortly\n");
}

int
main(void)
{
  int roles[] = {AURORA_ROLE_NAVIGATION, AURORA_ROLE_LIFE_SUPPORT,
                 AURORA_ROLE_SHIELDS, AURORA_ROLE_REPAIR,
                 AURORA_ROLE_TELEMETRY};
  int priorities[] = {AURORA_PRIORITY_HIGH, AURORA_PRIORITY_CRITICAL,
                      AURORA_PRIORITY_CRITICAL, AURORA_PRIORITY_HIGH,
                      AURORA_PRIORITY_BACKGROUND};
  int work[] = {250000, 480000, 520000, 320000, 180000};
  struct aurora_snapshot snapshot;

  printf("AURORA-7 launching subsystem simulation...\n");
  for (int i = 0; i < 5; i++) {
    int pid = fork();
    if (pid < 0) {
      printf("shipdemo: fork failed\n");
      exit(1);
    }
    if (pid == 0)
      subsystem(roles[i], priorities[i], work[i]);
  }

  // The command process is also visible in the telemetry stream.
  ship_register(AURORA_ROLE_NAVIGATION, AURORA_PRIORITY_NORMAL);
  for (int frame = 0; frame < 24; frame++) {
    if (ship_snapshot(&snapshot) == 0)
      draw_console(&snapshot);
    pause(8);
  }

  while (wait(0) >= 0)
    ;
  printf("AURORA-7: mission complete. All subsystem processes reaped.\n");
  exit(0);
}
