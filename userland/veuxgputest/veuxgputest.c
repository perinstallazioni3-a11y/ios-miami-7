/*
 * veuxgputest: one command buffer from a program through VeuxGPU (iokit/Kernel/arm/VeuxGPU.cpp).
 * Opens the service, reads the GPU's parameters, makes a 16 KiB buffer, writes into it a
 * command buffer of one CP_MEM_WRITE (a known word to +0x800 of the same buffer), submits it,
 * waits for it and reads the word back. Prints each step; exit code 0 when the GPU wrote it.
 * Then the same through HakiosGPU (iokit/Kernel/arm/VeuxHakiosGPU.cpp), the msm DRM interface of
 * HakiOS's kernel that its Arcturus engine and Mesa's darwin-drm use: struct calls whose selector
 * is the msm request number, a buffer in the GPU's page tables (GET_IOVA), submit and wait fence.
 * tools/veux-root-tweaks.py --gputest runs it once at boot with its output on /dev/console,
 * which the kernel log on disk keeps.
 */
#include <stdio.h>
#include <stdint.h>
#include <unistd.h>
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

static int
hk_test(void)
{
	io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("HakiosGPU"));
	if (!svc) {
		printf("veuxgputest: hk: no HakiosGPU service\n");
		return 1;
	}
	io_connect_t c;
	kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &c);
	printf("veuxgputest: hk: open %#x\n", kr);
	if (kr) {
		return 1;
	}
	static const uint32_t params[] = {1, 2, 3, 6, 0xe, 0xf, 0x10};
	for (unsigned i = 0; i < sizeof(params) / sizeof(params[0]); i++) {
		struct msm_param p = {0, params[i], 0, 0, 0};
		kr = hk(c, 0x40, &p, sizeof(p));
		printf("veuxgputest: hk: param %#x = %#llx (%#x)\n", params[i], p.value, kr);
	}
	struct msm_gem_new nb = {0x3000, 0, 0};	/* three pages: scattered memory, one GPU range */
	kr = hk(c, 0x42, &nb, sizeof(nb));
	struct msm_gem_info gi = {nb.handle, 1, 0, 0, 0};
	kern_return_t kr2 = kr ? kr : hk(c, 0x43, &gi, sizeof(gi));
	printf("veuxgputest: hk: new buffer %#x handle %u, iova %#llx (%#x)\n", kr, nb.handle, gi.value, kr2);
	if (kr || kr2) {
		return 1;
	}
	mach_vm_address_t va = 0;
	mach_vm_size_t len = 0;
	kr = IOConnectMapMemory64(c, nb.handle, mach_task_self(), &va, &len, kIOMapAnywhere);
	printf("veuxgputest: hk: map %#x at %#llx size %#llx\n", kr, va, len);
	if (kr) {
		return 1;
	}
	volatile uint32_t *b = (volatile uint32_t *)va;
	uint64_t dst = gi.value + 0x2400;	/* in the third page */
	b[0] = pkt7(0x3d, 3);	/* CP_MEM_WRITE */
	b[1] = (uint32_t)dst;
	b[2] = (uint32_t)(dst >> 32);
	b[3] = 0xc0ffee06u;
	b[0x900] = 0;
	__asm__ volatile("dsb sy" ::: "memory");
	struct msm_gem_submit_bo bo = {3, nb.handle, 0};
	struct msm_gem_submit_cmd cmd = {1, 0, 0, 16, 0, 0, 0};
	struct msm_gem_submit sub = {0};
	sub.nr_bos = 1;
	sub.nr_cmds = 1;
	sub.bos = (uint64_t)(uintptr_t)&bo;
	sub.cmds = (uint64_t)(uintptr_t)&cmd;
	kr = hk(c, 0x46, &sub, sizeof(sub));
	printf("veuxgputest: hk: submit %#x fence %u\n", kr, sub.fence);
	if (kr) {
		return 1;
	}
	struct msm_wait_fence wf = {sub.fence, 0, {0, 0}, 0};
	uint64_t now = cont_ns() + 1000000000ull;
	wf.timeout.seconds = (int64_t)(now / 1000000000ull);
	wf.timeout.nanoseconds = (int64_t)(now % 1000000000ull);
	kr = hk(c, 0x47, &wf, sizeof(wf));
	uint32_t got = b[0x900];
	printf("veuxgputest: hk: wait %#x word %#x (%s)\n", kr, got,
	    got == 0xc0ffee06u ? "GPU wrote memory through its page tables" : "not written");
	struct drm_gem_close gc = {nb.handle, 0};
	printf("veuxgputest: hk: close %#x\n", hk(c, 0x09, &gc, sizeof(gc)));
	IOServiceClose(c);
	return got == 0xc0ffee06u ? 0 : 1;
}

static int
veux_test(void)
{
	io_service_t svc = IOServiceGetMatchingService(kIOMainPortDefault, IOServiceMatching("VeuxGPU"));
	if (!svc) {
		printf("veuxgputest: no VeuxGPU service\n");
		return 1;
	}
	io_connect_t c;
	kern_return_t kr = IOServiceOpen(svc, mach_task_self(), 0, &c);
	printf("veuxgputest: open %#x\n", kr);
	if (kr) {
		return 1;
	}
	/* Started by launchd at boot: the kernel keeps the ring only after its own GPU tests,
	 * a minute or two after boot. Ask until the GPU answers (kIOReturnNotReady before). */
	for (int t = 0; t < 60; t++) {
		uint64_t p = 1, v = 0;
		uint32_t n = 1;
		kr = IOConnectCallScalarMethod(c, 0, &p, 1, &v, &n);
		if (kr != kIOReturnNotReady) {
			break;
		}
		sleep(5);
	}
	printf("veuxgputest: GPU %s (%#x)\n", kr ? "not ready" : "ready", kr);
	if (kr) {
		return 1;
	}
	for (uint64_t p = 1; p <= 6; p++) {
		uint64_t v = 0;
		uint32_t n = 1;
		kr = IOConnectCallScalarMethod(c, 0, &p, 1, &v, &n);
		printf("veuxgputest: param %llu = %#llx (%#x)\n", p, v, kr);
	}
	uint64_t size = 0x4000, out[2] = {0};
	uint32_t n = 2;
	kr = IOConnectCallScalarMethod(c, 1, &size, 1, out, &n);
	printf("veuxgputest: new buffer %#x handle %llu gpu %#llx\n", kr, out[0], out[1]);
	if (kr) {
		return 1;
	}
	mach_vm_address_t va = 0;
	mach_vm_size_t len = 0;
	kr = IOConnectMapMemory64(c, (uint32_t)out[0], mach_task_self(), &va, &len, kIOMapAnywhere);
	printf("veuxgputest: map %#x at %#llx size %#llx\n", kr, va, len);
	if (kr) {
		return 1;
	}
	volatile uint32_t *b = (volatile uint32_t *)va;
	uint64_t dst = out[1] + 0x800;
	b[0] = pkt7(0x3d, 3);	/* CP_MEM_WRITE */
	b[1] = (uint32_t)dst;
	b[2] = (uint32_t)(dst >> 32);
	b[3] = 0xc0ffee04u;
	b[0x200] = 0;
	__asm__ volatile("dsb sy" ::: "memory");
	uint64_t sub[3] = {1, out[1], 4}, seq = 0;
	n = 1;
	kr = IOConnectCallScalarMethod(c, 3, sub, 3, &seq, &n);
	printf("veuxgputest: submit %#x submission %llu\n", kr, seq);
	if (kr) {
		return 1;
	}
	uint64_t w[2] = {seq, 1000};
	kr = IOConnectCallScalarMethod(c, 4, w, 2, NULL, NULL);
	uint32_t got = b[0x200];
	printf("veuxgputest: wait %#x word %#x (%s)\n", kr, got, got == 0xc0ffee04u ? "GPU wrote memory" : "not written");
	return got == 0xc0ffee04u ? 0 : 1;
}

int
main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	int a = veux_test();	/* (waits for the GPU to be ready) */
	int b = hk_test();
	return a || b;
}
