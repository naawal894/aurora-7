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

## 4. Explain the custom system calls (user → kernel → user)

Every syscall follows the same path:
`user/user.h` → `user/usys.S` (`li a7, SYS_*; ecall`) → `trampoline.S` →
`usertrap()` (`kernel/trap.c`) → `syscall()` (`kernel/syscall.c`) → handler in
`kernel/sysproc.c` → return value placed in `trapframe->a0` → `userret`.

| Syscall | # | Handler | Kernel Function |
| :--- | :--- | :--- | :--- |
| `ship_register(role, pri)` | 23 | `sys_ship_register` | `aurora_register()` in `kernel/proc.c` |
| `ship_snapshot(dst)` | 24 | `sys_ship_snapshot` | `aurora_snapshot()` in `kernel/proc.c` |
| `fb_present(pixels)` | 25 | `sys_fb_present` | `ramfb_present()` in `kernel/ramfb.c` (scales 320×200 → 640×400) |
| `freeze(pid)` | 26 | `sys_freeze` | `aurora_freeze()` in `kernel/proc.c` |
| `thaw(pid)` | 27 | `sys_thaw` | `aurora_thaw()` in `kernel/proc.c` |
| `ship_setprio(pid, pri)` | 28 | `sys_ship_setprio` | `aurora_setprio()` in `kernel/proc.c` (sets `priority` and `base_priority`) |
| `console_raw(on)` | 29 | `sys_console_raw` | `console_setraw()` in `kernel/console.c` (one byte per read, no echo; reset if owner exits) |

**Input driver (`kernel/virtio_input.c`):** `make qemu-gui` adds a
`virtio-keyboard-device` (slot 1, `0x10002000`, IRQ 2) and a
`virtio-tablet-device` (slot 2, `0x10003000`, IRQ 3). For each, the driver posts
8 empty event buffers; QEMU fills one per input event and interrupts.
`devintr()` → `virtio_input_intr()` then:
- keys: Linux keycode → ASCII (arrows → `ESC [ A..D`) → `consoleintr()`, the
  same entry the UART uses;
- mouse: remembers the absolute X/Y (0..32767 → 320×200) and, on a left click,
  sends `ESC [ M xxx yyy` to the console; the wheel sends Up/Down. Clicks are
  only sent while raw mode is on, so they never reach the shell.

The cockpit parses those bytes and hit-tests one shared `buttons[]` table, so
what is drawn is exactly what is clickable.

- `ship_register()` validates role/priority and sets both `priority` and `base_priority`.
- `ship_snapshot()` copies a bounded zeroed snapshot to user space with `copyout()`, including `base_priority` and `frozen`.
- `freeze()` / `thaw()` use a separate `frozen` flag so `p->state` stays intact, enforce parent/`cockpit` authorization under `wait_lock` → `p->lock`, and reject `init`, `sh`, `cockpit`, and self.

## 5. Explain scheduling

Priority `0` is critical and `3` is background. `scheduler()` skips frozen
processes and scans from the slot after the last chosen process, so
equal-priority work remains round robin. Every 80 runnable ticks,
`aurora_tick()` (called after releasing `tickslock`, printing `AGING` after
releasing `p->lock`) promotes a waiting non-frozen process by one priority
level. When dispatched, `scheduler()` restores `priority = base_priority`, so
aging is temporary and prevents starvation without permanently elevating a task.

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
