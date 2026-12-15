/*
 * Locate the VEUXXNU payload inside the ABL-provided initrd.
 *
 * With a boot image header v3 (miami) the ABL hands over the vendor_boot ramdisk
 * first and the boot.img ramdisk (our payload) behind it, at any byte offset, so
 * the payload is not at linux,initrd-start. The MMU is off (Device memory):
 * only naturally aligned loads are allowed, so this scans with aligned 64-bit
 * reads and checks all eight byte shifts of every word pair.
 * Pure C with no dependencies so host_find_test.c can exercise it.
 */
#ifndef PAYLOAD_FIND_H
#define PAYLOAD_FIND_H
#include <stdint.h>

#define PAYLOAD_HDR_MIN 0x2a8UL	/* sizeof(struct payload) without segments */

static inline uintptr_t find_payload(uintptr_t lo, uintptr_t hi)
{
	static const uint8_t magic[8] = { 'V', 'E', 'U', 'X', 'X', 'N', 'U', 0 };
	uint64_t want = 0;
	for (int i = 7; i >= 0; i--)
		want = want << 8 | magic[i];

	if (hi < lo + PAYLOAD_HDR_MIN)
		return 0;
	uintptr_t last = hi - PAYLOAD_HDR_MIN;	/* latest start that still holds a header */
	uintptr_t a = lo & ~(uintptr_t)7;
	volatile const uint64_t *w = (volatile const uint64_t *)a;
	uint64_t w0 = w[0];
	for (uintptr_t i = a; i <= last; i += 8) {
		uint64_t w1 = w[(i - a) / 8 + 1];
		for (unsigned s = 0; s < 8; s++) {
			uint64_t cand = s ? (w0 >> (8 * s)) | (w1 << (64 - 8 * s)) : w0;
			uintptr_t at = i + s;
			if (cand == want && at >= lo && at <= last)
				return at;
		}
		w0 = w1;
	}
	return 0;
}
#endif
