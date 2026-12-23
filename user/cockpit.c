// Aurora-7 framebuffer process monitor and interactive cockpit.
// Every metric and process state is read directly from the kernel via
// ship_snapshot(); borders, stars, and spacecraft geometry are decorative.
//
// Two processes cooperate:
//   parent   - reads keys (serial terminal OR QEMU window) and runs syscalls
//   renderer - redraws the screen every 5 ticks from ship_snapshot()
// They share the selected PID and the last status message through the tiny
// file ckp.sel, written only when a key is pressed (never while idle).
#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "kernel/aurora.h"
#include "kernel/ramfb.h"
#include "user/user.h"

#define UI_FILE "ckp.sel"
#define MAX_KIDS 10 // keeps total processes under AURORA_MAX_TASKS (16)
#define NEW_TICKS 100 // a process younger than this gets a NEW badge

// Colors
#define BG     0x060d1b
#define PANEL  0x0f2238
#define HI     0x1b3f63
#define CYAN   0x48dfff
#define WHITE  0xdff2ff
#define DIM    0x739ab4
#define BLUE   0x5a7fd0
#define GREEN  0x5df2a8
#define RED    0xff4f6a
#define AMBER  0xffc845

// What the parent tells the renderer.
struct ui {
  int sel;      // selected PID
  uint color;   // message color
  char msg[44]; // last action, e.g. "LAUNCHED NAV TASK PID 9"
};

static uint frame[FB_PIXELS];
static struct aurora_snapshot snap;
static struct ui ui;

// 5x7 font: 0-9, A-Z, then / > - : . +  (lowercase is drawn as uppercase).
static const uchar font[42][7] = {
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
 {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
 {1,2,2,4,8,8,16},{16,8,4,2,4,8,16},{0,0,0,31,0,0,0},
 {0,4,0,0,0,4,0},{0,0,0,0,0,12,12},{0,4,4,31,4,4,0}
};

static void
rect(int x, int y, int w, int h, uint color)
{
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++)
      if (xx >= 0 && xx < FB_WIDTH && yy >= 0 && yy < FB_HEIGHT)
        frame[yy * FB_WIDTH + xx] = color;
}

// Draw at most max characters (max <= 0 means no limit).
static void
textn(int x, int y, const char *s, int max, uint color)
{
  static const char extra[] = "/>-:.+";
  for (int n = 0; *s && (max <= 0 || n < max); s++, n++, x += 6) {
    char c = *s >= 'a' && *s <= 'z' ? *s - 'a' + 'A' : *s;
    int index = c >= '0' && c <= '9' ? c - '0' :
                c >= 'A' && c <= 'Z' ? c - 'A' + 10 : -1;
    for (int i = 0; index < 0 && extra[i]; i++)
      if (extra[i] == c)
        index = 36 + i;
    if (index < 0)
      continue; // space or unknown: just advance
    for (int yy = 0; yy < 7; yy++)
      for (int xx = 0; xx < 5; xx++)
        if (font[index][yy] & (1 << (4 - xx)))
          rect(x + xx, y + yy, 1, 1, color);
  }
}

static void
text(int x, int y, const char *s, uint color)
{
  textn(x, y, s, 0, color);
}

// Write n as decimal into buf; returns the number of digits.
static int
utoa(uint n, char *buf)
{
  char tmp[12];
  int i = 0, j = 0;
  do { tmp[i++] = '0' + n % 10; n /= 10; } while (n);
  while (i > 0)
    buf[j++] = tmp[--i];
  buf[j] = 0;
  return j;
}

static void
number(int x, int y, uint n, uint color)
{
  char buf[12];
  utoa(n, buf);
  text(x, y, buf, color);
}

static char *
role_name(int r)
{
  static char *names[] = {"SYS", "NAV", "LIFE", "SHLD", "REPR", "TELE"};
  return r >= 0 && r <= AURORA_ROLE_TELEMETRY ? names[r] : "UNK";
}

static char *
state_name(struct aurora_task_info *p)
{
  static char *names[] = {"UNUSED", "USED", "SLEEP", "READY", "RUN", "ZOMBIE"};
  if (p->frozen)
    return "FROZEN";
  return p->state >= 0 && p->state < 6 ? names[p->state] : "?";
}

static uint
state_color(struct aurora_task_info *p)
{
  if (p->frozen) return AMBER;
  if (p->state == 4) return GREEN; // RUNNING
  if (p->state == 5) return RED;   // ZOMBIE
  if (p->state == 2) return BLUE;  // SLEEPING
  return WHITE;                    // RUNNABLE
}

static struct aurora_task_info *
find_task(int pid)
{
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].pid == pid)
      return &snap.tasks[i];
  return 0;
}

// ---------------------------------------------------------------- renderer

static void
load_ui(void)
{
  struct ui tmp;
  int fd = open(UI_FILE, O_RDONLY);
  if (fd < 0)
    return;
  if (read(fd, &tmp, sizeof(tmp)) == sizeof(tmp))
    ui = tmp; // keep the old value if we raced with a write
  close(fd);
}

// Left panel: everything about the selected process.
static void
draw_details(void)
{
  struct aurora_task_info *p = find_task(ui.sel);
  rect(4, 108, 84, 60, PANEL);
  if (p == 0) {
    text(8, 112, "NO SELECTION", DIM);
    return;
  }
  textn(8, 111, p->name, 13, CYAN);
  text(8, 120, "PID", DIM);
  number(28, 120, p->pid, WHITE);
  text(50, 120, "PAR", DIM);
  number(70, 120, p->parent_pid, WHITE);
  text(8, 129, "ROLE", DIM);
  text(38, 129, role_name(p->role), CYAN);
  text(8, 138, "ST", DIM);
  text(26, 138, state_name(p), state_color(p));
  text(8, 147, "PRI", DIM);
  number(32, 147, p->priority, p->priority < p->base_priority ? AMBER : WHITE);
  text(38, 147, "/", DIM);
  number(44, 147, p->base_priority, DIM);
  text(8, 156, "CPU", DIM);
  number(32, 156, p->run_ticks, WHITE);
}

static void
draw(void)
{
  int emergency = 0, frozen_cnt = 0;
  uint max_run = 1;

  for (int i = 0; i < snap.task_count; i++) {
    struct aurora_task_info *p = &snap.tasks[i];
    if (p->role == AURORA_ROLE_REPAIR && p->state != 5)
      emergency = 1;
    if (p->frozen)
      frozen_cnt++;
    if (p->run_ticks > max_run)
      max_run = p->run_ticks;
  }

  rect(0, 0, FB_WIDTH, FB_HEIGHT, BG);

  // Header bar
  rect(0, 0, FB_WIDTH, 19, PANEL);
  text(8, 6, "AURORA-7 MISSION CONTROL", CYAN);
  text(194, 6, "TICK", DIM);
  number(222, 6, snap.ticks, WHITE);
  text(266, 6, "FRZ", DIM);
  number(288, 6, frozen_cnt, frozen_cnt ? AMBER : DIM);
  rect(0, 19, FB_WIDTH, 1, CYAN);

  // Ship status (driven by a live REPAIR process)
  rect(4, 23, 84, 13, emergency ? 0x521828 : 0x103830);
  text(9, 26, emergency ? "REPAIR ON" : "NOMINAL", emergency ? RED : GREEN);

  // Decorative spacecraft with stars and an animated thruster.
  static const uchar stars[][2] = {
    {10,44},{22,58},{74,42},{82,60},{14,86},{78,84},{30,100},{68,98},{12,70}
  };
  for (int i = 0; i < 9; i++)
    rect(stars[i][0], stars[i][1], 1, 1, (i + snap.ticks) % 3 == 0 ? WHITE : DIM);
  for (int y = 0; y < 48; y++) {
    int half = 2 + y / 3;
    rect(46 - half, 40 + y, half * 2, 1, y < 28 ? 0x20507a : 0x347aa8);
  }
  rect(41, 55, 10, 10, CYAN);
  rect(22, 84, 48, 3, CYAN);
  int flame = 4 + (snap.ticks & 3);
  rect(42, 88, 8, flame, emergency ? RED : AMBER);
  rect(44, 88, 4, flame - 2, WHITE);

  draw_details();

  // Process table: every process in the kernel, not only registered ones.
  text(94, 24, "PID", DIM);
  text(116, 24, "NAME", DIM);
  text(162, 24, "ROLE", DIM);
  text(190, 24, "STATE", DIM);
  text(230, 24, "P/B", DIM);
  text(252, 24, "CPU", DIM);
  rect(92, 33, 224, 1, DIM);

  for (int i = 0; i < snap.task_count && i < 13; i++) {
    struct aurora_task_info *p = &snap.tasks[i];
    int y = 36 + i * 9;
    int sel = p->pid == ui.sel;
    int sys = p->role == AURORA_ROLE_NONE; // init, sh, cockpit, ...

    if (sel) {
      rect(90, y - 1, 228, 9, HI);
      text(86, y, ">", CYAN);
    } else if ((i & 1) == 0) {
      rect(92, y - 1, 224, 9, PANEL);
    }

    number(94, y, p->pid, sel ? CYAN : WHITE);
    textn(116, y, p->name, 7, sys ? DIM : WHITE);
    text(162, y, role_name(p->role), sys ? DIM : CYAN);
    text(190, y, state_name(p), state_color(p));
    number(230, y, p->priority, p->priority < p->base_priority ? AMBER : WHITE);
    text(236, y, "/", DIM);
    number(242, y, p->base_priority, DIM);

    // Relative CPU bar
    int bw = (int)((p->run_ticks * 32) / max_run);
    rect(252, y + 1, 32, 5, 0x152c44);
    if (bw > 0)
      rect(252, y + 1, bw, 5, p->frozen ? AMBER : p->priority == 0 ? RED : GREEN);

    // Freshly created processes are easy to spot during a demo.
    if (snap.ticks - p->born_tick < NEW_TICKS)
      text(290, y, "NEW", GREEN);
  }

  // Status line: result of the last key press.
  rect(92, 155, 224, 1, PANEL);
  if (ui.msg[0])
    text(94, 158, ui.msg, ui.color);
  else
    text(94, 158, "PRESS N TO LAUNCH A NEW TASK", DIM);

  // Footer legend
  rect(0, 170, FB_WIDTH, 1, PANEL);
  text(6, 175, "ARROWS SELECT  +/- PRIORITY  SPACE FREEZE", CYAN);
  text(6, 187, "N NEW  1-5 ROLE  K KILL  E EMERGENCY  Q QUIT", CYAN);
}

static void
render(void)
{
  for (;;) {
    if (ship_snapshot(&snap) < 0) {
      fprintf(2, "cockpit: snapshot failed\n");
      exit(1);
    }
    load_ui();
    draw();
    if (fb_present(frame) < 0) {
      fprintf(2, "cockpit: framebuffer unavailable; use make qemu-gui\n");
      exit(1);
    }
    pause(5);
  }
}

// ------------------------------------------------------------------ parent

static int children[MAX_KIDS], nkids;

static void
save_ui(void)
{
  int fd = open(UI_FILE, O_CREATE | O_WRONLY | O_TRUNC);
  if (fd >= 0) {
    write(fd, &ui, sizeof(ui));
    close(fd);
  }
}

// Show "<a><n><b>" on screen (n < 0: no number) and echo it to the terminal.
static void
say(uint color, char *a, int n, char *b)
{
  char *d = ui.msg, *end = ui.msg + sizeof(ui.msg) - 1;
  char num[12] = "";
  if (n >= 0)
    utoa(n, num);
  for (char *parts[3] = {a, num, b}, **s = parts; s < parts + 3; s++)
    for (char *c = *s; *c && d < end; c++)
      *d++ = *c;
  *d = 0;
  ui.color = color;
  save_ui();
  printf("\a%s\n", ui.msg); // \a = terminal bell as an audio cue
}

static int
is_child(int pid)
{
  for (int i = 0; i < nkids; i++)
    if (children[i] == pid)
      return 1;
  return 0;
}

static void
forget(int pid)
{
  for (int i = 0; i < nkids; i++)
    if (children[i] == pid)
      children[i] = children[--nkids];
}

// fork() + exec("task") : a brand-new process running a program from disk.
static int
spawn(int role, int priority, char *ticks)
{
  if (nkids >= MAX_KIDS) {
    say(RED, "TASK LIMIT REACHED", -1, "");
    return -1;
  }
  char r[2] = {'0' + role, 0}, p[2] = {'0' + priority, 0};
  char *argv[] = {"task", r, p, ticks, 0};
  int pid = fork();
  if (pid == 0) {
    exec("task", argv);
    fprintf(2, "cockpit: exec task failed\n");
    exit(1);
  }
  if (pid > 0)
    children[nkids++] = pid;
  return pid;
}

// Collect finished children. wait() cannot block here because we only call
// it for children the snapshot already shows as ZOMBIE.
static void
reap_zombies(void)
{
  ship_snapshot(&snap);
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].state == 5 && is_child(snap.tasks[i].pid))
      forget(wait(0));
}

// Read one key in raw mode, translating ANSI arrow escapes:
// 'U'=up, 'D'=down, 'L'=left, 'R'=right, otherwise the ASCII key.
static int
read_key(void)
{
  char c;
  if (read(0, &c, 1) != 1)
    return -1;
  if (c == 27) { // ESC [ A/B/C/D
    char seq[2];
    if (read(0, &seq[0], 1) != 1 || seq[0] != '[')
      return 27;
    if (read(0, &seq[1], 1) != 1)
      return 27;
    if (seq[1] == 'A') return 'U';
    if (seq[1] == 'B') return 'D';
    if (seq[1] == 'C') return 'R';
    if (seq[1] == 'D') return 'L';
    return 0;
  }
  return c;
}

static void
select_step(int step)
{
  ship_snapshot(&snap);
  int n = snap.task_count, idx = 0;
  if (n == 0)
    return;
  for (int i = 0; i < n; i++)
    if (snap.tasks[i].pid == ui.sel)
      idx = i;
  ui.sel = snap.tasks[(idx + step + n) % n].pid;
  save_ui();
}

static void
launch(int role, int priority, char *ticks, char *what)
{
  int pid = spawn(role, priority, ticks);
  if (pid > 0) {
    ui.sel = pid;
    say(GREEN, what, pid, "");
  }
}

static void
change_priority(int delta)
{
  ship_snapshot(&snap);
  struct aurora_task_info *t = find_task(ui.sel);
  if (t == 0)
    return;
  int pri = t->base_priority + delta;
  if (pri < AURORA_PRIORITY_CRITICAL || pri > AURORA_PRIORITY_MAX)
    say(AMBER, "PRIORITY ALREADY AT LIMIT", -1, "");
  else if (ship_setprio(ui.sel, pri) == 0)
    say(GREEN, "PRIORITY SET TO ", pri, "");
  else
    say(RED, "KERNEL REFUSED PRIO PID ", ui.sel, "");
}

static void
toggle_freeze(void)
{
  ship_snapshot(&snap);
  struct aurora_task_info *t = find_task(ui.sel);
  if (t == 0)
    return;
  if (t->frozen) {
    if (thaw(ui.sel) == 0)
      say(GREEN, "THAWED PID ", ui.sel, "");
    else
      say(RED, "KERNEL REFUSED THAW PID ", ui.sel, "");
  } else {
    if (freeze(ui.sel) == 0)
      say(AMBER, "FROZE PID ", ui.sel, "");
    else
      say(RED, "KERNEL REFUSED FREEZE PID ", ui.sel, "");
  }
}

static void
kill_selected(void)
{
  int pid = ui.sel;
  // Only our own tasks: killing init or sh would break the system.
  if (!is_child(pid)) {
    say(RED, "CAN ONLY KILL COCKPIT TASKS", -1, "");
    return;
  }
  if (kill(pid) < 0)
    return;
  // Wait until that child is gone (kill also wakes frozen tasks).
  int w;
  while ((w = wait(0)) >= 0) {
    forget(w);
    if (w == pid)
      break;
  }
  select_step(0);
  say(RED, "KILLED PID ", pid, "");
}

int
main(void)
{
  static const int roles[] = {AURORA_ROLE_NAVIGATION, AURORA_ROLE_LIFE_SUPPORT,
                              AURORA_ROLE_SHIELDS, AURORA_ROLE_TELEMETRY};
  static const int prios[] = {1, 1, 1, 3};
  int next_role = AURORA_ROLE_NAVIGATION;

  if (fb_present(frame) < 0) {
    fprintf(2, "cockpit: framebuffer unavailable; use make qemu-gui\n");
    exit(1);
  }
  int renderer = fork();
  if (renderer < 0) {
    fprintf(2, "cockpit: cannot start renderer\n");
    exit(1);
  }
  if (renderer == 0) {
    // Without registering, the renderer stays at NORMAL priority and a
    // critical repair task can starve it on one CPU, hiding the alert.
    if (ship_register(AURORA_ROLE_TELEMETRY, AURORA_PRIORITY_CRITICAL) < 0)
      exit(1);
    render();
  }
  for (int i = 0; i < 4; i++)
    spawn(roles[i], prios[i], "0");
  ui.sel = nkids > 0 ? children[0] : 0;
  save_ui();

  // Raw single-byte console: no Enter needed, arrows work. Keys may be typed
  // in the terminal or directly in the QEMU window (virtio keyboard).
  console_raw(1);
  printf("AURORA-7 cockpit: type in the QEMU window or here (no Enter).\n");
  printf("  arrows select, +/- priority, space freeze/thaw, n new task,\n");
  printf("  1-5 new NAV/LIFE/SHLD/REPR/TELE, k kill, e emergency, q quit\n");

  for (;;) {
    int key = read_key();
    if (key < 0 || key == 'q' || key == 'Q')
      break;
    reap_zombies();

    if (key == 'D' || key == 's' || key == 'j')
      select_step(1);
    else if (key == 'U' || key == 'w' || key == 'u')
      select_step(-1);
    else if (key == ' ' || key == 'f' || key == 'r')
      toggle_freeze();
    else if (key == 'L' || key == '+' || key == '=')
      change_priority(-1); // lower number = more urgent
    else if (key == 'R' || key == '-')
      change_priority(1);
    else if (key == 'k' || key == 'x')
      kill_selected();
    else if (key == 'n' || key == 'N') {
      launch(next_role, AURORA_PRIORITY_NORMAL, "0", "LAUNCHED NEW TASK PID ");
      next_role = next_role % AURORA_ROLE_TELEMETRY + 1;
    } else if (key >= '1' && key <= '5')
      launch(key - '0', AURORA_PRIORITY_NORMAL, "0", "LAUNCHED NEW TASK PID ");
    else if (key == 'e')
      launch(AURORA_ROLE_REPAIR, AURORA_PRIORITY_CRITICAL, "80",
             "EMERGENCY REPAIR PID ");
  }

  console_raw(0);
  unlink(UI_FILE);
  kill(renderer);
  for (int i = 0; i < nkids; i++)
    kill(children[i]);
  while (wait(0) >= 0)
    ;
  exit(0);
}
