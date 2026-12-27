// SPDX-License-Identifier: GPL-2.0-only
/*
 * Freestanding ARM64 I2C touch-controller probe for OnePlus 9 (/dev/i2c-9).
 *
 * Compiles on any x86_64 Linux machine without an Android NDK or sysroot:
 *   clang --target=aarch64-linux-gnu -O2 -nostdlib -fno-stack-protector \
 *         -static -fuse-ld=lld -o i2c_probe tools/i2c_probe.c
 *
 * Run as root on the device (with the screen awake so TP power rails are on):
 *   adb push i2c_probe /data/local/tmp/
 *   adb root
 *   adb shell "chmod 755 /data/local/tmp/i2c_probe && input keyevent KEYCODE_WAKEUP && sleep 0.3 && /data/local/tmp/i2c_probe"
 *
 * Key registers on Samsung S6SY7xx (0x48):
 *   0x21 : Firmware integrity (0x80 = OK)
 *   0x22 : Device / IC ASCII tag (e.g. "SE7q" = S6SY771)
 *   0x23 : Panel info: max_x(be16), max_y(be16), lcd_w(be16), lcd_h(be16), tx, rx, ..., model ASCII (e.g. "N981")
 *   0x52 : 3-byte hardware device ID
 *   0x55 : Boot status (0x20 = application mode, 0x10 = bootloader)
 *   0xa3 : Firmware version
 *   0xa4 : Config version
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
typedef unsigned long u64;
typedef long s64;

struct i2c_msg {
	u16 addr;
	u16 flags;
	u16 len;
	u8 *buf;
};

struct i2c_rdwr_ioctl_data {
	struct i2c_msg *msgs;
	u32 nmsgs;
};

static inline s64 sys3(long n, s64 a, s64 b, s64 c)
{
	register long x8 __asm__("x8") = n;
	register s64 x0 __asm__("x0") = a;
	register s64 x1 __asm__("x1") = b;
	register s64 x2 __asm__("x2") = c;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
	return x0;
}

static inline s64 sys4(long n, s64 a, s64 b, s64 c, s64 d)
{
	register long x8 __asm__("x8") = n;
	register s64 x0 __asm__("x0") = a;
	register s64 x1 __asm__("x1") = b;
	register s64 x2 __asm__("x2") = c;
	register s64 x3 __asm__("x3") = d;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
	return x0;
}

static void puts_s(const char *s)
{
	u64 l = 0;
	while (s[l])
		l++;
	sys3(64 /* write */, 1, (s64)s, l);
}

static void put_hex(u8 v)
{
	const char *h = "0123456789abcdef";
	char b[3] = { h[v >> 4], h[v & 0xf], ' ' };
	sys3(64 /* write */, 1, (s64)b, 3);
}

static void dump_reg(int fd, u16 addr, u8 reg, u16 rlen)
{
	u8 rbuf[32];
	for (int i = 0; i < 32; i++)
		rbuf[i] = 0;

	struct i2c_msg msgs[2] = {
		{ .addr = addr, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = addr, .flags = 1 /* I2C_M_RD */, .len = rlen, .buf = rbuf }
	};
	struct i2c_rdwr_ioctl_data io = { .msgs = msgs, .nmsgs = 2 };
	s64 rc = sys3(29 /* ioctl */, fd, 0x0707 /* I2C_RDWR */, (s64)&io);

	puts_s("addr ");
	put_hex((u8)addr);
	puts_s("reg ");
	put_hex(reg);
	if (rc < 0) {
		puts_s("ERR\n");
		return;
	}
	puts_s(": ");
	for (int i = 0; i < rlen; i++)
		put_hex(rbuf[i]);
	puts_s("\n");
}

void _start(void)
{
	int fd = (int)sys4(56 /* openat */, -100, (s64)"/dev/i2c-9", 2 /* O_RDWR */, 0);
	if (fd < 0) {
		puts_s("open /dev/i2c-9 failed (run as root with screen awake)\n");
		sys3(93 /* exit */, 1, 0, 0);
	}

	/* Probe Samsung S6SY7xx at 0x48 */
	u8 regs[]  = { 0x21, 0x22, 0x23, 0x30, 0x52, 0x55, 0xa3, 0xa4, 0xa5, 0xaf };
	u16 lens[] = {    2,   16,   16,    4,    4,    2,    8,    8,    8,    8 };
	for (int i = 0; i < 10; i++)
		dump_reg(fd, 0x48, regs[i], lens[i]);

	/* Also check alternate DT nodes on i2c-9: Focaltech (0x38) and ST (0x49) */
	dump_reg(fd, 0x38, 0xa3, 4);
	dump_reg(fd, 0x49, 0xa3, 4);

	sys3(93 /* exit */, 0, 0, 0);
}
