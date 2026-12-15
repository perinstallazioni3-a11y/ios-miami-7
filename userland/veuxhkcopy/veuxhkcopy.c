/*
 * veuxhkcopy: one CP_MEMCPY through HakiosGPU (the msm DRM interface Arcturus uses), with buffers made the way
 * Arcturus makes them (scattered pages behind the GPU's tables). Arcturus's copy never finished on k57-k63 while the
 * kernel's own, the same packets between contiguous buffers, did at every size. Run by hand through veuxsh:
 *
 *     tools/veuxsh.py run /private/var/veux/veuxhkcopy WORDS [SPLIT [TAIL]]
 *
 * WORDS is the copy's size in 32-bit words; SPLIT (default WORDS) the most words per packet; TAIL "wfi" ends the
 * command buffer as Arcturus's queue does (CP_WAIT_MEM_WRITES, CP_WAIT_FOR_IDLE). Prints whether it finished,
 * in how long, and how many words are wrong. A copy that does not finish leaves the GPU stuck for the rest of the boot
 * (no recovery yet).
 */
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach_time.h>

/*
 * The deadlines HakiosGPU takes are of mach_continuous_time, as Arcturus gives them. Not CLOCK_MONOTONIC: on k63
 * (11/12/2026) that was 5.3 s behind (wall time less boot time), so a 3 s deadline was already past for the kernel.
 */
static uint64_t
cont_ns(void)
{
	mach_timebase_info_data_t tb;
	mach_timebase_info(&tb);
	return mach_continuous_time() * tb.numer / tb.denom;
}

static uint32_t
pkt7(uint32_t op, uint32_t cnt)
{
#define ODD(v) ((0x9669u >> (0xfu & ((v) ^ ((v) >> 4) ^ ((v) >> 8) ^ ((v) >> 12) ^ ((v) >> 16) ^ \
	((v) >> 20) ^ ((v) >> 24) ^ ((v) >> 28)))) & 1u)
	return (7u << 28) | (cnt & 0x7fffu) | (ODD(cnt) << 15) | ((op & 0x7fu) << 16) | (ODD(op) << 23);
}

/* msm_drm.h structures, as VeuxHakiosGPU.cpp has them */
struct msm_timespec { int64_t seconds, nanoseconds; };
struct msm_param { uint32_t pipe, param; uint64_t value; uint32_t len, pad; };
struct msm_gem_new { uint64_t size; uint32_t flags, handle; };
struct msm_gem_info { uint32_t handle, info; uint64_t value; uint32_t len, pad; };
struct msm_gem_submit_cmd { uint32_t type, submit_idx, submit_offset, size, pad, nr_relocs; uint64_t relocs; };
struct msm_gem_submit_bo { uint32_t flags, handle; uint64_t presumed; };
struct msm_gem_submit {
	uint32_t flags, fence, nr_bos, nr_cmds;
	uint64_t bos, cmds;
	int32_t fence_fd;
	uint32_t queueid;
	uint64_t in_syncobjs, out_syncobjs;
	uint32_t nr_in_syncobjs, nr_out_syncobjs, syncobj_stride, pad;
};
struct msm_wait_fence { uint32_t fence, flags; struct msm_timespec timeout; uint32_t queueid; };
struct drm_gem_close { uint32_t handle, pad; };

static kern_return_t
hk(io_connect_t c, uint32_t req, void *data, size_t size)
{
	size_t out = size;
	return IOConnectCallStructMethod(c, req, data, size, data, &out);
}

struct buf { uint32_t handle; uint64_t iova; volatile uint32_t *cpu; uint64_t size; };

static int
mkbuf(io_connect_t c, uint64_t size, struct buf *b)
{
	struct msm_gem_new nb = {size, 0, 0};
	kern_return_t kr = hk(c, 0x42, &nb, sizeof(nb));
	struct msm_gem_info gi = {nb.handle, 1, 0, 0, 0};
	if (!kr) {
		kr = hk(c, 0x43, &gi, sizeof(gi));
	}
	mach_vm_address_t va = 0;
	mach_vm_size_t len = 0;
	if (!kr) {
		kr = IOConnectMapMemory64(c, nb.handle, mach_task_self(), &va, &len, kIOMapAnywhere);
	}
	if (kr) {
		printf("veuxhkcopy: buffer of %#llx bytes: %#x\n", size, kr);
		return -1;
	}
	b->handle = nb.handle;
	b->iova = gi.value;
	b->cpu = (volatile uint32_t *)va;
	b->size = len;
	return 0;
}

int
main(int argc, char **argv)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	uint32_t words = argc > 1 ? (uint32_t)strtoul(argv[1], NULL, 0) : 16;
	uint32_t split = argc > 2 ? (uint32_t)strtoul(argv[2], NULL, 0) : words;
	if (words == 0 || split == 0 || words > (8u << 20) || (words + split - 1) / split > 400) {
		printf("veuxhkcopy: WORDS [SPLIT]\n");
		return 2;
	}
	io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("HakiosGPU"));
	io_connect_t c;
	if (!svc || IOServiceOpen(svc, mach_task_self(), 0, &c)) {
		printf("veuxhkcopy: no HakiosGPU\n");
		return 1;
	}
	uint64_t bytes = (uint64_t)words * 4u;
	struct buf ib, src, dst;
	if (mkbuf(c, 0x4000, &ib) || mkbuf(c, (bytes + 0x1fffu) & ~0xfffull, &src) ||
	    mkbuf(c, (bytes + 0x1fffu) & ~0xfffull, &dst)) {
		return 1;
	}
	printf("veuxhkcopy: ib %#llx src %#llx dst %#llx\n", ib.iova, src.iova, dst.iova);
	for (uint32_t i = 0; i < words + 16; i++) {
		src.cpu[i] = 0x5a000000u ^ (i * 2654435761u);
		dst.cpu[i] = 0xdeadbeefu;
	}
	uint32_t n = 0;
	for (uint32_t done = 0; done < words; done += split) {
		uint32_t k = words - done < split ? words - done : split;
		uint64_t s = src.iova + 4ull * done, d = dst.iova + 4ull * done;
		ib.cpu[n++] = pkt7(0x75, 5);	/* CP_MEMCPY */
		ib.cpu[n++] = k;
		ib.cpu[n++] = (uint32_t)s;
		ib.cpu[n++] = (uint32_t)(s >> 32);
		ib.cpu[n++] = (uint32_t)d;
		ib.cpu[n++] = (uint32_t)(d >> 32);
		ib.cpu[n++] = pkt7(0x12, 0);	/* CP_WAIT_MEM_WRITES */
		ib.cpu[n++] = pkt7(0x13, 0);	/* CP_WAIT_FOR_ME */
	}
	if (argc > 3 && strcmp(argv[3], "wfi") == 0) {
		ib.cpu[n++] = pkt7(0x12, 0);	/* CP_WAIT_MEM_WRITES */
		ib.cpu[n++] = pkt7(0x26, 0);	/* CP_WAIT_FOR_IDLE */
	}
	__asm__ volatile("dsb sy" ::: "memory");
	struct msm_gem_submit_bo bos[3] = {{1, ib.handle, 0}, {1, src.handle, 0}, {2, dst.handle, 0}};
	struct msm_gem_submit_cmd cmd = {1, 0, 0, n * 4u, 0, 0, 0};
	struct msm_gem_submit sub = {0};
	sub.nr_bos = 3;
	sub.nr_cmds = 1;
	sub.bos = (uint64_t)(uintptr_t)bos;
	sub.cmds = (uint64_t)(uintptr_t)&cmd;
	uint64_t t0 = cont_ns();
	kern_return_t kr = hk(c, 0x46, &sub, sizeof(sub));
	printf("veuxhkcopy: %u words in %u words of commands: submit %#x fence %u\n", words, n, kr, sub.fence);
	if (kr) {
		return 1;
	}
	struct msm_wait_fence wf = {sub.fence, 0, {0, 0}, 0};
	uint64_t end = t0 + 3000000000ull;
	wf.timeout.seconds = (int64_t)(end / 1000000000ull);
	wf.timeout.nanoseconds = (int64_t)(end % 1000000000ull);
	do {
		kr = hk(c, 0x47, &wf, sizeof(wf));
	} while (kr == (kern_return_t)0xe00002d6 && cont_ns() < end);
	uint64_t us = (cont_ns() - t0) / 1000;
	uint32_t bad = 0, first = 0, past = 0;
	for (uint32_t i = 0; i < words; i++) {
		if (dst.cpu[i] != src.cpu[i] && bad++ == 0) {
			first = i;
		}
	}
	for (uint32_t i = words; i < words + 16; i++) {
		past += dst.cpu[i] != 0xdeadbeefu;
	}
	printf("veuxhkcopy: wait %#x after %llu us: %u words wrong (first %u), %u past the end touched -> %s\n", kr, us,
	    bad, first, past, !kr && !bad && !past ? "COPIED" : "FAILED");
	return !kr && !bad && !past ? 0 : 1;
}
