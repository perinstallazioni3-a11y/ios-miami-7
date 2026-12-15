/* ./out/host_find_test: payload magic found at every byte offset, absent when missing. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "payload_find.h"

int main(void)
{
	size_t n = 1 << 16;
	uint8_t *raw = aligned_alloc(4096, n + 4096);
	int bad = 0;
	for (size_t off = 0; off < 64; off++) {
		for (size_t i = 0; i < n; i++)
			raw[i] = (uint8_t)(rand() | 1);	/* never 0, so never mistaken for the magic's NUL */
		uint8_t *at = raw + 4000 + off;
		memcpy(at, "VEUXXNU", 8);
		memset(at + 8, 0x5a, 0x2a8);
		uintptr_t got = find_payload((uintptr_t)raw + (off & 3), (uintptr_t)raw + n);
		if (got != (uintptr_t)at) { printf("FAIL off=%zu got=%zx want=%zx\n", off, got - (uintptr_t)raw, (size_t)(at - raw)); bad++; }
	}
	memset(raw, 0x11, n);
	if (find_payload((uintptr_t)raw, (uintptr_t)raw + n)) { puts("FAIL: false positive"); bad++; }
	/* too close to the end for a full header */
	memcpy(raw + n - 100, "VEUXXNU", 8);
	if (find_payload((uintptr_t)raw, (uintptr_t)raw + n)) { puts("FAIL: truncated header accepted"); bad++; }
	puts(bad ? "find_payload: FAILED" : "find_payload: ok");
	return bad != 0;
}
