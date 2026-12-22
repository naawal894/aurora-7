# Aurora-7 Viva Demo Script

## 1. Start from stock xv6 concepts

Explain that a user call enters `user/usys.S`, stores its syscall number in
`a7`, traps through `usertrap()` and `syscall()`, and finally dispatches into
`kernel/sysproc.c`.

## 2. Boot and identify processes

Run `make qemu`, then use `Ctrl-P` in the QEMU terminal. Explain the fields in
`struct proc`: PID, state, parent, trapframe, page table, kernel stack, open
files, and the Aurora fields added for this project.

## 3. Run the functional test

At the xv6 shell, run:

```text
shipdemo
```

Point out the Navigation, Life Support, Shields, Repair, and Telemetry tasks.
Their role and priority are supplied by `ship_register(role, priority)`.

## 4. Explain the two independent system calls

- `ship_register()` validates role/priority and changes the current process.
- `ship_snapshot()` copies a bounded process snapshot to user space with
  `copyout()`. It includes PID, parent PID, state, role, priority, run ticks,
  wait ticks, creation tick, and process name.

## 5. Explain scheduling

Priority `0` is critical and `3` is background. `scheduler()` scans from the
slot after the last chosen process, so equal-priority work remains round robin.
Every 80 runnable ticks, `aurora_tick()` promotes a waiting process by one
priority level. This is aging and prevents starvation.

## 6. Show lifecycle evidence

Use lines beginning `@AURORA_EVT` to show registration, fork, aging, exit, and
reap. These events come from `kernel/proc.c`, not from the graphical UI.

## 7. GDB talking point

Launch with `make qemu-gdb` in one terminal and GDB in another. A useful
breakpoint is `scheduler`, `sys_ship_register`, or `aurora_snapshot`.

## 8. Show the graphical process monitor

Start xv6 with `make qemu-gui CPUS=1` and run `cockpit` at the xv6 shell. The
user program reads `ship_snapshot()` and draws its output through the kernel's
`fb_present()` system call and QEMU's ramfb device.
