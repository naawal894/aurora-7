//
// Aurora-7: tiny driver for QEMU's virtio input devices (keyboard + tablet).
// Lets the cockpit be used directly in the QEMU graphics window:
//   - key presses become ASCII and go to consoleintr(), like UART input;
//   - a left click becomes the console bytes "ESC [ M xxx yyy" (decimal
//     framebuffer coordinates, 320x200), and the wheel becomes Up/Down.
// Clicks/wheel are only sent while a program enabled raw console mode.
//
// qemu ... -device virtio-keyboard-device,bus=virtio-mmio-bus.1
//          -device virtio-tablet-device,bus=virtio-mmio-bus.2
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "virtio.h"

#define VIRTIO_ID_INPUT 18 // virtio device type for keyboards/mice

// Linux input event types/codes we care about.
#define EV_KEY 1
#define EV_REL 2
#define EV_ABS 3
#define BTN_LEFT 272
#define REL_WHEEL 8
#define ABS_MAX 32768 // tablet coordinates run 0..32767

// Logical cockpit screen size (see kernel/ramfb.h).
#define SCREEN_W 320
#define SCREEN_H 200

// One input event, written by the device (virtio spec 5.8.6).
struct virtio_input_event {
  uint16 type;  // EV_KEY, EV_REL, EV_ABS, ...
  uint16 code;  // which key / axis
  uint32 value; // key: 1 press, 2 repeat, 0 release; axis: position/delta
};

// Per-device state: index 0 = keyboard (slot 1), 1 = tablet (slot 2).
static struct input {
  uint64 base;
  struct virtq_desc *desc;
  struct virtq_avail *avail;
  struct virtq_used *used;
  struct virtio_input_event events[NUM]; // one buffer per descriptor
  uint16 used_idx;
  int present;
} dev[2];

static int shift, ctrl;    // keyboard modifiers
static int mouse_x, mouse_y; // last tablet position, in screen pixels

#define R(d, r) ((volatile uint32 *)((d)->base + (r)))

// Linux keycode -> ASCII, index = keycode (0..57). 0 = ignored.
static char normal[] = "\0\033" "1234567890-=\b\t" "qwertyuiop[]\r\0"
                       "asdfghjkl;'`\0\\" "zxcvbnm,./\0*\0 ";
static char shifted[] = "\0\033" "!@#$%^&*()_+\b\t" "QWERTYUIOP{}\r\0"
                        "ASDFGHJKL:\"~\0|" "ZXCVBNM<>?\0*\0 ";

// Hand descriptor i back to the device so it can fill in the next event.
static void
give(struct input *d, int i)
{
  d->avail->ring[d->avail->idx % NUM] = i;
  __sync_synchronize();
  d->avail->idx += 1;
}

static void
init_one(struct input *d, uint64 base)
{
  d->base = base;
  // Optional device: only present under `make qemu-gui`.
  if (*R(d, VIRTIO_MMIO_MAGIC_VALUE) != 0x74726976 ||
      *R(d, VIRTIO_MMIO_VERSION) != 2 ||
      *R(d, VIRTIO_MMIO_DEVICE_ID) != VIRTIO_ID_INPUT)
    return;

  // Same handshake as virtio_disk_init(), but we ask for no features.
  uint32 status = 0;
  *R(d, VIRTIO_MMIO_STATUS) = status;
  status |= VIRTIO_CONFIG_S_ACKNOWLEDGE | VIRTIO_CONFIG_S_DRIVER;
  *R(d, VIRTIO_MMIO_STATUS) = status;
  *R(d, VIRTIO_MMIO_DRIVER_FEATURES) = 0;
  status |= VIRTIO_CONFIG_S_FEATURES_OK;
  *R(d, VIRTIO_MMIO_STATUS) = status;
  if (!(*R(d, VIRTIO_MMIO_STATUS) & VIRTIO_CONFIG_S_FEATURES_OK))
    return;

  // Queue 0 is the "eventq": device -> driver input events.
  *R(d, VIRTIO_MMIO_QUEUE_SEL) = 0;
  if (*R(d, VIRTIO_MMIO_QUEUE_NUM_MAX) < NUM)
    return;
  d->desc = kalloc();
  d->avail = kalloc();
  d->used = kalloc();
  if (!d->desc || !d->avail || !d->used)
    panic("virtio input kalloc");
  memset(d->desc, 0, PGSIZE);
  memset(d->avail, 0, PGSIZE);
  memset(d->used, 0, PGSIZE);

  *R(d, VIRTIO_MMIO_QUEUE_NUM) = NUM;
  *R(d, VIRTIO_MMIO_QUEUE_DESC_LOW) = (uint64)d->desc;
  *R(d, VIRTIO_MMIO_QUEUE_DESC_HIGH) = (uint64)d->desc >> 32;
  *R(d, VIRTIO_MMIO_DRIVER_DESC_LOW) = (uint64)d->avail;
  *R(d, VIRTIO_MMIO_DRIVER_DESC_HIGH) = (uint64)d->avail >> 32;
  *R(d, VIRTIO_MMIO_DEVICE_DESC_LOW) = (uint64)d->used;
  *R(d, VIRTIO_MMIO_DEVICE_DESC_HIGH) = (uint64)d->used >> 32;
  *R(d, VIRTIO_MMIO_QUEUE_READY) = 1;

  // Pre-post NUM empty event buffers for the device to write into.
  for (int i = 0; i < NUM; i++) {
    d->desc[i].addr = (uint64)&d->events[i];
    d->desc[i].len = sizeof(struct virtio_input_event);
    d->desc[i].flags = VRING_DESC_F_WRITE;
    give(d, i);
  }

  status |= VIRTIO_CONFIG_S_DRIVER_OK;
  *R(d, VIRTIO_MMIO_STATUS) = status;
  *R(d, VIRTIO_MMIO_QUEUE_NOTIFY) = 0;
  d->present = 1;
  printk("virtio-input: %s ready\n", base == VIRTIO1 ? "keyboard" : "mouse");
}

void
virtio_input_init(void)
{
  init_one(&dev[0], VIRTIO1);
  init_one(&dev[1], VIRTIO2);
}

// Send an escape sequence such as "\033[A" to the console.
static void
send_seq(char *s)
{
  for (; *s; s++)
    consoleintr(*s);
}

// Send a 3-digit decimal number (000..999) to the console.
static void
send_num(int n)
{
  consoleintr('0' + n / 100 % 10);
  consoleintr('0' + n / 10 % 10);
  consoleintr('0' + n % 10);
}

// Translate one keyboard key event into console bytes.
static void
key(uint16 code, uint32 value)
{
  if (code == 42 || code == 54) { // left/right shift
    shift = value != 0;
    return;
  }
  if (code == 29 || code == 97) { // left/right ctrl
    ctrl = value != 0;
    return;
  }
  if (value == 0) // ignore releases
    return;

  // Arrow keys become ANSI escapes, same bytes a terminal sends.
  if (code == 103) { send_seq("\033[A"); return; }
  if (code == 108) { send_seq("\033[B"); return; }
  if (code == 106) { send_seq("\033[C"); return; }
  if (code == 105) { send_seq("\033[D"); return; }

  if (code >= sizeof(normal) - 1)
    return;
  int c = shift ? shifted[code] : normal[code];
  if (c == 0)
    return;
  if (ctrl)
    c &= 0x1f; // Ctrl+P etc., like a terminal
  consoleintr(c);
}

// Handle one event from either device.
static void
event(struct virtio_input_event *e)
{
  if (e->type == EV_ABS && e->code == 0)
    mouse_x = e->value * SCREEN_W / ABS_MAX;
  else if (e->type == EV_ABS && e->code == 1)
    mouse_y = e->value * SCREEN_H / ABS_MAX;
  else if (e->type == EV_KEY && e->code == BTN_LEFT) {
    if (e->value == 1 && console_israw()) { // press, cockpit listening
      send_seq("\033[M");
      send_num(mouse_x);
      send_num(mouse_y);
    }
  } else if (e->type == EV_REL && e->code == REL_WHEEL) {
    if (console_israw()) // wheel up = previous row, down = next row
      send_seq((int)e->value > 0 ? "\033[A" : "\033[B");
  } else if (e->type == EV_KEY) {
    key(e->code, e->value);
  }
}

void
virtio_input_intr(int which)
{
  struct input *d = &dev[which];
  if (!d->present)
    return;
  *R(d, VIRTIO_MMIO_INTERRUPT_ACK) = *R(d, VIRTIO_MMIO_INTERRUPT_STATUS) & 0x3;
  __sync_synchronize();

  // Drain every event the device finished, then recycle its buffer.
  while (d->used_idx != d->used->idx) {
    __sync_synchronize();
    int id = d->used->ring[d->used_idx % NUM].id;
    event(&d->events[id]);
    give(d, id);
    d->used_idx += 1;
  }
  *R(d, VIRTIO_MMIO_QUEUE_NOTIFY) = 0;
}
