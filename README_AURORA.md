# Aurora-7: xv6 Spacecraft Emergency Simulator

## Course Information

| Field | Details |
| :--- | :--- |
| **Student Name** | Nawal Fateh |
| **Instructor Name** | Warda Aslam |
| **Roll Number** | 242211 |
| **Course** | Operating Systems |
| **Course Code** | CS-325-L |
| **Academic Session** | 2026–2027 |
| **Institution** | Air University |

Aurora-7 turns xv6-riscv into a spacecraft subsystem simulator. It is built to
demonstrate the required OS concepts first, with a separate graphical cockpit
as a final presentation layer.

## Kernel work

- `ship_register(role, priority)` is the first custom system call. A calling
  process registers itself as Navigation, Life Support, Shields, Repair, or
  Telemetry and receives a priority from 0 (critical) to 3 (background).
- `ship_snapshot(struct aurora_snapshot *)` is the independent telemetry
  syscall. It copies a bounded snapshot of process PID, parent PID, state,
  role, priority, CPU ticks, waiting ticks, creation tick, and name to user
  space.
- The scheduler uses lowest-numbered priority first and rotates its scan point
  after each selection for round-robin fairness among equal priorities.
- Each timer tick records run/wait time. A runnable process waiting 80 ticks
  is promoted one priority level: **aging prevents starvation**.
- Kernel event lines prefixed `@AURORA_EVT` instrument registration, fork,
  exit, wait/reap, and aging.

## Files to explain in the viva

| File | Reason |
|---|---|
| `kernel/aurora.h` | Shared syscall data structures and scheduler policy |
| `kernel/proc.h`, `kernel/proc.c` | Process fields, lifecycle events, scheduler, aging, snapshot |
| `kernel/sysproc.c`, `kernel/syscall.[ch]` | Custom syscall handlers, numbers, dispatch |
| `user/user.h`, `user/usys.pl` | User syscall declarations and generated ecall stubs |
| `user/shipdemo.c` | Functional test and in-xv6 textual dashboard |
| `ui/dashboard.py` | Optional Windows graphical presentation companion |

## Running xv6

From Ubuntu WSL, install the standard dependencies once:

```sh
sudo apt update
sudo apt install build-essential qemu-system-misc gcc-riscv64-linux-gnu
```

Then use a Linux copy of this project (building directly under `/mnt/d` can be
slow):

```sh
cp -a /mnt/d/Projects/'OS Project' ~/aurora7
cd ~/aurora7
make qemu
```

At the xv6 shell:

```text
shipdemo
```

Use `Ctrl-P` in QEMU to show xv6's raw process table. Use `Ctrl-A`, then `X`
to quit QEMU.

## Running the graphical cockpit

In PowerShell at this repository root:

```powershell
py -m pip install -r ui/requirements.txt
py ui/dashboard.py
```

The cockpit uses procedural graphics—there are no asset files to lose before
the demonstration. It is a presentation companion, not a replacement for the
kernel demonstration.
