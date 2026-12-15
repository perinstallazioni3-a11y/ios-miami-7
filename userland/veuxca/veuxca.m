/*
 * veuxca: CoreAnimation's Metal renderer off the screen. A CARenderer draws a layer tree (a red background, a green
 * square, a blue rounded square) into a Metal texture of the system's device (Arcturus's plug-in), and the pixels are
 * read back and checked at five points. It tells apart "CoreAnimation cannot draw with this device" and "backboardd
 * draws but nothing reaches the panel" (k79: backboardd on Metal committed nothing).
 * Run as `veuxm` (boot-args veuxmetal=1 metal_procs=veuxm; the boot-args are cut at about 620 characters).
 */
#import <Foundation/Foundation.h>
#import <Metal/Metal.h>
#import <QuartzCore/QuartzCore.h>
#import <CoreGraphics/CoreGraphics.h>
#include <stdio.h>

#define STEP(...) do { printf(__VA_ARGS__); fflush(stdout); } while (0)

static CGColorRef
rgb(double r, double g, double b)
{
	CGColorSpaceRef cs = CGColorSpaceCreateDeviceRGB();
	CGFloat c[4] = {r, g, b, 1};
	CGColorRef col = CGColorCreate(cs, c);
	CGColorSpaceRelease(cs);
	return col;
}

int
main(void)
{
	@autoreleasepool {
		id<MTLDevice> dev = MTLCreateSystemDefaultDevice();
		STEP("veuxca: device: %s\n", dev ? [[dev name] UTF8String] : "none");
		if (dev == nil) {
			return 1;
		}
		const NSUInteger W = 256, H = 256;
		MTLTextureDescriptor *td = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:MTLPixelFormatBGRA8Unorm
		    width:W height:H mipmapped:NO];
		td.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
		td.storageMode = MTLStorageModeShared;
		id<MTLTexture> tex = [dev newTextureWithDescriptor:td];
		STEP("veuxca: texture %lux%lu: %s\n", (unsigned long)W, (unsigned long)H, tex ? "made" : "refused");
		if (tex == nil) {
			return 2;
		}
		CALayer *root = [CALayer layer];
		root.frame = CGRectMake(0, 0, W, H);
		root.backgroundColor = rgb(1, 0, 0);
		CALayer *sq = [CALayer layer];
		sq.frame = CGRectMake(32, 32, 64, 64);
		sq.backgroundColor = rgb(0, 1, 0);
		[root addSublayer:sq];
		CALayer *rr = [CALayer layer];
		rr.frame = CGRectMake(144, 144, 96, 96);
		rr.backgroundColor = rgb(0, 0, 1);
		rr.cornerRadius = 24;
		[root addSublayer:rr];
		CARenderer *r = [CARenderer rendererWithMTLTexture:tex options:nil];
		STEP("veuxca: CARenderer: %s\n", r ? "made" : "refused");
		if (r == nil) {
			return 3;
		}
		r.layer = root;
		r.bounds = CGRectMake(0, 0, W, H);
		[CATransaction flush];
		[r beginFrameAtTime:CACurrentMediaTime() timeStamp:NULL];
		[r addUpdateRect:r.bounds];
		[r render];
		[r endFrame];
		STEP("veuxca: frame rendered (endFrame returned)\n");
		/* CARenderer commits to its own queue; give the GPU time, then read */
		usleep(500000);
		uint8_t *px = malloc(W * H * 4);
		[tex getBytes:px bytesPerRow:W * 4 fromRegion:MTLRegionMake2D(0, 0, W, H) mipmapLevel:0];
		struct { const char *what; unsigned x, y; } at[] = {
			{"background (red)", 8, 8}, {"square (green)", 64, 64}, {"rounded square (blue)", 192, 192},
			{"rounded square's corner (red)", 146, 146}, {"background (red)", 128, 200},
		};
		int right = 0;
		for (unsigned i = 0; i < sizeof(at) / sizeof(at[0]); i++) {
			/* (CoreAnimation's y may run up or down: both rows are printed) */
			const uint8_t *p = px + (at[i].y * W + at[i].x) * 4, *q = px + ((H - 1 - at[i].y) * W + at[i].x) * 4;
			STEP("veuxca: %-30s at %3u,%3u: BGRA %02x %02x %02x %02x (flipped: %02x %02x %02x %02x)\n", at[i].what,
			    at[i].x, at[i].y, p[0], p[1], p[2], p[3], q[0], q[1], q[2], q[3]);
		}
		unsigned red = 0, green = 0, blue = 0, other = 0;
		for (NSUInteger i = 0; i < W * H; i++) {
			const uint8_t *p = px + i * 4;
			if (p[2] > 200 && p[1] < 60 && p[0] < 60) red++;
			else if (p[1] > 200 && p[2] < 60 && p[0] < 60) green++;
			else if (p[0] > 200 && p[1] < 60 && p[2] < 60) blue++;
			else other++;
		}
		/* expected: green 64*64 = 4096, blue 96*96 minus the corners (~8800), red the rest (~52600) */
		STEP("veuxca: pixels: red %u, green %u, blue %u, other %u\n", red, green, blue, other);
		right = green == 4096 && blue > 8500 && blue < 9216 && red > 52000;
		STEP("veuxca: %s\n", right ? "the picture is right" : "the picture is NOT right");
		free(px);
		return right ? 0 : 4;
	}
}
