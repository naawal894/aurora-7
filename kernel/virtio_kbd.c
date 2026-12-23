//
// Aurora-7: tiny driver for QEMU's virtio keyboard.
// Keys typed into the QEMU graphics window are turned into ASCII and fed to
// consoleintr(), exactly as if they had arrived on the serial UART.
// So the cockpit UI can be driven without clicking back to the terminal.
//
// qemu ... -device virtio-keyboard-device,bus=virtio-mmio-bus.1
//

#include "types.h"
#include "riscv.h"
#include "defs.h"
#include "param.h"
#include "memlayout.h"
#include "virtio.h"

#define R(r) ((volatile uint32 *)(VIRTIO1 + (r)))

#define VIRTIO_ID_INPUT 18 // virtio device type for keyboards/mice
#define EV_KEY 1           // Linux input event type for key changes

// One input event, written by the device (virtio spec 5.8.6).
struct virtio_input_event {
  uint16 type;  // EV_KEY for key press/release
  uint16 code;  // Linux keycode (KEY_A = 30, ...)
  uint32 value; // 1 = press, 2 = auto-repeat, 0 = release
};

static struct virtq_desc *desc;
static struct virtq_avail *avail;
static struct virtq_used *used;
static struct virtio_input_event events[NUM]; // one buffer per descriptor
static uint16 used_idx;
static int present, shift, ctrl;

// Linux keycode -> ASCII, index = keycode (0..57). 0 = ignored.
static char normal[] = "\0\033" "1234567890-=\b\t" "qwertyuiop[]\r\0"
                       "asdfghjkl;'`\0\\" "zxcvbnm,./\0*\0 ";
static char shifted[] = "\0\033" "!@#$%^&*()_+\b\t" "QWERTYUIOP{}\r\0"
                        "ASDFGHJKL:\"~\0|" "ZXCVBNM<>?\0*\0 ";

// Hand descriptor i back to the device so it can fill in the next event.
static void
give(int i)
{
  avail->ring[avail->idx % NUM] = i;
  __sync_synchronize();
  avail->idx += 1;
}

void
virtio_kbd_init(void)
{
  // Optional device: only present under `make qemu-gui`.
  if (*R(VIRTIO_MMIO_MAGIC_VALUE) != 0x74726976 ||
      *R(VIRTIO_MMIO_VERSION) != 2 ||
      *R(VIRTIO_MMIO_DEVICE_ID) != VIRTIO_ID_INPUT)
    return;

  // Same handshake as virtio_disk_init(), but we ask for no features.
  uint32 status = 0;
  *R(VIRTIO_MMIO_STATUS) = status;
  status |= VIRTIO_CONFIG_S_ACKNOWLEDGE | VIRTIO_CONFIG_S_DRIVER;
  *R(VIRTIO_MMIO_STATUS) = status;
  *R(VIRTIO_MMIO_DRIVER_FEATURES) = 0;
  status |= VIRTIO_CONFIG_S_FEATURES_OK;
  *R(VIRTIO_MMIO_STATUS) = status;
  if (!(*R(VIRTIO_MMIO_STATUS) & VIRTIO_CONFIG_S_FEATURES_OK))
    return;

  // Queue 0 is the "eventq": device -> driver key events.
  *R(VIRTIO_MMIO_QUEUE_SEL) = 0;
  if (*R(VIRTIO_MMIO_QUEUE_NUM_MAX) < NUM)
    return;
  desc = kalloc();
  avail = kalloc();
  used = kalloc();
  if (!desc || !avail || !used)
    panic("virtio kbd kalloc");
  memset(desc, 0, PGSIZE);
  memset(avail, 0, PGSIZE);
  memset(used, 0, PGSIZE);

  *R(VIRTIO_MMIO_QUEUE_NUM) = NUM;
  *R(VIRTIO_MMIO_QUEUE_DESC_LOW) = (uint64)desc;
  *R(VIRTIO_MMIO_QUEUE_DESC_HIGH) = (uint64)desc >> 32;
  *R(VIRTIO_MMIO_DRIVER_DESC_LOW) = (uint64)avail;
  *R(VIRTIO_MMIO_DRIVER_DESC_HIGH) = (uint64)avail >> 32;
  *R(VIRTIO_MMIO_DEVICE_DESC_LOW) = (uint64)used;
  *R(VIRTIO_MMIO_DEVICE_DESC_HIGH) = (uint64)used >> 32;
  *R(VIRTIO_MMIO_QUEUE_READY) = 1;

  // Pre-post NUM empty event buffers for the device to write into.
  for (int i = 0; i < NUM; i++) {
    desc[i].addr = (uint64)&events[i];
    desc[i].len = sizeof(struct virtio_input_event);
    desc[i].flags = VRING_DESC_F_WRITE;
    give(i);
  }

  status |= VIRTIO_CONFIG_S_DRIVER_OK;
  *R(VIRTIO_MMIO_STATUS) = status;
  *R(VIRTIO_MMIO_QUEUE_NOTIFY) = 0;
  present = 1;
}

// Translate one key event into console bytes.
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
  char arrow = code == 103 ? 'A' : code == 108 ? 'B'
             : code == 106 ? 'C' : code == 105 ? 'D' : 0;
  if (arrow) {
    consoleintr('\033');
    consoleintr('[');
    consoleintr(arrow);
    return;
  }

  if (code >= sizeof(normal) - 1)
    return;
  int c = shift ? shifted[code] : normal[code];
  if (c == 0)
    return;
  if (ctrl)
    c &= 0x1f; // Ctrl+P etc., like a terminal
  consoleintr(c);
}

void
virtio_kbd_intr(void)
{
  if (!present)
    return;
  *R(VIRTIO_MMIO_INTERRUPT_ACK) = *R(VIRTIO_MMIO_INTERRUPT_STATUS) & 0x3;
  __sync_synchronize();

  // Drain every event the device finished, then recycle its buffer.
  while (used_idx != used->idx) {
    __sync_synchronize();
    int id = used->ring[used_idx % NUM].id;
    if (events[id].type == EV_KEY)
      key(events[id].code, events[id].value);
    give(id);
    used_idx += 1;
  }
  *R(VIRTIO_MMIO_QUEUE_NOTIFY) = 0;
}
