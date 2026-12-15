/*
 * veuxmtl: Metal on the veux through Arcturus's plug-in, one step at a time (each printed before the next, so a crash
 * shows how far it got). Needs boot-arg veuxmetal=1 (the kernel names the plug-in on IOAcceleratorES) and
 * metal_procs=veuxmtl (the plug-in shows its device only to the processes named), and
 * /System/Library/Extensions/ArcturusEngine.bundle (userland/veuxarcturus/build.sh).
 *
 * Steps: the system's device and its name; a shared buffer written and read by the CPU; a command queue; a blit that
 * fills the buffer with 0xAB on the GPU, waited for; the bytes checked.
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#include <stdio.h>

#define STEP(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)

int
main(void)
{
	@autoreleasepool {
		id<MTLDevice> dev = MTLCreateSystemDefaultDevice();

		STEP("veuxmtl: device: %s\n", dev ? [[dev name] UTF8String] : "none");
		if (dev == nil) {
			return 1;
		}
		const NSUInteger len = 65536;
		id<MTLBuffer> buf = [dev newBufferWithLength:len options:MTLResourceStorageModeShared];
		STEP("veuxmtl: buffer of %lu bytes: %s\n", (unsigned long)len, buf ? "made" : "refused");
		if (buf == nil) {
			return 2;
		}
		uint8_t *p = (uint8_t *)[buf contents];
		memset(p, 0x11, len);
		STEP("veuxmtl: buffer written by the CPU, first byte read back %#x\n", p[0]);
		id<MTLCommandQueue> q = [dev newCommandQueue];
		STEP("veuxmtl: command queue: %s\n", q ? "made" : "refused");
		if (q == nil) {
			return 3;
		}
		id<MTLCommandBuffer> cb = [q commandBuffer];
		id<MTLBlitCommandEncoder> blit = [cb blitCommandEncoder];
		STEP("veuxmtl: command buffer %s, blit encoder %s\n", cb ? "made" : "refused", blit ? "made" : "refused");
		if (cb == nil || blit == nil) {
			return 4;
		}
		[blit fillBuffer:buf range:NSMakeRange(0, len) value:0xAB];
		[blit endEncoding];
		[cb commit];
		[cb waitUntilCompleted];
		STEP("veuxmtl: command buffer status %ld%s%s\n", (long)[cb status], [cb error] ? ", error: " : "",
		    [cb error] ? [[[cb error] description] UTF8String] : "");
		NSUInteger right = 0;
		for (NSUInteger i = 0; i < len; i++) {
			right += p[i] == 0xAB;
		}
		STEP("veuxmtl: fill by the GPU: %lu of %lu bytes right\n", (unsigned long)right, (unsigned long)len);
		[q release];
		[buf release];
		[dev release];
		return right == len ? 0 : 5;
	}
}
