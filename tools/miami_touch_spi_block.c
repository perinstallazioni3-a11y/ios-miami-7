/*
 * ---- miami (Motorola Edge 30 Neo): Goodix Berlin D (GT9916S) over bit-banged SPI ----
 * Boot-arg veuxtouchspi=1. The IC sits on QUP SE0 (gpio0 MISO, gpio1 MOSI, gpio2 CLK, gpio3 CS); the pins are
 * driven as plain GPIOs from the TLMM, mode 0. Reset gpio21, interrupt gpio22 (not used: the event register
 * is polled), avdd gpio136 and iovdd gpio135 are regulator enables. Protocol from Motorola's goodix_berlin_mmi:
 *   read  = 0xF1, addr (4 bytes BE), 3 dummy bytes, then the data
 *   write = 0xF0, addr (4 bytes BE), then the data
 * The touch event address comes from the IC info block at 0x10070 (misc.touch_data_addr).
 */
#define BRL_MISO        0u
#define BRL_MOSI        1u
#define BRL_SCK         2u
#define BRL_CS          3u
#define BRL_RST         21u
#define BRL_INT         22u
#define BRL_IOVDD       135u
#define BRL_AVDD        136u
#define BRL_BOOT_ADDR   0x10000u
#define BRL_ICINFO_ADDR 0x10070u
#define BRL_CONFIRM     0xaau
#define BRL_HEAD        8u
#define BRL_POINT       8u
#define BRL_PRE         (BRL_HEAD + 2u * BRL_POINT + 2u)
#define BRL_ICINFO_MAX  1024u
#define BRL_GPIO_SPAN   0x90000u /* TLMM window up to gpio 143 */
#define BRL_EGPIO_PRESENT 0x800u  /* TLMM cfg bit 11: pin shared with the low-power island */
#define BRL_EGPIO_ENABLE  0x1000u /* TLMM cfg bit 12: the AP owns the pin */

static unsigned brl_dly_us;     /* veuxtouchspius: extra delay per half clock */
static int brl_dly_arg;
static uint32_t brl_touch_addr;
static unsigned brl_dummy = 3;      /* dummy bytes between address and data on reads */
static uint8_t brl_last_head[BRL_HEAD];
static unsigned brl_frames, brl_events, brl_bad;

static void
brl_pin(unsigned pin, bool hi)
{
	touch_wr(st.gpio, TOUCH_GPIO_IO(pin), hi ? 2u : 0u);
}

static void
brl_dly(void)
{
	if (brl_dly_us) {
		delay(brl_dly_us);
	}
}

/* One byte, MSB first, mode 0: data set while the clock is low, sampled while it is high. */
static uint8_t
brl_byte(uint8_t out)
{
	uint8_t in = 0;
	for (int i = 7; i >= 0; --i) {
		brl_pin(BRL_MOSI, ((out >> i) & 1) != 0);
		brl_dly();
		brl_pin(BRL_SCK, true);
		brl_dly();
		in = (uint8_t)((in << 1) | (touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_MISO)) & 1u));
		brl_pin(BRL_SCK, false);
	}
	return in;
}

static void
brl_cs(bool active)
{
	brl_pin(BRL_CS, !active);
	delay(2);
}

static void
brl_read(uint32_t addr, uint8_t *buf, unsigned len)
{
	brl_cs(true);
	(void)brl_byte(0xf1);
	for (int s = 24; s >= 0; s -= 8) {
		(void)brl_byte((uint8_t)(addr >> s));
	}
	for (unsigned i = 0; i < brl_dummy; ++i) {
		(void)brl_byte(0xff);
	}
	for (unsigned i = 0; i < len; ++i) {
		buf[i] = brl_byte(0xff);
	}
	brl_cs(false);
}

static void
brl_write(uint32_t addr, const uint8_t *buf, unsigned len)
{
	brl_cs(true);
	(void)brl_byte(0xf0);
	for (int s = 24; s >= 0; s -= 8) {
		(void)brl_byte((uint8_t)(addr >> s));
	}
	for (unsigned i = 0; i < len; ++i) {
		(void)brl_byte(buf[i]);
	}
	brl_cs(false);
}

static uint32_t
brl_le32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static unsigned
brl_le16(const uint8_t *p)
{
	return (unsigned)p[0] | (unsigned)p[1] << 8;
}

/* Goodix "U8 LE" check: the 16-bit sum of all bytes but the last two equals those two bytes. */
static bool
brl_sum_ok(const uint8_t *buf, unsigned len)
{
	if (len < 2) {
		return false;
	}
	uint32_t sum = 0;
	for (unsigned i = 0; i + 2 < len; ++i) {
		sum += buf[i];
	}
	return (sum & 0xffffu) == brl_le16(buf + len - 2);
}

/* touch_data_addr out of the IC info block (layout of convert_ic_info in the vendor driver). */
static bool
brl_icinfo_addr(const uint8_t *d, unsigned len, uint32_t *addr)
{
	unsigned o = 2u + 16u + 10u; /* length, version, feature */
	if (o + 5u > len) {
		return false;
	}
	o += 4u;                      /* drv, sen, button, force */
	unsigned n = d[o++];          /* active scan rate */
	if (n > 5u) {
		return false;
	}
	o += n * 2u;
	for (unsigned k = 0; k < 3u; ++k) { /* mutual, self tx, self rx */
		if (o >= len) {
			return false;
		}
		n = d[o++];
		if (n > 5u) {
			return false;
		}
		o += n * 2u;
	}
	if (o >= len) {
		return false;
	}
	n = d[o++];                   /* stylus */
	if (n > 8u) {
		return false;
	}
	o += n * 2u;
	if (o + 48u > len) {
		return false;
	}
	*addr = brl_le32(d + o + 44u); /* misc.touch_data_addr */
	return true;
}

static void
brl_hex(const char *what, const uint8_t *buf, unsigned len)
{
	char line[3 * 32 + 1];
	unsigned n = len > 32 ? 32 : len;
	for (unsigned j = 0; j < n; ++j) {
		(void)snprintf(line + j * 3u, 4, "%02x ", buf[j]);
	}
	line[n * 3u] = 0;
	printf("VEUX TOUCH: spi %s [%u]: %s\n", what, len, line);
}

/* Returns 0, or a positive code for a bad frame; fills the contact list. */
static int
brl_frame(uint32_t *mask, int *x, int *y)
{
	uint8_t buf[BRL_HEAD + TOUCH_MAX * BRL_POINT + 2];
	uint8_t zero = 0;
	*mask = 0;
	brl_read(brl_touch_addr, buf, BRL_PRE);
	memcpy(brl_last_head, buf, BRL_HEAD);
	if (!(buf[0] & 0xe0u)) {
		return -1; /* nothing new */
	}
	brl_frames++;
	if (!brl_sum_ok(buf, BRL_HEAD)) {
		brl_bad++;
		touch_goodix_dump("spi bad head sum", buf, BRL_HEAD);
		return 1;
	}
	if (!(buf[0] & 0x80u)) { /* request or gesture event: nothing to report, release the line */
		touch_goodix_dump("spi event", buf, BRL_HEAD);
		brl_write(brl_touch_addr, &zero, 1);
		return 0;
	}
	brl_events++;
	unsigned n = buf[2] & 15u;
	if (n > TOUCH_MAX) {
		touch_goodix_dump("spi bad count", buf, BRL_HEAD);
		brl_write(brl_touch_addr, &zero, 1);
		return 2;
	}
	if (n > 2u) {
		brl_read(brl_touch_addr + BRL_PRE, buf + BRL_PRE, (n - 2u) * BRL_POINT);
	}
	if (n && !brl_sum_ok(buf + BRL_HEAD, n * BRL_POINT + 2u)) {
		touch_goodix_dump("spi bad point sum", buf, BRL_HEAD + n * BRL_POINT + 2u);
		brl_write(brl_touch_addr, &zero, 1);
		return 3;
	}
	for (unsigned i = 0; i < n; ++i) {
		const uint8_t *p = buf + BRL_HEAD + i * BRL_POINT;
		unsigned id = p[0] >> 4, type = p[0] & 15u;
		if (type == 1u || type == 3u) { /* stylus */
			continue;
		}
		if (id >= TOUCH_MAX) {
			touch_goodix_dump("spi bad id", buf, BRL_HEAD + n * BRL_POINT + 2u);
			brl_write(brl_touch_addr, &zero, 1);
			return 4;
		}
		unsigned px = brl_le16(p + 2), py = brl_le16(p + 4);
		if (px > touch_max_x || py > touch_max_y) {
			touch_max_x = px > touch_max_x ? px : touch_max_x;
			touch_max_y = py > touch_max_y ? py : touch_max_y;
			printf("VEUX TOUCH: spi raw max x=%u y=%u (range %ux%u)\n",
			    touch_max_x, touch_max_y, touch_raw_x, touch_raw_y);
			touch_goodix_dump("spi new max", buf, BRL_HEAD + n * BRL_POINT + 2u);
		}
		*mask |= 1u << id;
		x[id] = touch_scale(px, touch_raw_x, 1080);
		y[id] = touch_scale(py, touch_raw_y, 2400);
	}
	brl_write(brl_touch_addr, &zero, 1); /* tell the IC the frame was taken */
	return 0;
}

/*
 * An eGPIO pin ignores the AP until bit 12 is set (seen on SM6375 gpio134, patch 0020). The touch
 * rails sit next to it (135, 136), so claim every touch pin that has the feature before using it.
 */
static void
brl_claim(unsigned pin)
{
	uint32_t cfg = touch_rd(st.gpio, TOUCH_GPIO_CFG(pin));
	if ((cfg & BRL_EGPIO_PRESENT) && !(cfg & BRL_EGPIO_ENABLE)) {
		touch_wr(st.gpio, TOUCH_GPIO_CFG(pin), cfg | BRL_EGPIO_ENABLE);
	}
	static uint32_t logged[5];
	if (!(logged[pin / 32u] & (1u << (pin % 32u)))) {
		logged[pin / 32u] |= 1u << (pin % 32u);
		printf("VEUX TOUCH: spi gpio%u cfg %#x -> %#x\n", pin, cfg,
		    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_CFG(pin)));
	}
}

/* Power, reset and identify the IC. Returns true when the event address is known. */
static bool
brl_bringup(void)
{
	uint8_t tx[8], rx[8] = {0}, info[BRL_ICINFO_MAX];
	bool ok = false;
	static const uint8_t pins[] = { BRL_MISO, BRL_MOSI, BRL_SCK, BRL_CS, BRL_RST, BRL_INT, BRL_IOVDD, BRL_AVDD };
	for (unsigned i = 0; i < sizeof(pins); ++i) {
		brl_claim(pins[i]);
	}
	touch_gpio(BRL_CS, 0, 0, 3, true, true);    /* CS idle high */
	touch_gpio(BRL_SCK, 0, 0, 3, true, false);  /* clock idle low */
	touch_gpio(BRL_MOSI, 0, 0, 3, true, false);
	touch_gpio(BRL_MISO, 0, 1, 0, false, false); /* input, pull-down */
	touch_gpio(BRL_INT, 0, 3, 3, false, false); /* interrupt input, pull-up */
	touch_gpio(BRL_RST, 0, 3, 3, true, false);  /* hold the IC in reset while the rails come up */
	touch_gpio(BRL_IOVDD, 0, 0, 0, true, false); /* start from a powered-off IC */
	touch_gpio(BRL_AVDD, 0, 0, 0, true, false);
	touch_wait(50);
	/* brl_power_on in Motorola's goodix_brl_hw.c: iovdd, 3 ms, avdd, 15 ms, reset high, 4 ms */
	brl_pin(BRL_IOVDD, true);
	touch_wait(3);
	brl_pin(BRL_AVDD, true);
	touch_wait(15);
	brl_pin(BRL_RST, true);
	touch_wait(10);
	printf("VEUX TOUCH: spi rails cfg135=%#x io135=%#x cfg136=%#x io136=%#x\n",
	    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_CFG(BRL_IOVDD)), (unsigned)touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_IOVDD)),
	    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_CFG(BRL_AVDD)), (unsigned)touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_AVDD)));
	printf("VEUX TOUCH: spi pins miso=%u int=%u rst=%u after reset\n",
	    (unsigned)(touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_MISO)) & 1u),
	    (unsigned)(touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_INT)) & 1u),
	    (unsigned)((touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_RST)) >> 1) & 1u));
	for (unsigned t = 0; t < 3u && !ok; ++t) {
		memset(tx, BRL_CONFIRM, sizeof(tx));
		brl_write(BRL_BOOT_ADDR, tx, sizeof(tx));
		brl_read(BRL_BOOT_ADDR, rx, sizeof(rx));
		ok = !memcmp(tx, rx, sizeof(tx));
		if (!ok) {
			brl_hex("device confirm failed, read back", rx, sizeof(rx));
			touch_wait(5);
		}
	}
	printf("VEUX TOUCH: spi device confirm %s\n", ok ? "ok" : "FAILED");
	if (!ok) {
		return false;
	}
	touch_wait(100);
	uint8_t lb[2] = {0};
	unsigned len = 0;
	for (unsigned t = 0; t < 3u; ++t) {
		brl_read(BRL_ICINFO_ADDR, lb, 2);
		len = brl_le16(lb);
		if (len >= 40u && len < BRL_ICINFO_MAX) {
			brl_read(BRL_ICINFO_ADDR, info, len);
			if (brl_sum_ok(info, len)) {
				break;
			}
		}
		len = 0;
		touch_wait(5);
	}
	if (!len) {
		brl_hex("ic info unreadable, length bytes", lb, 2);
		return false;
	}
	if (!brl_icinfo_addr(info, len, &brl_touch_addr) || !brl_touch_addr) {
		brl_hex("ic info not parsable", info, len);
		return false;
	}
	printf("VEUX TOUCH: spi ic info %u bytes, touch data at %#x\n", len, brl_touch_addr);
	brl_hex("ic info head", info, 32);
	return true;
}

static void
touch_spi_thread(void *arg, wait_result_t result)
{
	unsigned delay_s = 45, errors = 0, beats = 0, loops = 0;
	(void)arg;
	(void)result;
	(void)PE_parse_boot_argn("veuxtouchdelay", &delay_s, sizeof(delay_s));
	brl_dly_arg = PE_parse_boot_argn("veuxtouchspius", &brl_dly_us, sizeof(brl_dly_us));
	printf("VEUX TOUCH: spi starting in %u s\n", delay_s);
	touch_wait(delay_s * 1000u);
	st.gpio = ml_io_map(TOUCH_NORTH_PA, BRL_GPIO_SPAN);
	if (!st.gpio) {
		printf("VEUX TOUCH: spi MMIO mapping failed\n");
		goto out;
	}
	touch_step("spi pins and reset");
	/* Variants tried in turn if the IC does not answer: clock delay (us per half cycle) and dummy bytes. */
	static const unsigned variants[][2] = { { 0, 3 }, { 3, 3 }, { 0, 4 }, { 3, 4 } };
	for (unsigned attempt = 0; attempt < 4u; ++attempt) {
		if (!brl_dly_arg) {
			brl_dly_us = variants[attempt][0];
		}
		brl_dummy = variants[attempt][1];
		printf("VEUX TOUCH: spi attempt %u (delay %u us, %u dummy bytes)\n", attempt, brl_dly_us, brl_dummy);
		if (brl_bringup()) {
			break;
		}
		if (attempt == 3u) {
			printf("VEUX TOUCH: spi FAILED miso=%u int=%u cfg135=%#x io135=%#x cfg136=%#x io136=%#x\n",
			    (unsigned)(touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_MISO)) & 1u),
			    (unsigned)(touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_INT)) & 1u),
			    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_CFG(BRL_IOVDD)),
			    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_IOVDD)),
			    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_CFG(BRL_AVDD)),
			    (unsigned)touch_rd(st.gpio, TOUCH_GPIO_IO(BRL_AVDD)));
			goto out;
		}
		touch_wait(500);
	}
	printf("VEUX TOUCH: spi selected GT9916S, 1080x2400, poll=8ms\n");
	for (;;) {
		uint32_t mask;
		int x[TOUCH_MAX] = {0}, y[TOUCH_MAX] = {0};
		int err = brl_frame(&mask, x, y);
		if (err > 0) {
			if ((errors++ % 100u) == 0) {
				printf("VEUX TOUCH: spi report err=%d\n", err);
			}
			if (errors == 10u) {
				touch_report(0, st.x, st.y);
			}
		} else if (err == 0) {
			errors = 0;
			touch_report(mask, x, y);
		}
		touch_wait(8);
		if (++loops == 2500u && beats < 15u) { /* about every 20 s: proof of life for whoever reads the screen */
			loops = 0;
			beats++;
			brl_hex("alive, last head", brl_last_head, BRL_HEAD);
			printf("VEUX TOUCH: spi alive: frames=%u touch events=%u bad=%u\n", brl_frames, brl_events, brl_bad);
		}
	}
out:
	(void)thread_terminate(current_thread());
	thread_block(THREAD_CONTINUE_NULL);
}
