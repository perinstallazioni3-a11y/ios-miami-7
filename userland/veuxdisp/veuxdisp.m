/*
 * veuxdisp: how iOS sees the display, to compare the software path with Metal's (metal_ws=1). k87: with Metal, taps
 * work but no system gesture from the edges (unlock, Control Center), and in software they do. Prints CoreAnimation's
 * displays (CADisplay: name, id, bounds, modes, the current one, scale, orientation) and backboardd's main screen
 * (BKSDisplayServicesGetMainScreenInfo). Run through veuxsh: tools/veuxsh.py run /private/var/veux/veuxdisp
 */
#import <Foundation/Foundation.h>
#import <QuartzCore/QuartzCore.h>
#import <objc/message.h>
#include <dlfcn.h>

static void
show(id o, NSString *key)
{
	@try {
		printf("  %s = %s\n", key.UTF8String, [[[o valueForKey:key] description] UTF8String]);
	} @catch (NSException *e) {
		printf("  %s: (%s)\n", key.UTF8String, e.reason.UTF8String);
	}
}

@interface VeuxTick : NSObject {
@public
	unsigned n;
	double duration;
}
- (void)tick:(id)link;
@end
@implementation VeuxTick
- (void)tick:(id)link
{
	n++;
	duration = [[link valueForKey:@"duration"] doubleValue];
}
@end

int
main(void)
{
	@autoreleasepool {
		Class cad = NSClassFromString(@"CADisplay");
		NSArray *all = ((id (*)(id, SEL))objc_msgSend)(cad, NSSelectorFromString(@"displays"));
		printf("CADisplay: %lu display(s)\n", (unsigned long)all.count);
		for (id d in all) {
			printf("%s\n", [[d description] UTF8String]);
			for (NSString *k in @[ @"name", @"deviceName", @"displayId", @"uniqueId", @"bounds", @"frame", @"scale",
			    @"orientation", @"nativeOrientation", @"currentOrientation", @"currentMode", @"preferredMode",
			    @"availableModes", @"displayType", @"isExternal", @"isSupported", @"overscanAmount",
			    @"pointScale", @"processId", @"tag", @"refreshRate", @"maximumFramesPerSecond",
			    @"minimumFrameDuration", @"heartbeatRate", @"preferredFrameRateRange", @"isOverscanned" ]) {
				if ([d respondsToSelector:NSSelectorFromString(k)]) {
					show(d, k);
				}
			}
		}
		/* the current mode's own rate, and what a display link gets: how many callbacks in 2 s on the main display */
		id main = all.count ? all[0] : nil;
		id mode = main ? [main valueForKey:@"currentMode"] : nil;
		for (NSString *k in @[ @"refreshRate", @"preferredScale", @"width", @"height" ]) {
			if (mode && [mode respondsToSelector:NSSelectorFromString(k)]) {
				show(mode, k);
			}
		}
		if (main) {
			VeuxTick *t = [VeuxTick new];
			id link = ((id (*)(id, SEL, id, id, SEL))objc_msgSend)(NSClassFromString(@"CADisplayLink"),
			    NSSelectorFromString(@"displayLinkWithDisplay:target:selector:"), main, t, @selector(tick:));
			[link addToRunLoop:[NSRunLoop currentRunLoop] forMode:NSRunLoopCommonModes];
			[[NSRunLoop currentRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:2.0]];
			[link invalidate];
			printf("CADisplayLink on the main display: %u callbacks in 2 s (%.1f a second), duration %.4f s\n", t->n,
			    t->n / 2.0, t->duration);
		}
		void *bk = dlopen("/System/Library/PrivateFrameworks/BackBoardServices.framework/BackBoardServices", RTLD_NOW);
		void (*info)(float *, float *, float *, float *) = bk ? dlsym(bk, "BKSDisplayServicesGetMainScreenInfo") : NULL;
		if (info) {
			float w = 0, h = 0, sx = 0, sy = 0;
			info(&w, &h, &sx, &sy);
			printf("BKSDisplayServicesGetMainScreenInfo: %g x %g, scale %g x %g\n", w, h, sx, sy);
		} else {
			printf("BKSDisplayServicesGetMainScreenInfo: not found\n");
		}
	}
	return 0;
}
