/*
 * veuxbtmgr: what Settings' and Control Center's Bluetooth toggle see, through the private BluetoothManager framework
 * (the one they use): available, powered, enabled, the power state; "on" or "off" as argument sets it as the toggle
 * would. Nothing about other devices is printed.
 */
#import <Foundation/Foundation.h>
#import <objc/message.h>
#include <dlfcn.h>

static long get(id o, const char *sel) {
	SEL s = sel_registerName(sel);
	if (![o respondsToSelector:s]) return -1;
	return ((long (*)(id, SEL))objc_msgSend)(o, s);
}

int main(int argc, char **argv) {
	@autoreleasepool {
		setvbuf(stdout, NULL, _IOLBF, 0);
		if (!dlopen("/System/Library/PrivateFrameworks/BluetoothManager.framework/BluetoothManager", RTLD_NOW)) {
			printf("veuxbtmgr: %s\n", dlerror());
			return 1;
		}
		id mgr = ((id (*)(id, SEL))objc_msgSend)(objc_getClass("BluetoothManager"), sel_registerName("sharedInstance"));
		for (int i = 0; i < 6; i++) {
			[[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
			printf("veuxbtmgr: available %ld, powered %ld, enabled %ld, state %ld\n", get(mgr, "available"),
			       get(mgr, "powered"), get(mgr, "enabled"), get(mgr, "bluetoothState"));
		}
		if (argc > 1) {
			BOOL on = strcmp(argv[1], "on") == 0;
			((void (*)(id, SEL, BOOL))objc_msgSend)(mgr, sel_registerName("setEnabled:"), on);
			((void (*)(id, SEL, BOOL))objc_msgSend)(mgr, sel_registerName("setPowered:"), on);
			for (int i = 0; i < 5; i++) {
				[[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:1]];
				printf("veuxbtmgr: after %s: available %ld, powered %ld, enabled %ld, state %ld\n", argv[1],
				       get(mgr, "available"), get(mgr, "powered"), get(mgr, "enabled"), get(mgr, "bluetoothState"));
			}
		}
	}
	return 0;
}
