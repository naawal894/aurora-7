#ifndef _AURORA_H_
#define _AURORA_H_

// Aurora-7 process roles. A role is deliberately separate from priority:
// a navigation task can be urgent during a collision, while telemetry is
// normally background work.
#define AURORA_ROLE_NONE 0
#define AURORA_ROLE_NAVIGATION 1
#define AURORA_ROLE_LIFE_SUPPORT 2
#define AURORA_ROLE_SHIELDS 3
#define AURORA_ROLE_REPAIR 4
#define AURORA_ROLE_TELEMETRY 5

#define AURORA_PRIORITY_CRITICAL 0
#define AURORA_PRIORITY_HIGH 1
#define AURORA_PRIORITY_NORMAL 2
#define AURORA_PRIORITY_BACKGROUND 3
#define AURORA_PRIORITY_MAX AURORA_PRIORITY_BACKGROUND

// A waiting task is promoted after this many timer ticks. This is the aging
// rule that prevents a low-priority subsystem from starving forever.
#define AURORA_AGING_TICKS 80
#define AURORA_MAX_TASKS 16

struct aurora_task_info {
  int pid;
  int parent_pid;
  int state;
  int role;
  int priority;
  int base_priority;
  int frozen;
  uint run_ticks;
  uint wait_ticks;
  uint born_tick;
  char name[16];
};

struct aurora_snapshot {
  uint ticks;
  int task_count;
  int active_pid; // Most recently dispatched PID; may no longer be running.
  int critical_tasks;
  struct aurora_task_info tasks[AURORA_MAX_TASKS];
};

#endif
