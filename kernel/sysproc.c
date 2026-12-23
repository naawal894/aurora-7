#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "spinlock.h"
#include "proc.h"
#include "vm.h"

uint64
sys_exit(void)
{
  int n;
  argint(0, &n);
  kexit(n);
  return 0; // not reached
}

uint64
sys_getpid(void)
{
  return myproc()->pid;
}

uint64
sys_fork(void)
{
  return kfork();
}

uint64
sys_wait(void)
{
  uint64 p;
  argaddr(0, &p);
  return kwait(p);
}

uint64
sys_sbrk(void)
{
  uint64 addr;
  int t;
  int n;

  argint(0, &n);
  argint(1, &t);
  addr = myproc()->sz;

  if (t == SBRK_EAGER || n < 0) {
    if (growproc(n) < 0) {
      return -1;
    }
  } else {
    // Lazily allocate memory for this process: increase its memory
    // size but don't allocate memory. If the processes uses the
    // memory, vmfault() will allocate it.
    if (addr + n < addr)
      return -1;
    if (addr + n > TRAPFRAME)
      return -1;
    myproc()->sz += n;
  }
  return addr;
}

uint64
sys_pause(void)
{
  int n;
  uint ticks0;

  argint(0, &n);
  if (n < 0)
    n = 0;
  acquire(&tickslock);
  ticks0 = ticks;
  while (ticks - ticks0 < n) {
    if (killed(myproc())) {
      release(&tickslock);
      return -1;
    }
    sleep_prepare(&ticks);
    release(&tickslock);
    sleep();
    acquire(&tickslock);
  }
  release(&tickslock);
  return 0;
}

uint64
sys_kill(void)
{
  int pid;

  argint(0, &pid);
  return kkill(pid);
}

// return how many clock tick interrupts have occurred
// since start.
uint64
sys_uptime(void)
{
  uint xticks;

  acquire(&tickslock);
  xticks = ticks;
  release(&tickslock);
  return xticks;
}

// Register the calling process as a named Aurora-7 subsystem.
uint64
sys_ship_register(void)
{
  int role;
  int priority;

  argint(0, &role);
  argint(1, &priority);
  return aurora_register(role, priority);
}

// Copy a consistent, bounded process telemetry snapshot to user space.
uint64
sys_ship_snapshot(void)
{
  uint64 destination;

  argaddr(0, &destination);
  return aurora_snapshot(destination);
}

uint64
sys_fb_present(void)
{
  uint64 address;
  argaddr(0, &address);
  return ramfb_present(address);
}

// Pause a process without overwriting its scheduling state.
uint64
sys_freeze(void)
{
  int pid;
  argint(0, &pid);
  return aurora_freeze(pid);
}

// Resume a previously frozen process.
uint64
sys_thaw(void)
{
  int pid;
  argint(0, &pid);
  return aurora_thaw(pid);
}

// Change a controlled process's priority live (0=critical .. 3=background).
uint64
sys_ship_setprio(void)
{
  int pid, pri;
  argint(0, &pid);
  argint(1, &pri);
  return aurora_setprio(pid, pri);
}

// Toggle raw single-byte console input for interactive arrow-key control.
uint64
sys_console_raw(void)
{
  int on;
  argint(0, &on);
  console_setraw(on);
  return 0;
}
