#define FB_WIDTH 320
#define FB_HEIGHT 200
#define FB_PIXELS (FB_WIDTH * FB_HEIGHT)

// Display output is scaled 2x in the kernel so the QEMU window opens at
// 640x400 while user space still draws and copies a compact 320x200 frame.
#define FB_SCALE 2
#define FB_OUT_WIDTH (FB_WIDTH * FB_SCALE)
#define FB_OUT_HEIGHT (FB_HEIGHT * FB_SCALE)
#define FB_OUT_PIXELS (FB_OUT_WIDTH * FB_OUT_HEIGHT)
