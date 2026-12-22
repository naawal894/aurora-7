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
  exit(0);
}
