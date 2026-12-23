// Minimal QEMU ramfb driver. The device reads pixels directly from guest RAM;
// fw_cfg DMA writes a big-endian display configuration during boot.
#include "types.h"
#include "param.h"
#include "memlayout.h"
#include "riscv.h"
#include "spinlock.h"
#include "proc.h"
#include "defs.h"
#include "ramfb.h"

#define REG8(off) (*(volatile uchar *)(FWCFG + (off)))
#define REG16(off) (*(volatile ushort *)(FWCFG + (off)))
#define REG32(off) (*(volatile uint *)(FWCFG + (off)))
#define FW_CFG_FILE_DIR 0x19
#define DMA_SELECT 8
#define DMA_WRITE 16

struct fw_dma {
  uint control;
  uint length;
  uint64 address;
} __attribute__((packed, aligned(16)));

struct ramfb_config {
  uint64 address;
  uint fourcc;
  uint flags;
  uint width;
  uint height;
  uint stride;
} __attribute__((packed));

static uint pixels[FB_OUT_PIXELS] __attribute__((aligned(4096)));
static uint user_buf[FB_PIXELS]; // 320x200 frame copied from user space
static struct spinlock fb_lock;
static int available;

static uint
be32(uint x)
{
  volatile uchar *p = (volatile uchar *)&x;
  return ((uint)p[0] << 24) | ((uint)p[1] << 16) | ((uint)p[2] << 8) | p[3];
}

static uint64
be64(uint64 x)
{
  return ((uint64)be32((uint)x) << 32) | be32((uint)(x >> 32));
}

static void
select_item(ushort item)
{
  REG16(8) = __builtin_bswap16(item);
}

static void
read_bytes(void *dst, int n)
{
  uchar *p = dst;
  while (n-- > 0)
    *p++ = REG8(0);
}

void
ramfb_init(void)
{
  uint count;
  ushort selector = 0;
  initlock(&fb_lock, "ramfb");
  select_item(FW_CFG_FILE_DIR);
  read_bytes(&count, sizeof(count));
  count = be32(count);
  if (count > 4096)
    return;
  for (uint i = 0; i < count; i++) {
    struct {
      uint size;
      ushort select;
      ushort reserved;
      char name[56];
    } entry;
    read_bytes(&entry, sizeof(entry));
    if (strncmp(entry.name, "etc/ramfb", 56) == 0)
      selector = __builtin_bswap16(entry.select);
  }
  if (!selector) {
    printk("ramfb: no display device (use make qemu-gui)\n");
    return;
  }

  struct ramfb_config config = {
    .address = be64((uint64)pixels),
    .fourcc = be32(0x34325258), // DRM_FORMAT_XRGB8888
    .flags = 0,
    .width = be32(FB_OUT_WIDTH),
    .height = be32(FB_OUT_HEIGHT),
    .stride = be32(FB_OUT_WIDTH * 4),
  };
  struct fw_dma dma __attribute__((aligned(16))) = {
    .control = be32(((uint)selector << 16) | DMA_SELECT | DMA_WRITE),
    .length = be32(sizeof(config)),
    .address = be64((uint64)&config),
  };
  __sync_synchronize();
  uint64 addr = (uint64)&dma;
  REG32(16) = be32((uint)(addr >> 32));
  REG32(20) = be32((uint)addr);
  while (be32(*(volatile uint *)&dma.control) & ~1U)
    ;
  if (be32(dma.control) & 1) {
    printk("ramfb: configuration failed\n");
    return;
  }
  available = 1;
  printk("ramfb: %dx%d ready (logical %dx%d, %dx scale)\n",
         FB_OUT_WIDTH, FB_OUT_HEIGHT, FB_WIDTH, FB_HEIGHT, FB_SCALE);
}

int
ramfb_present(uint64 user_pixels)
{
  struct proc *p = myproc();
  if (!available)
    return -1;
  acquire(&fb_lock);
  int result = copyin(p->pagetable, p->sz, (char *)user_buf, user_pixels,
                      sizeof(user_buf));
  if (result == 0) {
    // Crisp 2x nearest-neighbor upscale into the 640x400 display buffer.
    for (int y = 0; y < FB_HEIGHT; y++) {
      uint *src = &user_buf[y * FB_WIDTH];
      uint *dst0 = &pixels[(y * FB_SCALE) * FB_OUT_WIDTH];
      uint *dst1 = dst0 + FB_OUT_WIDTH;
      for (int x = 0; x < FB_WIDTH; x++) {
        uint c = src[x];
        int dx = x * FB_SCALE;
        dst0[dx] = c;
        dst0[dx + 1] = c;
        dst1[dx] = c;
        dst1[dx + 1] = c;
      }
    }
  }
  release(&fb_lock);
  return result;
}
