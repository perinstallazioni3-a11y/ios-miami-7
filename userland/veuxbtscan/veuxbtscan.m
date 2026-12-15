/*
 * veuxbtscan: Bluetooth through iOS's own stack, as an app sees it. CoreBluetooth's central manager reports its
 * state (bluetoothd's), then scans for LE advertisements for 20 s and prints how many devices it heard and their
 * signal. Addresses and names are not printed (they belong to the people nearby): only counts and RSSI.
 */
#import <Foundation/Foundation.h>
#import <CoreBluetooth/CoreBluetooth.h>

@interface Scan : NSObject <CBCentralManagerDelegate>
@property (strong) CBCentralManager *cm;
@property (strong) NSMutableSet *seen;
@property NSInteger reports;
@end

@implementation Scan
- (void)centralManagerDidUpdateState:(CBCentralManager *)c {
	printf("veuxbtscan: state %ld (5 = powered on, 4 = off, 3 = unauthorized, 2 = unsupported)\n", (long)c.state);
	if (c.state == CBManagerStatePoweredOn) {
		[c scanForPeripheralsWithServices:nil options:@{CBCentralManagerScanOptionAllowDuplicatesKey: @YES}];
		printf("veuxbtscan: scanning\n");
	}
}
- (void)centralManager:(CBCentralManager *)c didDiscoverPeripheral:(CBPeripheral *)p
     advertisementData:(NSDictionary *)ad RSSI:(NSNumber *)rssi {
	(void)c; (void)ad;
	self.reports++;
	if (![self.seen containsObject:p.identifier]) {
		[self.seen addObject:p.identifier];
		printf("veuxbtscan: device %lu heard, RSSI %d dBm\n", (unsigned long)self.seen.count, rssi.intValue);
	}
}
@end

int main(void) {
	@autoreleasepool {
		setvbuf(stdout, NULL, _IOLBF, 0);
		Scan *s = [Scan new];
		s.seen = [NSMutableSet new];
		s.cm = [[CBCentralManager alloc] initWithDelegate:s queue:dispatch_get_main_queue()];
		[[NSRunLoop mainRunLoop] runUntilDate:[NSDate dateWithTimeIntervalSinceNow:25]];
		printf("veuxbtscan: %lu devices, %ld advertisements in 25 s, state %ld\n", (unsigned long)s.seen.count,
		       (long)s.reports, (long)s.cm.state);
	}
	return 0;
}
