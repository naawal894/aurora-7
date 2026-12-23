# Aurora-7: xv6 Spacecraft Kernel

| Field | Details |
| :--- | :--- |
| Student | Nawal Fateh |
| Instructor | Warda Aslam |
| Roll number | 242211 |
| Course | Operating Systems (CS-325-L) |
| Academic session | 2026–2027 |
| Institution | Air University |

Aurora-7 extends MIT xv6-riscv with process telemetry, custom system calls,
priority scheduling with aging, and a graphical process cockpit that runs
inside xv6 using QEMU's ramfb device. The cockpit displays actual process
snapshots from the kernel alongside a decorative spacecraft illustration.

## Build and run

In Ubuntu WSL, install the RISC-V compiler, QEMU, and build tools. Package
names vary by Ubuntu release; current Ubuntu may provide RISC-V QEMU in
`qemu-system-riscv` rather than `qemu-system-misc`.

```sh
sudo apt update
sudo apt install build-essential gcc-riscv64-linux-gnu qemu-system-riscv bc gdb-multiarch
cd '/mnt/d/Projects/OS Project'
make qemu-gui CPUS=1
```

QEMU opens a framebuffer window while its serial console remains in the
terminal. The window has a virtio keyboard **and mouse** (`kernel/virtio_input.c`),
so the cockpit is used entirely inside it. Run `cockpit`, then:

- **Click a row** to select any process (the list shows **every** process,
  including `init`, `sh` and `cockpit`). The mouse wheel or Up/Down also works.
- The right panel acts on the selected process:
  - **FREEZE / THAW** (`f` or Space): `freeze()` / `thaw()`; the kernel keeps its `state`
  - **PRIORITY 0 1 2 3** (keys `0`–`3`, or `+`/`-`): `ship_setprio()`; 0 = critical
  - **KILL** (`k`): `kill()`; only tasks the cockpit launched, works even if frozen
  - System processes (`init`, `sh`, `cockpit`) show greyed-out, LOCKED controls.
- The bottom bar **launches** a new process (`fork()` + `exec("task")`): NAV,
  LIFE, SHLD, TELE (`n` cycles roles), or **EMERGENCY** (`e`) — a critical
  80-tick repair task that turns the status pill red. New rows get a **NEW** badge.
- **QUIT** (`q`) stops the cockpit and all launched tasks.
- The status line under the buttons reports the result of every action.

The monitor refreshes every five xv6 ticks and emits a terminal bell (`\a`) on
control/emergency actions. (QEMU `virt` RISC-V has no simple PC-speaker buzzer,
so the serial bell is used instead of a large `virtio-sound` driver.) Terminate
QEMU with Ctrl-C in the host terminal. `make qemu CPUS=1` runs the serial-only
version.

Run `auroratest` in the xv6 shell to check syscall argument validation and
snapshot contents. Spacecraft geometry is decorative; process data and the
repair alert come from actual xv6 process state. The repair process represents
a simulated emergency, not a physical sensor or actual spacecraft damage.

For scheduler checks, boot once with `CPUS=1` and again with `CPUS=3`, then
run `schedcheck` at each xv6 prompt. It starts five CPU-bound workers, checks
that equal-priority tasks make comparable progress, and checks that a waiting
background task is promoted and runs. `run_ticks` are samples taken by CPU 0
at timer interrupts, not precise per-core CPU-time measurements. `wait_ticks`
is the current consecutive runnable wait, reset on dispatch or promotion.
Run `usertests -q` for xv6's quick regression suite.

## Kernel design

- `ship_register(role, priority)` registers the calling process as a ship
  subsystem and sets its priority.
- `ship_snapshot()` copies a bounded snapshot of process state and accounting
  to user space. `cockpit` reads these fields directly.
- `fb_present()` copies a 320 × 200 XRGB8888 frame from user space and scales
  it 2× to a 640 × 400 kernel framebuffer, which QEMU displays through `ramfb`.
- `freeze(pid)` / `thaw(pid)` pause and resume a process using a separate
  `frozen` flag so `p->state` is preserved. `init`, `sh`, `cockpit`, and the
  caller cannot be frozen; only a parent or `cockpit` may control a target.
  `kill()` clears `frozen` so frozen processes can still exit cleanly.
- The scheduler selects by priority, rotates among equal priorities, skips
  frozen tasks, promotes runnable tasks after 80 timer ticks, and restores
  `priority = base_priority` when a promoted task is dispatched.
- `shipdemo` runs sample subsystem processes and emits lifecycle events.
- `task ROLE PRI [TICKS]` is the subsystem program the cockpit `exec`s for every
  task, so each task is a real new program named `task` (not a copy of
  `cockpit`, which the kernel refuses to freeze).

## Known limitations

- `ship_register()` is intentionally unrestricted for this course project: any
  process can register itself at priority `0` (Critical). Aging promotes waiting
  tasks up to Critical so they still get a turn, and each promoted task drops
  back to its registered `base_priority` after it is dispatched.
- The "cockpit may control any task" rule trusts the process *name*
  (`cockpit`). xv6 has no users or permissions, so this is a demo-level check,
  not real security.
- `ship_snapshot()` returns at most 16 processes (`AURORA_MAX_TASKS`); the
  cockpit shows the first 13.
- A frozen orphan is thawed when it is reparented to `init`, since `init`
  never calls `thaw()`.

Key files: `kernel/ramfb.c`, `kernel/proc.c`, `kernel/aurora.h`,
`kernel/sysproc.c`, `kernel/virtio_input.c`, `user/cockpit.c`, `user/task.c`,
and `user/shipdemo.c`.

This project builds on MIT's xv6-riscv. See `LICENSE` for copyright and
license terms.
