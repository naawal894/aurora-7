// Aurora-7 subsystem task: `task ROLE PRIORITY [TICKS]`
// A real program on disk, so every spawn is fork() + exec() and shows up in
// the cockpit as a new process named "task". TICKS 0 (default) = run forever.
#include "kernel/types.h"
#include "kernel/aurora.h"
#include "user/user.h"

int
main(int argc, char *argv[])
{
  if (argc < 3) {
    fprintf(2, "usage: task role(1-5) priority(0-3) [ticks]\n");
    exit(1);
  }
  int duration = argc > 3 ? atoi(argv[3]) : 0;
  if (ship_register(atoi(argv[1]), atoi(argv[2])) < 0) {
    fprintf(2, "task: bad role or priority\n");
    exit(1);
  }

  // Burn some CPU, then nap, so RUN / READY / SLEEP all show up live.
  int start = uptime();
  volatile uint work = 1;
  while (duration == 0 || uptime() - start < duration) {
    for (int i = 0; i < 100000; i++)
      work = work * 1664525 + 1013904223;
    if (duration == 0)
      pause(3);
  }
  exit(0);
}
