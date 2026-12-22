// A framebuffer process monitor. Every number and process state displayed is
// read through ship_snapshot(); the borders and spacecraft are decoration.
#include "kernel/types.h"
#include "kernel/aurora.h"
#include "kernel/ramfb.h"
#include "user/user.h"

static uint frame[FB_PIXELS];
static struct aurora_snapshot snap;

// 5x7 uppercase font, bits run from left to right in each row.
static const uchar font[36][7] = {
 {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
 {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
 {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
 {14,17,17,15,1,1,14},
 {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{14,17,16,16,16,17,14},
 {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
 {14,17,16,23,17,17,15},{17,17,17,31,17,17,17},{14,4,4,4,4,4,14},
 {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
 {17,27,21,21,17,17,17},{17,25,21,19,17,17,17},{14,17,17,17,17,17,14},
 {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
 {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
 {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31}
};

static void
rect(int x, int y, int w, int h, uint color)
{
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++)
      if (xx >= 0 && xx < FB_WIDTH && yy >= 0 && yy < FB_HEIGHT)
        frame[yy * FB_WIDTH + xx] = color;
}

static void
text(int x, int y, const char *s, uint color)
{
  for (; *s; s++, x += 6) {
    int index = *s >= '0' && *s <= '9' ? *s - '0' :
                *s >= 'A' && *s <= 'Z' ? *s - 'A' + 10 : -1;
    if (index < 0)
      continue;
    for (int yy = 0; yy < 7; yy++)
      for (int xx = 0; xx < 5; xx++)
        if (font[index][yy] & (1 << (4 - xx)))
          rect(x + xx, y + yy, 1, 1, color);
  }
}

static void
number(int x, int y, uint n, uint color)
{
  char buf[12];
  int i = 0;
  do { buf[i++] = '0' + n % 10; n /= 10; } while (n && i < 10);
  for (int j = i - 1; j >= 0; j--) {
    char s[2] = {buf[j], 0};
    text(x, y, s, color);
    x += 6;
  }
}

static char *
state(int s)
{
  static char *names[] = {"UNUSED", "USED", "SLEEP", "READY", "RUN", "ZOMBIE"};
  return s >= 0 && s < 6 ? names[s] : "UNKNOWN";
}

static void
draw(void)
{
  const uint bg = 0x071021, panel = 0x10263c, cyan = 0x48dfff;
  const uint white = 0xd7efff, dim = 0x80a8c0, green = 0x67efb0, red = 0xff526a;
  int emergency = 0;
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].role == AURORA_ROLE_REPAIR &&
        snap.tasks[i].state != 5)
      emergency = 1;
  rect(0, 0, FB_WIDTH, FB_HEIGHT, bg);
  rect(0, 0, 320, 21, panel);
  text(8, 7, "AURORA 7  XV6 PROCESS COCKPIT", cyan);
  text(8, 27, "TICKS", dim);
  number(47, 27, snap.ticks, white);
  text(120, 27, "TASKS", dim);
  number(157, 27, snap.task_count, white);
  text(215, 27, "CRITICAL", dim);
  number(273, 27, snap.critical_tasks, white);
  rect(5, 40, 310, 1, cyan);
  // The ship is decorative. The alert is derived from a live repair process.
  for (int y = 0; y < 58; y++) {
    int half = 2 + y / 3;
    rect(52 - half, 53 + y, half * 2, 1, y < 35 ? 0x245780 : 0x397eb0);
  }
  rect(47, 72, 11, 12, cyan);
  rect(26, 104, 52, 3, cyan);
  rect(8, 123, 88, 18, emergency ? 0x511e2b : 0x123b37);
  text(14, 128, emergency ? "REPAIR ACTIVE" : "NO EMERGENCY", emergency ? red : green);
  text(112, 46, "PID ROLE STATE PRI RUN WAIT", dim);
  int row = 0;
  for (int i = 0; i < snap.task_count && row < 11; i++) {
    struct aurora_task_info *p = &snap.tasks[i];
    if (p->role == AURORA_ROLE_NONE)
      continue;
    int y = 59 + row++ * 10;
    if ((row & 1) != 0)
      rect(109, y - 1, 206, 9, panel);
    number(112, y, p->pid, white);
    number(138, y, p->role, cyan);
    text(166, y, state(p->state), p->state == 4 ? green : white);
    number(211, y, p->priority, white);
    number(235, y, p->run_ticks, white);
    number(277, y, p->wait_ticks, white);
  }
  text(8, 162, "ROLE 1 NAV 2 LIFE 3 SHIELD 4 REPAIR 5 TELEMETRY", dim);
  text(8, 176, "SERIAL CONSOLE E ENTER EMERGENCY Q ENTER QUIT", cyan);
}

static void
render(void)
{
  for (;;) {
    if (ship_snapshot(&snap) < 0) {
      fprintf(2, "cockpit: snapshot failed\n");
      exit(1);
    }
    draw();
    if (fb_present(frame) < 0) {
      fprintf(2, "cockpit: framebuffer unavailable; use make qemu-gui\n");
      exit(1);
    }
    pause(5);
  }
}

static void
worker(int role, int priority, int duration)
{
  if (ship_register(role, priority) < 0)
    exit(1);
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

int
main(void)
{
  int children[5], count = 0;
  int roles[] = {AURORA_ROLE_NAVIGATION, AURORA_ROLE_LIFE_SUPPORT,
                 AURORA_ROLE_SHIELDS, AURORA_ROLE_TELEMETRY};
  int priorities[] = {1, 1, 1, 3};
  if (fb_present(frame) < 0) {
    fprintf(2, "cockpit: framebuffer unavailable; use make qemu-gui\n");
    exit(1);
  }
  int renderer = fork();
  if (renderer < 0) {
    fprintf(2, "cockpit: cannot start renderer\n");
    exit(1);
  }
  if (renderer == 0)
    render();
  for (int i = 0; i < 4; i++) {
    int pid = fork();
    if (pid == 0)
      worker(roles[i], priorities[i], 0);
    if (pid < 0) {
      fprintf(2, "cockpit: cannot start subsystem\n");
      break;
    }
    children[count++] = pid;
  }
  printf("AURORA: type e then Enter for emergency, q then Enter to quit\n");
  char line[16];
  while (gets(line, sizeof(line))) {
    if (line[0] == 'q')
      break;
    if (line[0] == 'e') {
      int pid = fork();
      if (pid == 0)
        worker(AURORA_ROLE_REPAIR, AURORA_PRIORITY_CRITICAL, 50);
      if (pid < 0)
        printf("AURORA: cannot start emergency task\n");
      else {
        printf("AURORA: repair process %d started\n", pid);
        // Reap completed emergency children before accepting another request.
        wait(0);
        printf("AURORA: repair task finished\n");
      }
    }
  }
  kill(renderer);
  for (int i = 0; i < count; i++)
    kill(children[i]);
  while (wait(0) >= 0)
    ;
  exit(0);
}
