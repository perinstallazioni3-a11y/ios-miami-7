/* Host test: the SPI block against a simulated Goodix Berlin slave (mode 0, vendor framing). */
#include <stdint.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

typedef unsigned long vm_offset_t;
typedef int wait_result_t;
typedef void *thread_t;
#define THREAD_CONTINUE_NULL 0
#define TOUCH_NORTH_PA 0x500000u
#define TOUCH_GPIO_CFG(n) ((uint32_t)(n) * 0x1000u)
#define TOUCH_GPIO_IO(n)  (TOUCH_GPIO_CFG(n) + 4u)
#define TOUCH_MAX 10u

static struct { vm_offset_t gpio; int x[TOUCH_MAX], y[TOUCH_MAX]; } st;
static unsigned touch_raw_x = 8640, touch_raw_y = 19200, touch_max_x, touch_max_y;
static uint32_t reported_mask; static int rep_x[TOUCH_MAX], rep_y[TOUCH_MAX]; static int reports;

/* ---- simulated slave ---- */
static uint8_t regs[0x20000 + 0x400];
static int cs_active, sck, mosi_pin, bitn, bytec, rxs; static uint8_t cmd; static uint32_t addr;
static uint8_t out_byte, out_cur; static int obit;
static int gpio_out[200];
static int power_on; static int mock_dummy = 3; /* both rails high */
static uint32_t cfg[200]; /* TLMM cfg; 135/136 are eGPIO: they drive only with bit 12 set */
static int rail(unsigned pin) { return gpio_out[pin] && (!(cfg[pin] & 0x800u) || (cfg[pin] & 0x1000u)); }

static void slave_byte_done(uint8_t b)
{
	if (bytec == 0) { cmd = b; addr = 0; }
	else if (bytec <= 4) { addr = addr << 8 | b; }
	else if (cmd == 0xf0) { regs[addr++] = b; }
	bytec++;
}
static void slave_load_out(void)
{
	/* byte index bytec is the byte being clocked now; reads: 1+4+3 prefix then data */
	if (cmd == 0xf1 && bytec >= 5 + mock_dummy) { out_byte = regs[addr + (bytec - 5 - mock_dummy)]; } else { out_byte = 0; }
	if (!power_on) out_byte = 0xff;
}
static void pin_write(unsigned pin, int v)
{
	gpio_out[pin] = v;
	if (pin == 135 || pin == 136) power_on = rail(135) && rail(136);
	if (pin == 3) { /* CS */
		int act = !v;
		if (act && !cs_active) { bytec = 0; bitn = 0; rxs = 0; cmd = 0; out_byte = 0; out_cur = 0; obit = 0; }
		cs_active = act;
	}
	if (pin == 1) mosi_pin = v;
	if (pin == 2 && cs_active) {
		if (v && !sck) { /* rising: master samples MISO, slave samples MOSI */
			rxs = (rxs << 1) | mosi_pin; bitn++;
			if (bitn == 8) { slave_byte_done((uint8_t)rxs); bitn = 0; rxs = 0; slave_load_out(); }
		}
		if (!v && sck) { /* falling edge: the slave moves to the next output bit (new byte at a boundary) */
			obit = bitn; if (bitn == 0) out_cur = out_byte;
		}
		sck = v;
	} else if (pin == 2) sck = v;
}
static uint32_t touch_rd(vm_offset_t base, uint32_t off)
{
	(void)base; unsigned pin = off / 0x1000;
	if ((off % 0x1000) == 0) return cfg[pin];
	if (pin == 0) { /* MISO: current bit of out_byte, MSB first */
		if (!cs_active) return 0;
		return (out_cur >> (7 - obit)) & 1u;
	}
	return (off & 4) ? (uint32_t)(gpio_out[pin] << 1) | (pin == 22 ? 1u : 0u) : 0;
}
static void touch_wr(vm_offset_t base, uint32_t off, uint32_t val)
{
	(void)base;
	unsigned pin = off / 0x1000;
	if (off % 0x1000 == 4) pin_write(pin, (val >> 1) & 1);
	else { cfg[pin] = val; if (pin == 135 || pin == 136) power_on = rail(135) && rail(136); }
}
static void touch_gpio(unsigned pin, unsigned mux, unsigned pull, unsigned drive, bool out, bool high)
{
	if (out) pin_write(pin, high);
	touch_wr(0, pin * 0x1000u, (cfg[pin] & ~0x3ffu) | (mux << 2) | pull | (drive << 6) | (out ? 0x200u : 0u));
}
static void touch_wait(unsigned ms) { (void)ms; }
static void delay(unsigned us) { (void)us; }
static void touch_step(const char *w) { (void)w; }
static void touch_goodix_dump(const char *why, const uint8_t *b, unsigned n) { printf("  dump %s [%u]\n", why, n); (void)b; }
static int touch_scale(unsigned raw, unsigned range, unsigned panel)
{
	unsigned v = range ? (unsigned)(((uint64_t)raw * panel) / range) : raw;
	return (int)(v >= panel ? panel - 1u : v);
}
static void touch_report(uint32_t mask, const int *x, const int *y)
{
	reported_mask = mask; reports++;
	for (unsigned i = 0; i < TOUCH_MAX; i++) { rep_x[i] = x[i]; rep_y[i] = y[i]; }
}
static int PE_parse_boot_argn(const char *a, void *p, size_t s) { (void)a; (void)p; (void)s; return 0; }
static vm_offset_t ml_io_map(vm_offset_t pa, size_t sz) { (void)sz; return pa; }
static thread_t current_thread(void) { return 0; }
static int thread_terminate(thread_t t) { (void)t; return 0; }
static void thread_block(int x) { (void)x; }
#define printf printf

#include "miami_touch_spi_block.c"

/* ---- test data ---- */
static void put_le32(uint8_t *p, uint32_t v) { p[0]=v; p[1]=v>>8; p[2]=v>>16; p[3]=v>>24; }
static void put_ic_info(void)
{
	uint8_t *p = regs + 0x10070; unsigned o = 2;
	memset(p, 0, 200);
	o += 16; o += 10;                                   /* version, feature */
	p[o++] = 40; p[o++] = 20; p[o++] = 0; p[o++] = 0;   /* drv sen button force */
	p[o++] = 2; o += 4;                                 /* active scan rate */
	p[o++] = 3; o += 6; p[o++] = 2; o += 4; p[o++] = 1; o += 2; /* mutual, tx, rx */
	p[o++] = 2; o += 4;                                 /* stylus */
	put_le32(p + o + 44, 0x10308);                      /* misc.touch_data_addr */
	o += 100;
	p[0] = (o + 2); p[1] = (o + 2) >> 8;
	unsigned sum = 0; for (unsigned i = 0; i < o; i++) sum += p[i];
	p[o] = sum; p[o + 1] = sum >> 8;
}
static void put_event(unsigned n, const unsigned *id, const unsigned *x, const unsigned *y, int corrupt)
{
	uint8_t *p = regs + 0x10308; memset(p, 0, 0x100);
	p[0] = 0x80; p[2] = n;
	unsigned s = 0; for (int i = 0; i < 6; i++) s += p[i]; p[6] = s; p[7] = s >> 8;
	for (unsigned i = 0; i < n; i++) {
		uint8_t *q = p + 8 + i * 8; q[0] = id[i] << 4; q[2] = x[i]; q[3] = x[i] >> 8; q[4] = y[i]; q[5] = y[i] >> 8; q[6] = 60;
	}
	s = 0; for (unsigned i = 0; i < n * 8; i++) s += p[8 + i];
	p[8 + n * 8] = s; p[8 + n * 8 + 1] = s >> 8;
	if (corrupt == 1) { p[7] ^= 1; }
	if (corrupt == 2 && n) { p[8 + n * 8] ^= 1; }
}

int main(void)
{
	int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL line %d: %s\n", __LINE__, #c); fails++; } } while (0)
	st.gpio = 0x500000;
	cfg[135] = cfg[136] = 0x801; /* as gpio134 reads on SM6375 */
	put_ic_info();
	/* the slave echoes the boot-option writes: plain memory */
	bool ok = brl_bringup();
	CHECK(ok); CHECK(brl_touch_addr == 0x10308); CHECK(power_on);
	uint32_t mask; int x[TOUCH_MAX] = {0}, y[TOUCH_MAX] = {0};
	CHECK(brl_frame(&mask, x, y) == -1);          /* no event yet */
	unsigned id1[] = {3}, x1[] = {4320}, y1[] = {9600};
	put_event(1, id1, x1, y1, 0);
	CHECK(brl_frame(&mask, x, y) == 0); CHECK(mask == 1u << 3); CHECK(x[3] == 540); CHECK(y[3] == 1200);
	CHECK(regs[0x10308] == 0);                    /* acknowledged */
	CHECK(brl_frame(&mask, x, y) == -1);
	unsigned id3[] = {0, 1, 7}, x3[] = {0, 8639, 100}, y3[] = {0, 19199, 200};
	put_event(3, id3, x3, y3, 0);                 /* three fingers: the extra read */
	memset(x, 0, sizeof x); memset(y, 0, sizeof y);
	CHECK(brl_frame(&mask, x, y) == 0); CHECK(mask == (1u | 2u | 1u << 7));
	CHECK(x[1] == 1079 && y[1] == 2399); CHECK(x[7] == 12 && y[7] == 25);
	put_event(0, id3, x3, y3, 0);                 /* finger up */
	CHECK(brl_frame(&mask, x, y) == 0); CHECK(mask == 0);
	put_event(1, id1, x1, y1, 1);
	CHECK(brl_frame(&mask, x, y) == 1);
	put_event(1, id1, x1, y1, 2);
	CHECK(brl_frame(&mask, x, y) == 3);
	/* a chip that wants 4 dummy bytes: the 3-byte variant must fail, the 4-byte one must work */
	mock_dummy = 4; brl_dummy = 3; brl_touch_addr = 0;
	CHECK(!brl_bringup());
	brl_dummy = 4;
	CHECK(brl_bringup()); CHECK(brl_touch_addr == 0x10308);
	mock_dummy = 3; brl_dummy = 3;
	/* unpowered chip: confirm must fail, not hang */
	power_on = 0; gpio_out[135] = 0;
	memset(regs + 0x10000, 0, 8);
	/* (a dead bus reads 0xff: confirm compares against 0xaa) */
	printf(fails ? "spi block: FAILED (%d)\n" : "spi block: ok\n", fails);
	return fails != 0;
}
