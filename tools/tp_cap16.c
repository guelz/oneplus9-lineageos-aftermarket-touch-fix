// SPDX-License-Identifier: GPL-2.0-only
/*
 * Freestanding ARM64 16-byte raw touch packet logger for Samsung S6SY7xx (0x48, cmd 0x60).
 *
 * Compiles without an Android NDK or sysroot:
 *   clang --target=aarch64-linux-gnu -O2 -nostdlib -fno-stack-protector \
 *         -static -fuse-ld=lld -o tp_cap16 tools/tp_cap16.c
 *
 * Usage (temporarily pause the kernel IRQ so it does not issue CLEAR_EVENT_STACK):
 *   adb push tp_cap16 /data/local/tmp/
 *   adb root
 *   adb shell '
 *     chmod 755 /data/local/tmp/tp_cap16
 *     input keyevent KEYCODE_WAKEUP
 *     echo 0 > /proc/touchpanel/irq_depth
 *     timeout 15 /data/local/tmp/tp_cap16 > /data/local/tmp/cap16.log
 *     echo 1 > /proc/touchpanel/irq_depth
 *   '
 *   # Trace all 4 edges of the screen during those 15 seconds, then inspect:
 *   #   u16 X = byte[1] | (byte[2] << 8)
 *   #   u16 Y = byte[3] | (byte[4] << 8)
 */

typedef unsigned char u8;
typedef unsigned short u16;
typedef unsigned int u32;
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

struct timespec {
	s64 tv_sec;
	s64 tv_nsec;
};

static inline s64 sys2(long n, s64 a, s64 b)
{
	register long x8 __asm__("x8") = n;
	register s64 x0 __asm__("x0") = a, x1 __asm__("x1") = b;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1) : "memory");
	return x0;
}

static inline s64 sys3(long n, s64 a, s64 b, s64 c)
{
	register long x8 __asm__("x8") = n;
	register s64 x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2) : "memory");
	return x0;
}

static inline s64 sys4(long n, s64 a, s64 b, s64 c, s64 d)
{
	register long x8 __asm__("x8") = n;
	register s64 x0 __asm__("x0") = a, x1 __asm__("x1") = b, x2 __asm__("x2") = c, x3 __asm__("x3") = d;
	__asm__ volatile("svc #0" : "+r"(x0) : "r"(x8), "r"(x1), "r"(x2), "r"(x3) : "memory");
	return x0;
}

static void out_line(int outfd, const u8 *b)
{
	const char *h = "0123456789abcdef";
	char line[16 * 3 + 2];
	int p = 0;
	for (int i = 0; i < 16; i++) {
		line[p++] = h[b[i] >> 4];
		line[p++] = h[b[i] & 0xf];
		line[p++] = (i == 15) ? '\n' : ' ';
	}
	sys3(64 /* write */, outfd, (s64)line, p);
}

void _start(void)
{
	int fd = (int)sys4(56 /* openat */, -100, (s64)"/dev/i2c-9", 2 /* O_RDWR */, 0);
	if (fd < 0)
		sys3(93 /* exit */, 1, 0, 0);

	u8 reg = 0x60; /* SEC_READ_ONE_EVENT */
	u8 rbuf[16], prev[16];
	for (int i = 0; i < 16; i++)
		prev[i] = 0xff;

	struct i2c_msg msgs[2] = {
		{ .addr = 0x48, .flags = 0, .len = 1, .buf = &reg },
		{ .addr = 0x48, .flags = 1 /* I2C_M_RD */, .len = 16, .buf = rbuf }
	};
	struct i2c_rdwr_ioctl_data io = { .msgs = msgs, .nmsgs = 2 };
	struct timespec ts = { .tv_sec = 0, .tv_nsec = 2500000 }; /* 2.5 ms */
	int same_cnt = 0;

	for (int iter = 0; iter < 48000; iter++) {
		for (int i = 0; i < 16; i++)
			rbuf[i] = 0;
		if (sys3(29 /* ioctl */, fd, 0x0707 /* I2C_RDWR */, (s64)&io) >= 0 && rbuf[0] != 0x00) {
			int diff = 0;
			for (int i = 0; i < 16; i++)
				if (rbuf[i] != prev[i])
					diff = 1;
			if (diff || same_cnt < 2) {
				out_line(1, rbuf);
				for (int i = 0; i < 16; i++)
					prev[i] = rbuf[i];
				same_cnt = diff ? 0 : (same_cnt + 1);
			}
		}
		sys2(101 /* nanosleep */, (s64)&ts, 0);
	}
	sys3(93 /* exit */, 0, 0, 0);
}
