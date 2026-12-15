/*
 * libveuxtorch.dylib: iOS's flashlight on the veux torch.
 *
 * Control Center's flashlight button goes through SpringBoardUI's SBUIFlashlightController,
 * which drives an AVFlashlight (AVFCapture). On iOS 16.7 AVFlashlight asks mediaserverd's
 * FigFlashlight (CMCapture), which needs a camera this phone does not have in iOS. Here
 * AVFlashlight's methods are replaced in the process that loads this library (SpringBoard,
 * through DYLD_INSERT_LIBRARIES in its launchd plist): the level goes to the kernel's
 * sysctl kern.veux_torch (0 = off, 1..1000 = level * 1000), and the flashlight is always
 * available and never overheated. KVO for "flashlightLevel" is sent as AVFlashlight's own
 * observers (SBUIFlashlightController) expect.
 *
 * The button itself also needs MobileGestalt's camera-flash: mkpayload.py --flashlight.
 */
#import <Foundation/Foundation.h>
#include <objc/runtime.h>
#include <sys/sysctl.h>
#include <syslog.h>

static float veux_level;

static int
veux_torch_write(float level)
{
	int v = level <= 0.0f ? 0 : (int)(level * 1000.0f + 0.5f);
	if (v > 1000) {
		v = 1000;
	}
	if (level > 0.0f && v < 1) {
		v = 1;
	}
	return sysctlbyname("kern.veux_torch", NULL, NULL, &v, sizeof(v));
}

static BOOL yes_imp(id self, SEL _cmd) { return YES; }
static BOOL no_imp(id self, SEL _cmd) { return NO; }
static void nothing_imp(id self, SEL _cmd) { }
static float level_imp(id self, SEL _cmd) { return veux_level; }

static BOOL
set_level_imp(id self, SEL _cmd, float level, NSError **error)
{
	if (level < 0.0f || level > 1.0f) {
		if (error) {
			*error = [NSError errorWithDomain:NSOSStatusErrorDomain code:-50 userInfo:nil];
		}
		return NO;
	}
	int r = veux_torch_write(level);
	syslog(LOG_NOTICE, "veuxtorch: level %.3f -> %d", level, r);
	if (r != 0) {
		if (error) {
			*error = [NSError errorWithDomain:NSPOSIXErrorDomain code:errno userInfo:nil];
		}
		return NO;
	}
	[self willChangeValueForKey:@"flashlightLevel"];
	veux_level = level;
	[self didChangeValueForKey:@"flashlightLevel"];
	return YES;
}

static BOOL
power_on_imp(id self, SEL _cmd, NSError **error)
{
	return YES;	/* the level set afterwards lights it */
}

static void
power_off_imp(id self, SEL _cmd)
{
	(void)veux_torch_write(0);
	[self willChangeValueForKey:@"flashlightLevel"];
	veux_level = 0;
	[self didChangeValueForKey:@"flashlightLevel"];
}

static void
replace(Class c, const char *sel, IMP imp, const char *types)
{
	SEL s = sel_registerName(sel);
	Method m = class_getInstanceMethod(c, s);
	if (m) {
		method_setImplementation(m, imp);
	} else {
		class_addMethod(c, s, imp, types);
	}
}

__attribute__((constructor)) static void
veuxtorch_init(void)
{
	Class c = objc_getClass("AVFlashlight");
	if (c == Nil) {
		/* AVFCapture not loaded yet: load it, so the class is here before anyone asks. */
		(void)[[NSBundle bundleWithPath:@"/System/Library/PrivateFrameworks/AVFCapture.framework"] load];
		c = objc_getClass("AVFlashlight");
	}
	if (c == Nil) {
		syslog(LOG_ERR, "veuxtorch: no AVFlashlight class; flashlight left alone");
		return;
	}
	method_setImplementation(class_getClassMethod(c, sel_registerName("hasFlashlight")), (IMP)yes_imp);
	replace(c, "_setupFlashlight", (IMP)nothing_imp, "v@:");
	replace(c, "_teardownFlashlight", (IMP)nothing_imp, "v@:");
	replace(c, "_reconnectToServer", (IMP)nothing_imp, "v@:");
	replace(c, "isAvailable", (IMP)yes_imp, "B@:");
	replace(c, "isOverheated", (IMP)no_imp, "B@:");
	replace(c, "flashlightLevel", (IMP)level_imp, "f@:");
	replace(c, "setFlashlightLevel:withError:", (IMP)set_level_imp, "B@:f^@");
	replace(c, "turnPowerOnWithError:", (IMP)power_on_imp, "B@:^@");
	replace(c, "turnPowerOff", (IMP)power_off_imp, "v@:");
	syslog(LOG_NOTICE, "veuxtorch: AVFlashlight is the kernel's torch (kern.veux_torch)");
}
