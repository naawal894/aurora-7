// Aurora-7 cockpit: a mouse- and keyboard-driven process manager.
// Every number and state on screen comes from the kernel via ship_snapshot().
//
// Two processes cooperate:
//   parent   - reads input (keys, clicks, wheel) and performs the syscalls
//   renderer - redraws the screen every 5 ticks from ship_snapshot()
// They share the selection and the last status message through the tiny
// file ckp.sel, written only when something happens (never while idle).
//
// Mouse clicks arrive on the console as "ESC [ M xxx yyy" (screen pixels),
// sent by kernel/virtio_input.c while raw console mode is on.
#include "kernel/types.h"
#include "kernel/fcntl.h"
#include "kernel/aurora.h"
#include "kernel/ramfb.h"
#include "user/user.h"

#define UI_FILE "ckp.sel"
#define MAX_ROWS 13     // rows that fit in the process list
#define NEW_TICKS 100   // a process younger than this gets a NEW badge

// Colors
#define BG      0x060d1b
#define PANEL   0x0f2238
#define PANEL2  0x16304d
#define HI      0x1d4a75
#define CYAN    0x48dfff
#define WHITE   0xdff2ff
#define DIM     0x739ab4
#define FAINT   0x3a5570
#define BLUE    0x5a7fd0
#define GREEN   0x5df2a8
#define RED     0xff4f6a
#define AMBER   0xffc845

// Process list geometry (shared by drawing and click detection).
#define LIST_X 2
#define LIST_W 210
#define ROW_Y0 27
#define ROW_H 10

// Actions. Keyboard keys map to the same codes as buttons.
#define A_FREEZE 'f'
#define A_KILL 'k'
#define A_EMERGENCY 'e'
#define A_QUIT 'q'
#define A_LAUNCH 200 // + role (1..5)
#define A_ROW 300    // + row index

// Every clickable button: one table used both to draw and to hit-test.
struct button {
  short x, y, w, h;
  int action;
  char *label;
};
static struct button buttons[] = {
  {216, 58, 102, 14, A_FREEZE, "FREEZE"},
  {216, 88, 24, 14, '0', "0"},
  {242, 88, 24, 14, '1', "1"},
  {268, 88, 24, 14, '2', "2"},
  {294, 88, 24, 14, '3', "3"},
  {216, 118, 102, 14, A_KILL, "KILL"},
  {44, 163, 44, 14, A_LAUNCH + AURORA_ROLE_NAVIGATION, "NAV"},
  {92, 163, 44, 14, A_LAUNCH + AURORA_ROLE_LIFE_SUPPORT, "LIFE"},
  {140, 163, 44, 14, A_LAUNCH + AURORA_ROLE_SHIELDS, "SHLD"},
  {188, 163, 44, 14, A_LAUNCH + AURORA_ROLE_TELEMETRY, "TELE"},
  {236, 163, 82, 14, A_EMERGENCY, "EMERGENCY"},
  {280, 184, 38, 13, A_QUIT, "QUIT"},
};
#define NBUTTONS (sizeof(buttons) / sizeof(buttons[0]))

// What the parent tells the renderer.
struct ui {
  int owner;    // PID of the cockpit parent (its children are our tasks)
  int sel;      // selected PID
  uint color;   // message color
  char msg[44]; // last action, e.g. "LAUNCHED NAV PID 9"
};

static uint frame[FB_PIXELS];
static struct aurora_snapshot snap;
static struct ui ui;

// 5x7 font: 0-9, A-Z, then / > - : . + = (lowercase is drawn as uppercase).
static const uchar font[43][7] = {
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
 {0,4,0,0,0,4,0},{0,0,0,0,0,12,12},{0,4,4,31,4,4,0},{0,0,31,0,31,0,0}
};

// ------------------------------------------------------------ drawing kit

static void
rect(int x, int y, int w, int h, uint color)
{
  for (int yy = y; yy < y + h; yy++)
    for (int xx = x; xx < x + w; xx++)
      if (xx >= 0 && xx < FB_WIDTH && yy >= 0 && yy < FB_HEIGHT)
        frame[yy * FB_WIDTH + xx] = color;
}

// 1-pixel outline
static void
box(int x, int y, int w, int h, uint color)
{
  rect(x, y, w, 1, color);
  rect(x, y + h - 1, w, 1, color);
  rect(x, y, 1, h, color);
  rect(x + w - 1, y, 1, h, color);
}

// Draw at most max characters (max <= 0 means no limit).
static void
textn(int x, int y, const char *s, int max, uint color)
{
  static const char extra[] = "/>-:.+=";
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

// Write n as decimal into buf.
static void
utoa(uint n, char *buf)
{
  char tmp[12];
  int i = 0, j = 0;
  do { tmp[i++] = '0' + n % 10; n /= 10; } while (n);
  while (i > 0)
    buf[j++] = tmp[--i];
  buf[j] = 0;
}

static void
number(int x, int y, uint n, uint color)
{
  char buf[12];
  utoa(n, buf);
  text(x, y, buf, color);
}

// A filled button with a centered label.
static void
button(struct button *b, char *label, uint fill, uint color)
{
  rect(b->x, b->y, b->w, b->h, fill);
  box(b->x, b->y, b->w, b->h, color);
  int tw = strlen(label) * 6 - 1;
  text(b->x + (b->w - tw) / 2, b->y + (b->h - 7) / 2, label, color);
}

// ------------------------------------------------------------ task helpers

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

// The kernel refuses to freeze or re-prioritise these.
static int
is_protected(struct aurora_task_info *p)
{
  return p->pid == 1 || strcmp(p->name, "sh") == 0 ||
         strcmp(p->name, "cockpit") == 0;
}

// Our own tasks: children of the cockpit parent that are not the renderer.
static int
is_ours(struct aurora_task_info *p)
{
  return p->parent_pid == ui.owner && strcmp(p->name, "cockpit") != 0;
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

static void
draw_header(void)
{
  int emergency = 0;
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].role == AURORA_ROLE_REPAIR && snap.tasks[i].state != 5)
      emergency = 1;

  rect(0, 0, FB_WIDTH, 14, PANEL);
  rect(0, 14, FB_WIDTH, 1, CYAN);
  text(6, 4, "AURORA-7 MISSION CONTROL", CYAN);
  text(164, 4, "TICK", DIM);
  number(192, 4, snap.ticks, WHITE);
  // Ship status pill: red while a REPAIR task is alive.
  rect(244, 2, 72, 11, emergency ? 0x521828 : 0x103830);
  text(emergency ? 253 : 259, 4, emergency ? "REPAIR ON" : "NOMINAL",
       emergency ? RED : GREEN);
}

// Left: every process in the kernel. Click a row to select it.
static void
draw_list(void)
{
  uint max_run = 1;
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].run_ticks > max_run)
      max_run = snap.tasks[i].run_ticks;

  text(6, 18, "PID", DIM);
  text(28, 18, "NAME", DIM);
  text(74, 18, "ROLE", DIM);
  text(102, 18, "STATE", DIM);
  text(142, 18, "PRI", DIM);
  text(164, 18, "CPU", DIM);
  rect(LIST_X, 25, LIST_W, 1, FAINT);

  for (int i = 0; i < snap.task_count && i < MAX_ROWS; i++) {
    struct aurora_task_info *p = &snap.tasks[i];
    int y = ROW_Y0 + i * ROW_H;
    int sel = p->pid == ui.sel;
    int sys = p->role == AURORA_ROLE_NONE;

    if (sel) {
      rect(LIST_X, y, LIST_W, ROW_H - 1, HI);
      rect(LIST_X, y, 2, ROW_H - 1, CYAN); // accent bar
    } else if (i & 1) {
      rect(LIST_X, y, LIST_W, ROW_H - 1, PANEL);
    }

    int ty = y + 1;
    number(6, ty, p->pid, sel ? CYAN : WHITE);
    textn(28, ty, p->name, 7, sys ? DIM : WHITE);
    text(74, ty, role_name(p->role), sys ? FAINT : CYAN);
    text(102, ty, state_name(p), state_color(p));
    // Effective priority turns amber while aging has promoted it.
    number(142, ty, p->priority, p->priority < p->base_priority ? AMBER : WHITE);
    text(148, ty, "/", FAINT);
    number(154, ty, p->base_priority, DIM);

    int bw = (int)((p->run_ticks * 22) / max_run);
    rect(164, ty + 1, 22, 5, 0x152c44);
    if (bw > 0)
      rect(164, ty + 1, bw, 5, p->frozen ? AMBER : p->priority == 0 ? RED : GREEN);

    if (snap.ticks - p->born_tick < NEW_TICKS)
      text(191, ty, "NEW", GREEN);
  }
}

// Right: the selected process and everything you can do to it.
static void
draw_panel(void)
{
  struct aurora_task_info *p = find_task(ui.sel);
  int ctl = p && !is_protected(p); // freeze + priority allowed?
  int killable = p && is_ours(p);

  rect(214, 15, 1, 145, FAINT);
  text(216, 18, "SELECTED", DIM);
  rect(216, 27, 102, 26, PANEL2);
  if (p == 0) {
    text(220, 36, "CLICK A ROW", DIM);
  } else {
    textn(220, 30, p->name, 16, CYAN);
    text(220, 40, "PID", DIM);
    number(240, 40, p->pid, WHITE);
    text(262, 40, role_name(p->role), CYAN);
    text(292, 40, p->frozen ? "FRZ" : "", AMBER);
  }

  // Freeze / thaw
  struct button *b = &buttons[0];
  if (!ctl)
    button(b, "FREEZE", PANEL, FAINT);
  else if (p->frozen)
    button(b, "THAW", 0x4a3a10, AMBER);
  else
    button(b, "FREEZE", PANEL2, CYAN);
  text(b->x + 4, b->y + 4, "F", ctl ? DIM : FAINT);

  // Priority: click a level. The current base level is lit.
  text(216, 78, "PRIORITY", DIM);
  for (int i = 0; i < 4; i++) {
    b = &buttons[1 + i];
    if (!ctl)
      button(b, b->label, PANEL, FAINT);
    else if (p->base_priority == i)
      button(b, b->label, i == 0 ? RED : CYAN, BG);
    else
      button(b, b->label, PANEL2, i == 0 ? RED : CYAN);
  }
  text(216, 105, "CRIT", FAINT);
  text(294, 105, "LOW", FAINT);

  // Kill
  b = &buttons[5];
  if (killable)
    button(b, "KILL", 0x3a1420, RED);
  else
    button(b, "KILL", PANEL, FAINT);
  text(b->x + 4, b->y + 4, "K", killable ? RED : FAINT);

  // Why controls are grey, or live stats.
  if (p && is_protected(p))
    text(216, 140, "SYSTEM - LOCKED", FAINT);
  else if (p) {
    text(216, 140, "CPU", DIM);
    number(236, 140, p->run_ticks, WHITE);
    text(270, 140, "WAIT", DIM);
    number(296, 140, p->wait_ticks, p->wait_ticks > 40 ? AMBER : WHITE);
    text(216, 150, "ST", DIM);
    text(232, 150, state_name(p), state_color(p));
  }
}

static void
draw_footer(void)
{
  rect(0, 159, FB_WIDTH, 1, FAINT);
  text(4, 166, "LAUNCH", DIM);
  for (int i = 6; i < 10; i++)
    button(&buttons[i], buttons[i].label, PANEL2, GREEN);
  button(&buttons[10], "EMERGENCY", 0x3a1420, RED);

  rect(0, 181, FB_WIDTH, 19, PANEL);
  if (ui.msg[0])
    text(4, 187, ui.msg, ui.color);
  else
    text(4, 187, "CLICK A TASK, THEN AN ACTION", DIM);
  button(&buttons[11], "QUIT", PANEL2, DIM);
}

static void
draw(void)
{
  rect(0, 0, FB_WIDTH, FB_HEIGHT, BG);
  draw_header();
  draw_list();
  draw_panel();
  draw_footer();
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
  char *parts[3] = {a, num, b};
  for (int i = 0; i < 3; i++)
    for (char *c = parts[i]; *c && d < end; c++)
      *d++ = *c;
  *d = 0;
  ui.color = color;
  save_ui();
  printf("\a%s\n", ui.msg); // \a = terminal bell as an audio cue
}

// Collect finished tasks. wait() cannot block here because we only call
// it for children the snapshot already shows as ZOMBIE.
static void
reap_zombies(void)
{
  ship_snapshot(&snap);
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].state == 5 && snap.tasks[i].parent_pid == ui.owner)
      wait(0);
}

static int click_x, click_y;

// Read one input event in raw mode. Returns 'U' 'D' 'L' 'R' for arrows,
// 'C' for a mouse click (position in click_x/click_y), else the ASCII key.
static int
read_key(void)
{
  char c;
  if (read(0, &c, 1) != 1)
    return -1;
  if (c != 27)
    return c;
  char s[8];
  if (read(0, &s[0], 1) != 1 || s[0] != '[' || read(0, &s[1], 1) != 1)
    return 27;
  if (s[1] == 'A') return 'U';
  if (s[1] == 'B') return 'D';
  if (s[1] == 'C') return 'R';
  if (s[1] == 'D') return 'L';
  if (s[1] == 'M') { // mouse: ESC [ M xxx yyy
    for (int i = 0; i < 6; i++)
      if (read(0, &s[i < 3 ? i : i - 3 + 4], 1) != 1)
        return 0;
    click_x = (s[0] - '0') * 100 + (s[1] - '0') * 10 + (s[2] - '0');
    click_y = (s[4] - '0') * 100 + (s[5] - '0') * 10 + (s[6] - '0');
    return 'C';
  }
  return 0;
}

// Map a click to an action code (0 = nothing).
static int
hit(int x, int y)
{
  for (int i = 0; i < NBUTTONS; i++) {
    struct button *b = &buttons[i];
    if (x >= b->x && x < b->x + b->w && y >= b->y && y < b->y + b->h)
      return b->action;
  }
  if (x >= LIST_X && x < LIST_X + LIST_W && y >= ROW_Y0 &&
      y < ROW_Y0 + MAX_ROWS * ROW_H)
    return A_ROW + (y - ROW_Y0) / ROW_H;
  return 0;
}

static void
select_step(int step)
{
  ship_snapshot(&snap);
  int n = snap.task_count < MAX_ROWS ? snap.task_count : MAX_ROWS, idx = 0;
  if (n == 0)
    return;
  for (int i = 0; i < n; i++)
    if (snap.tasks[i].pid == ui.sel)
      idx = i;
  ui.sel = snap.tasks[(idx + step + n) % n].pid;
  save_ui();
}

static void
launch(int role, int priority, char *ticks)
{
  ship_snapshot(&snap);
  if (snap.task_count >= MAX_ROWS) {
    say(RED, "TASK LIMIT REACHED - KILL ONE FIRST", -1, "");
    return;
  }
  char r[2] = {'0' + role, 0}, p[2] = {'0' + priority, 0};
  char *argv[] = {"task", r, p, ticks, 0};
  int pid = fork();
  if (pid == 0) {
    exec("task", argv); // a brand-new program from disk
    fprintf(2, "cockpit: exec task failed\n");
    exit(1);
  }
  if (pid < 0) {
    say(RED, "FORK FAILED", -1, "");
    return;
  }
  ui.sel = pid;
  say(GREEN, "LAUNCHED NEW PROCESS PID ", pid, role == AURORA_ROLE_REPAIR ?
      " - REPAIR" : "");
}

static void
set_priority(int pri)
{
  if (pri < AURORA_PRIORITY_CRITICAL || pri > AURORA_PRIORITY_MAX)
    return;
  ship_snapshot(&snap);
  struct aurora_task_info *t = find_task(ui.sel);
  if (t && is_protected(t))
    say(RED, "LOCKED - SYSTEM PROCESS PID ", ui.sel, "");
  else if (ship_setprio(ui.sel, pri) == 0)
    say(GREEN, "PRIORITY SET TO ", pri, pri == 0 ? " - CRITICAL" : "");
  else
    say(RED, "LOCKED - CANNOT CHANGE PID ", ui.sel, "");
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
      say(RED, "CANNOT THAW PID ", ui.sel, "");
  } else {
    if (freeze(ui.sel) == 0)
      say(AMBER, "FROZE PID ", ui.sel, "");
    else
      say(RED, "LOCKED - CANNOT FREEZE PID ", ui.sel, "");
  }
}

static void
kill_selected(void)
{
  ship_snapshot(&snap);
  struct aurora_task_info *t = find_task(ui.sel);
  int pid = ui.sel;
  // Only our own tasks: killing init or sh would break the system.
  if (t == 0 || !is_ours(t)) {
    say(RED, "ONLY LAUNCHED TASKS CAN BE KILLED", -1, "");
    return;
  }
  if (kill(pid) < 0)
    return;
  // Wait until that child is gone (kill also wakes frozen tasks).
  int w;
  while ((w = wait(0)) >= 0 && w != pid)
    ;
  select_step(0);
  say(RED, "KILLED PID ", pid, "");
}

// Run one action. Returns 0 when the cockpit should quit.
static int
act(int a, int *next_role)
{
  if (a >= A_ROW) {
    ship_snapshot(&snap);
    int row = a - A_ROW;
    if (row < snap.task_count) {
      ui.sel = snap.tasks[row].pid;
      save_ui();
    }
  } else if (a >= A_LAUNCH) {
    launch(a - A_LAUNCH, AURORA_PRIORITY_NORMAL, "0");
  } else if (a >= '0' && a <= '3') {
    set_priority(a - '0');
  } else if (a == A_FREEZE) {
    toggle_freeze();
  } else if (a == A_KILL) {
    kill_selected();
  } else if (a == 'n') {
    launch(*next_role, AURORA_PRIORITY_NORMAL, "0");
    *next_role = *next_role % AURORA_ROLE_TELEMETRY + 1;
    if (*next_role == AURORA_ROLE_REPAIR) // repair is the emergency button
      *next_role = AURORA_ROLE_TELEMETRY;
  } else if (a == A_EMERGENCY) {
    launch(AURORA_ROLE_REPAIR, AURORA_PRIORITY_CRITICAL, "80");
  } else if (a == A_QUIT) {
    return 0;
  }
  return 1;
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
  ui.owner = getpid();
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
    launch(roles[i], prios[i], "0");
  ui.msg[0] = 0; // start with the hint, not the last launch
  save_ui();

  // Raw single-byte console: no Enter needed, arrows and clicks work.
  console_raw(1);
  printf("AURORA-7 cockpit: click in the QEMU window, or use keys (no Enter):\n");
  printf("  arrows/wheel select, f freeze/thaw, 0-3 priority, +/- adjust,\n");
  printf("  k kill, n new task, e emergency, q quit\n");

  for (;;) {
    int key = read_key();
    if (key < 0)
      break;
    reap_zombies();

    int a = 0;
    if (key == 'C')
      a = hit(click_x, click_y);
    else if (key == 'U' || key == 'w')
      select_step(-1);
    else if (key == 'D' || key == 's')
      select_step(1);
    else if (key == ' ')
      a = A_FREEZE;
    else if (key == 'L' || key == '+' || key == '=' || key == 'R' || key == '-') {
      ship_snapshot(&snap);
      struct aurora_task_info *t = find_task(ui.sel);
      int up = key == 'L' || key == '+' || key == '=';
      if (t)
        a = '0' + t->base_priority + (up ? -1 : 1);
    } else
      a = key >= 'A' && key <= 'Z' ? key - 'A' + 'a' : key;
    if (a && !act(a, &next_role))
      break;
  }

  console_raw(0);
  unlink(UI_FILE);
  // Stop every task we launched, then the renderer, and reap them all.
  ship_snapshot(&snap);
  for (int i = 0; i < snap.task_count; i++)
    if (snap.tasks[i].parent_pid == ui.owner && snap.tasks[i].pid != renderer)
      kill(snap.tasks[i].pid);
  kill(renderer);
  while (wait(0) >= 0)
    ;
  exit(0);
}
