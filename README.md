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
terminal. In the xv6 shell, enter `cockpit`. In the serial terminal, enter
`e` and press Enter to create a critical-priority repair process; enter `q`
and press Enter to stop the cockpit and its subsystem processes. The alert
indicates whether a repair process is present in the kernel snapshot. The
monitor refreshes every five xv6 ticks. Terminate QEMU with Ctrl-C in the host
terminal. `make qemu CPUS=1` runs the serial-only version.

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
- `fb_present()` copies a 320 × 200 XRGB8888 frame from user space to the
kernel framebuffer, which QEMU displays through `ramfb`.
- The scheduler selects by priority, rotates among equal priorities, and
  promotes runnable tasks that have waited for 80 timer ticks.
- `shipdemo` runs sample subsystem processes and emits lifecycle events.

Key files: `kernel/ramfb.c`, `kernel/proc.c`, `kernel/aurora.h`,
`kernel/sysproc.c`, `user/cockpit.c`, and `user/shipdemo.c`.

This project builds on MIT's xv6-riscv. See `LICENSE` for copyright and
license terms.
