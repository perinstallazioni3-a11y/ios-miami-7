/*
 * VeuxAudio.driver: the iPhone X's built-in audio devices, as far as iOS 16 needs them to play its
 * haptics on the veux's vibration motor.
 *
 * The iPhone X has no vibration motor in the old sense: its Taptic Engine is an audio device, and when
 * the device tree's /product/haptics says "closed-loop" (tools/mkadt.py) iOS plays every vibration and
 * feedback (system sounds' vibrations, UIKit's feedback generators, CoreHaptics) as a waveform of one
 * channel on the device whose UID is "Actuator". On an iPhone that device comes from Apple's audio
 * drivers through IOAudio2; here it comes from this plug-in. CoreAudio's HAL (inside mediaserverd)
 * loads plug-ins from /System/Library/Audio/Plug-Ins/HAL, as it does for Bluetooth and AirPlay audio.
 * The interface is AudioServerPlugIn (documented for macOS user-space audio drivers: a CFPlugIn whose
 * factory returns one table of functions; the HAL asks objects for properties, then runs the I/O).
 * The iOS SDK has no header for it, so the part used here is declared below.
 *
 * Above the HAL, the virtual audio device (VirtualAudio.plugin) knows the iPhone's devices by UID and
 * builds its routes from them. After what hakios-malmo found on its iOS 16.5 port (pixelpixys/
 * hakios-malmo, branch backup/pre-common-2026-11-24, the finding only; this file is written anew):
 * it builds no route at all without "Speaker" and its companion "Hawking", so those are here too:
 *
 *   "Speaker"   stereo output, played into nothing (the veux's speakers are not driven yet), and a
 *               silent stereo input; a volume control, kept but unused
 *   "Hawking"   one silent input
 *   "Actuator"  one output channel: written to /dev/veux-haptic (xnu patch 0069), where the kernel
 *               runs the AW8624 motor while the waveform is loud
 *
 * Every device: 16-bit signed samples at 48 kHz, its clock mach_absolute_time(). Logged to stderr
 * (the kernel log on this port) with "veuxaudio:".
 */
#include <CoreFoundation/CoreFoundation.h>
#include <CoreFoundation/CFPlugInCOM.h>
#include <CoreAudioTypes/CoreAudioTypes.h>
#include <errno.h>
#include <fcntl.h>
#include <mach/mach_time.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>
#include <unistd.h>

/* ---- AudioServerPlugIn, as macOS's AudioServerPlugIn.h and AudioHardwareBase.h define it ---- */

typedef UInt32 AudioObjectID;
typedef struct {
	UInt32 mSelector, mScope, mElement;
} AudioObjectPropertyAddress;
typedef struct {
	AudioStreamBasicDescription mFormat;
	AudioValueRange mSampleRateRange;
} AudioStreamRangedDescription;
typedef struct {
	UInt32 mClientID;
	pid_t mProcessID;
	Boolean mIsNativeEndian;
	CFStringRef mBundleID;
} AudioServerPlugInClientInfo;
typedef struct {
	UInt64 mIOCycleCounter;
	UInt32 mNominalIOBufferFrameSize;
	AudioTimeStamp mCurrentTime, mInputTime, mOutputTime;
	Float64 mMasterHostTicksPerFrame, mDeviceHostTicksPerFrame;
} AudioServerPlugInIOCycleInfo;

typedef struct HostInterface HostInterface;
typedef const HostInterface *HostRef;
struct HostInterface {
	OSStatus (*PropertiesChanged)(HostRef, AudioObjectID, UInt32, const AudioObjectPropertyAddress *);
	OSStatus (*CopyFromStorage)(HostRef, CFStringRef, CFPropertyListRef *);
	OSStatus (*WriteToStorage)(HostRef, CFStringRef, CFPropertyListRef);
	OSStatus (*DeleteFromStorage)(HostRef, CFStringRef);
	OSStatus (*RequestDeviceConfigurationChange)(HostRef, AudioObjectID, UInt64, void *);
};

typedef struct DriverInterface DriverInterface;
typedef DriverInterface **DriverRef;
struct DriverInterface {
	void *_reserved;
	HRESULT (*QueryInterface)(void *, REFIID, LPVOID *);
	ULONG (*AddRef)(void *);
	ULONG (*Release)(void *);
	OSStatus (*Initialize)(DriverRef, HostRef);
	OSStatus (*CreateDevice)(DriverRef, CFDictionaryRef, const AudioServerPlugInClientInfo *, AudioObjectID *);
	OSStatus (*DestroyDevice)(DriverRef, AudioObjectID);
	OSStatus (*AddDeviceClient)(DriverRef, AudioObjectID, const AudioServerPlugInClientInfo *);
	OSStatus (*RemoveDeviceClient)(DriverRef, AudioObjectID, const AudioServerPlugInClientInfo *);
	OSStatus (*PerformDeviceConfigurationChange)(DriverRef, AudioObjectID, UInt64, void *);
	OSStatus (*AbortDeviceConfigurationChange)(DriverRef, AudioObjectID, UInt64, void *);
	Boolean (*HasProperty)(DriverRef, AudioObjectID, pid_t, const AudioObjectPropertyAddress *);
	OSStatus (*IsPropertySettable)(DriverRef, AudioObjectID, pid_t, const AudioObjectPropertyAddress *, Boolean *);
	OSStatus (*GetPropertyDataSize)(DriverRef, AudioObjectID, pid_t, const AudioObjectPropertyAddress *, UInt32, const void *,
	    UInt32 *);
	OSStatus (*GetPropertyData)(DriverRef, AudioObjectID, pid_t, const AudioObjectPropertyAddress *, UInt32, const void *,
	    UInt32, UInt32 *, void *);
	OSStatus (*SetPropertyData)(DriverRef, AudioObjectID, pid_t, const AudioObjectPropertyAddress *, UInt32, const void *,
	    UInt32, const void *);
	OSStatus (*StartIO)(DriverRef, AudioObjectID, UInt32);
	OSStatus (*StopIO)(DriverRef, AudioObjectID, UInt32);
	OSStatus (*GetZeroTimeStamp)(DriverRef, AudioObjectID, UInt32, Float64 *, UInt64 *, UInt64 *);
	OSStatus (*WillDoIOOperation)(DriverRef, AudioObjectID, UInt32, UInt32, Boolean *, Boolean *);
	OSStatus (*BeginIOOperation)(DriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo *);
	OSStatus (*DoIOOperation)(DriverRef, AudioObjectID, AudioObjectID, UInt32, UInt32, UInt32,
	    const AudioServerPlugInIOCycleInfo *, void *, void *);
	OSStatus (*EndIOOperation)(DriverRef, AudioObjectID, UInt32, UInt32, UInt32, const AudioServerPlugInIOCycleInfo *);
};

/* kAudioServerPlugInTypeUUID and kAudioServerPlugInDriverInterfaceUUID */
#define PLUGIN_TYPE CFUUIDGetConstantUUIDWithBytes(NULL, 0x44, 0x3A, 0xBA, 0xB8, 0xE7, 0xB3, 0x49, 0x1A, 0xB9, 0x85, 0xBE, \
	    0xB9, 0x18, 0x70, 0x30, 0xDB)
#define DRIVER_INTERFACE CFUUIDGetConstantUUIDWithBytes(NULL, 0xEE, 0xA5, 0x77, 0x3D, 0xCC, 0x43, 0x49, 0xF1, 0x8E, 0x00, \
	    0x8F, 0x96, 0xE7, 0xD2, 0x3B, 0x17)

#define FCC(a, b, c, d) ((UInt32)(a) << 24 | (UInt32)(b) << 16 | (UInt32)(c) << 8 | (UInt32)(d))
enum {
	ERR_UNKNOWN_PROPERTY = FCC('w', 'h', 'o', '?'), ERR_BAD_SIZE = FCC('!', 's', 'i', 'z'),
	ERR_ILLEGAL = FCC('n', 'o', 'p', 'e'), ERR_BAD_OBJECT = FCC('!', 'o', 'b', 'j'),
	ERR_UNSUPPORTED = FCC('u', 'n', 'o', 'p'), ERR_FORMAT = FCC('!', 'd', 'a', 't'),

	SCOPE_GLOBAL = FCC('g', 'l', 'o', 'b'), SCOPE_INPUT = FCC('i', 'n', 'p', 't'), SCOPE_OUTPUT = FCC('o', 'u', 't', 'p'),

	CLASS_OBJECT = FCC('a', 'o', 'b', 'j'), CLASS_PLUGIN = FCC('a', 'p', 'l', 'g'), CLASS_DEVICE = FCC('a', 'd', 'e', 'v'),
	CLASS_STREAM = FCC('a', 's', 't', 'r'), CLASS_LEVEL = FCC('l', 'e', 'v', 'l'), CLASS_VOLUME = FCC('v', 'l', 'm', 'e'),

	P_BASE_CLASS = FCC('b', 'c', 'l', 's'), P_CLASS = FCC('c', 'l', 'a', 's'), P_OWNER = FCC('s', 't', 'd', 'v'),
	P_NAME = FCC('l', 'n', 'a', 'm'), P_MANUFACTURER = FCC('l', 'm', 'a', 'k'), P_OWNED = FCC('o', 'w', 'n', 'd'),

	P_BOX_LIST = FCC('b', 'o', 'x', '#'), P_UID_TO_BOX = FCC('u', 'i', 'd', 'b'), P_DEVICE_LIST = FCC('d', 'e', 'v', '#'),
	P_UID_TO_DEVICE = FCC('u', 'i', 'd', 'd'), P_RESOURCE_BUNDLE = FCC('r', 's', 'r', 'c'),

	P_UID = FCC('u', 'i', 'd', ' '), P_MODEL_UID = FCC('m', 'u', 'i', 'd'), P_TRANSPORT = FCC('t', 'r', 'a', 'n'),
	P_RELATED = FCC('a', 'k', 'i', 'n'), P_CLOCK_DOMAIN = FCC('c', 'l', 'k', 'd'), P_ALIVE = FCC('l', 'i', 'v', 'n'),
	P_RUNNING = FCC('g', 'o', 'i', 'n'), P_CAN_DEFAULT = FCC('d', 'f', 'l', 't'), P_CAN_SYSTEM = FCC('s', 'f', 'l', 't'),
	P_LATENCY = FCC('l', 't', 'n', 'c'), P_STREAMS = FCC('s', 't', 'm', '#'), P_CONTROLS = FCC('c', 't', 'r', 'l'),
	P_SAFETY = FCC('s', 'a', 'f', 't'), P_RATE = FCC('n', 's', 'r', 't'), P_RATES = FCC('n', 's', 'r', '#'),
	P_HIDDEN = FCC('h', 'i', 'd', 'n'), P_STEREO = FCC('d', 'c', 'h', '2'), P_PERIOD = FCC('r', 'i', 'n', 'g'),

	P_ACTIVE = FCC('s', 'a', 'c', 't'), P_DIRECTION = FCC('s', 'd', 'i', 'r'), P_TERMINAL = FCC('t', 'e', 'r', 'm'),
	P_FIRST_CHANNEL = FCC('s', 'c', 'h', 'n'), P_VFORMAT = FCC('s', 'f', 'm', 't'), P_VFORMATS = FCC('s', 'f', 'm', 'a'),
	P_PFORMAT = FCC('p', 'f', 't', ' '), P_PFORMATS = FCC('p', 'f', 't', 'a'),

	P_CONTROL_SCOPE = FCC('c', 's', 'c', 'p'), P_CONTROL_ELEMENT = FCC('c', 'e', 'l', 'm'),
	P_SCALAR = FCC('l', 'c', 's', 'v'), P_DB = FCC('l', 'c', 'd', 'v'), P_DB_RANGE = FCC('l', 'c', 'd', 'r'),
	P_SCALAR_TO_DB = FCC('l', 'c', 's', 'd'), P_DB_TO_SCALAR = FCC('l', 'c', 'd', 's'),

	TERMINAL_SPEAKER = FCC('s', 'p', 'k', 'r'), TERMINAL_MIC = FCC('m', 'i', 'c', 'r'),
	TRANSPORT_BUILT_IN = FCC('b', 'l', 't', 'n'),
	IO_READ = FCC('r', 'e', 'a', 'd'), IO_WRITE_MIX = FCC('r', 'i', 't', 'e'),
};

/* ---- our objects ---- */

enum {
	O_PLUGIN = 1,
	O_SPEAKER, O_SPEAKER_OUT, O_SPEAKER_IN,
	O_HAWKING, O_HAWKING_IN,
	O_ACTUATOR, O_ACTUATOR_OUT,
	O_VOLUME,               /* the speaker output's volume control */
	O_LAST = O_VOLUME
};

#define RATE            48000.0
#define PERIOD          16384   /* frames between the zero time stamps a device gives */
#define VOLUME_DB       48.0f

struct device {
	AudioObjectID id, out, in;
	UInt32 out_channels, in_channels;
	CFStringRef uid;
	unsigned running;
	UInt64 anchor, periods;
};

static struct device devices[] = {
	{ O_SPEAKER, O_SPEAKER_OUT, O_SPEAKER_IN, 2, 2, CFSTR("Speaker"), 0, 0, 0 },
	{ O_HAWKING, 0, O_HAWKING_IN, 0, 1, CFSTR("Hawking"), 0, 0, 0 },
	{ O_ACTUATOR, O_ACTUATOR_OUT, 0, 1, 0, CFSTR("Actuator"), 0, 0, 0 },
};
#define NDEVICES (sizeof(devices) / sizeof(devices[0]))

static HostRef host;
static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static Float64 ticks_per_frame;
static Boolean inactive[O_LAST + 1];
static Float32 volume = 1.0f;
static int haptic = -1;                 /* /dev/veux-haptic; -2 when it could not be opened */
static UInt64 haptic_frames, haptic_loud;

static void
say(const char *fmt, ...)
{
	char line[256];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(line, sizeof(line), fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(line) - 1) {
		n = (int)sizeof(line) - 1;
	}
	if (n > 0) {
		(void)write(2, line, (size_t)n);
	}
}

static void
fourcc(UInt32 v, char out[5])
{
	for (int i = 0; i < 4; i++) {
		char c = (char)(v >> (24 - 8 * i));
		out[i] = c >= 32 && c < 127 ? c : '.';
	}
	out[4] = 0;
}

static struct device *
device_of(AudioObjectID o)
{
	for (unsigned i = 0; i < NDEVICES; i++) {
		struct device *d = &devices[i];
		if (o == d->id || (o != 0 && (o == d->out || o == d->in))) {
			return d;
		}
	}
	return NULL;
}

static AudioStreamBasicDescription
format_of(AudioObjectID stream)
{
	const struct device *d = device_of(stream);
	UInt32 ch = stream == d->out ? d->out_channels : d->in_channels;
	AudioStreamBasicDescription f;
	memset(&f, 0, sizeof(f));
	f.mSampleRate = RATE;
	f.mFormatID = kAudioFormatLinearPCM;
	f.mFormatFlags = kAudioFormatFlagIsSignedInteger | kAudioFormatFlagIsPacked;
	f.mBytesPerPacket = f.mBytesPerFrame = 2 * ch;
	f.mFramesPerPacket = 1;
	f.mChannelsPerFrame = ch;
	f.mBitsPerChannel = 16;
	return f;
}

static Float32
to_db(Float32 s)
{
	s = s < 0 ? 0 : s > 1 ? 1 : s;
	return -VOLUME_DB * (1.0f - s);
}

static Float32
to_scalar(Float32 db)
{
	Float32 s = 1.0f + db / VOLUME_DB;
	return s < 0 ? 0 : s > 1 ? 1 : s;
}

/* ---- properties ---- */

struct value {
	UInt32 size;            /* bytes of u used */
	bool exists;            /* the object has the property (an empty list has size 0) */
	bool cfstring;          /* u.str: the caller gets its own reference */
	bool list;              /* may be returned in part */
	union {
		UInt32 w[8];
		Float32 f;
		Float64 d;
		CFStringRef str;
		AudioValueRange range;
		AudioStreamBasicDescription fmt;
		AudioStreamRangedDescription rfmt;
	} u;
};

#define V_WORD(x)       do { v.u.w[0] = (x); v.size = 4; v.exists = true; } while (0)
#define V_ADD(x)        do { v.u.w[v.size / 4] = (x); v.size += 4; } while (0)
#define V_LIST()        do { v.exists = true; v.list = true; } while (0)
#define V_STR(x)        do { v.u.str = (x); v.cfstring = true; v.size = sizeof(CFStringRef); v.exists = true; } while (0)

static struct value
property(AudioObjectID o, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *q)
{
	struct value v;
	memset(&v, 0, sizeof(v));
	UInt32 sel = a->mSelector, scope = a->mScope;
	const struct device *d = device_of(o);

	if (o == O_VOLUME) {
		switch (sel) {
		case P_BASE_CLASS: V_WORD(CLASS_LEVEL); break;
		case P_CLASS: V_WORD(CLASS_VOLUME); break;
		case P_OWNER: V_WORD(O_SPEAKER); break;
		case P_OWNED: V_LIST(); break;
		case P_CONTROL_SCOPE: V_WORD(SCOPE_OUTPUT); break;
		case P_CONTROL_ELEMENT: V_WORD(0); break;
		case P_SCALAR: v.u.f = volume; v.size = 4; v.exists = true; break;
		case P_DB: v.u.f = to_db(volume); v.size = 4; v.exists = true; break;
		case P_DB_RANGE: v.u.range.mMinimum = -VOLUME_DB; v.u.range.mMaximum = 0; v.size = sizeof(AudioValueRange);
			v.exists = true; break;
		case P_SCALAR_TO_DB: case P_DB_TO_SCALAR: v.u.f = 0; v.size = 4; v.exists = true; break;
		}
		return v;
	}
	if (o != O_PLUGIN && d == NULL) {
		return v;
	}
	switch (sel) {
	case P_BASE_CLASS:
		V_WORD(CLASS_OBJECT);
		return v;
	case P_CLASS:
		V_WORD(o == O_PLUGIN ? CLASS_PLUGIN : o == d->id ? CLASS_DEVICE : CLASS_STREAM);
		return v;
	case P_OWNER:
		V_WORD(o == O_PLUGIN ? 0 : o == d->id ? O_PLUGIN : d->id);
		return v;
	}
	if (o == O_PLUGIN) {
		switch (sel) {
		case P_MANUFACTURER: V_STR(CFSTR("veux")); break;
		case P_OWNED: case P_DEVICE_LIST:
			V_LIST();
			for (unsigned i = 0; i < NDEVICES; i++) {
				V_ADD(devices[i].id);
			}
			break;
		case P_BOX_LIST: V_LIST(); break;
		case P_UID_TO_BOX: V_WORD(0); break;
		case P_UID_TO_DEVICE:
			V_WORD(0);
			for (unsigned i = 0; i < NDEVICES; i++) {
				if (qsize == sizeof(CFStringRef) && q && *(const CFStringRef *)q &&
				    CFEqual(*(const CFStringRef *)q, devices[i].uid)) {
					v.u.w[0] = devices[i].id;
				}
			}
			break;
		case P_RESOURCE_BUNDLE: V_STR(CFSTR("")); break;
		}
		return v;
	}
	if (o == d->id) {
		switch (sel) {
		case P_MANUFACTURER: V_STR(CFSTR("veux")); break;
		case P_NAME: case P_UID: case P_MODEL_UID: V_STR(d->uid); break;
		case P_TRANSPORT: V_WORD(TRANSPORT_BUILT_IN); break;
		case P_RELATED: V_LIST(); V_ADD(d->id); break;
		case P_CLOCK_DOMAIN: case P_LATENCY: case P_SAFETY: case P_HIDDEN: V_WORD(0); break;
		case P_ALIVE: V_WORD(1); break;
		case P_CAN_DEFAULT: case P_CAN_SYSTEM: V_WORD(d->out != 0); break;
		case P_RUNNING: V_WORD(d->running != 0); break;
		case P_OWNED: case P_STREAMS:
			V_LIST();
			if (scope != SCOPE_INPUT && d->out) {
				V_ADD(d->out);
			}
			if (scope != SCOPE_OUTPUT && d->in) {
				V_ADD(d->in);
			}
			if (sel == P_OWNED && d->id == O_SPEAKER && scope != SCOPE_INPUT) {
				V_ADD(O_VOLUME);
			}
			break;
		case P_CONTROLS:
			V_LIST();
			if (d->id == O_SPEAKER) {
				V_ADD(O_VOLUME);
			}
			break;
		case P_RATE: v.u.d = RATE; v.size = sizeof(Float64); v.exists = true; break;
		case P_RATES: v.u.range.mMinimum = v.u.range.mMaximum = RATE; v.size = sizeof(AudioValueRange); v.exists = true;
			break;
		case P_STEREO: v.u.w[0] = 1; v.u.w[1] = d->out_channels > 1 ? 2 : 1; v.size = 8; v.exists = true; break;
		case P_PERIOD: V_WORD(PERIOD); break;
		}
		return v;
	}
	/* a stream */
	switch (sel) {
	case P_ACTIVE: V_WORD(!inactive[o]); break;
	case P_DIRECTION: V_WORD(o == d->in); break;
	case P_TERMINAL: V_WORD(o == d->in ? TERMINAL_MIC : TERMINAL_SPEAKER); break;
	case P_FIRST_CHANNEL: V_WORD(1); break;
	case P_LATENCY: V_WORD(0); break;
	case P_VFORMAT: case P_PFORMAT: v.u.fmt = format_of(o); v.size = sizeof(AudioStreamBasicDescription); v.exists = true;
		break;
	case P_VFORMATS: case P_PFORMATS:
		v.u.rfmt.mFormat = format_of(o);
		v.u.rfmt.mSampleRateRange.mMinimum = v.u.rfmt.mSampleRateRange.mMaximum = RATE;
		v.size = sizeof(AudioStreamRangedDescription);
		v.exists = true;
		break;
	}
	return v;
}

/* What the HAL asks that we do not have, the first 64 times: what a device it will not take may lack. */
static void
missing(AudioObjectID o, const AudioObjectPropertyAddress *a)
{
	static UInt32 told[64][3];
	static unsigned n;
	for (unsigned i = 0; i < n; i++) {
		if (told[i][0] == o && told[i][1] == a->mSelector && told[i][2] == a->mScope) {
			return;
		}
	}
	if (n >= 64) {
		return;
	}
	told[n][0] = o;
	told[n][1] = a->mSelector;
	told[n][2] = a->mScope;
	n++;
	char s[5], c[5];
	fourcc(a->mSelector, s);
	fourcc(a->mScope, c);
	say("veuxaudio: object %u asked for '%s' (scope '%s', element %u), which it does not have\n", (unsigned)o, s, c,
	    (unsigned)a->mElement);
}

static Boolean
has_property(__unused DriverRef drv, AudioObjectID o, __unused pid_t pid, const AudioObjectPropertyAddress *a)
{
	if (a == NULL) {
		return false;
	}
	struct value v = property(o, a, 0, NULL);
	if (!v.exists) {
		missing(o, a);
	}
	return v.exists;
}

static OSStatus
is_settable(DriverRef drv, AudioObjectID o, pid_t pid, const AudioObjectPropertyAddress *a, Boolean *out)
{
	if (a == NULL || out == NULL || !has_property(drv, o, pid, a)) {
		return ERR_UNKNOWN_PROPERTY;
	}
	const struct device *d = device_of(o);
	if (o == O_VOLUME) {
		*out = a->mSelector == P_SCALAR || a->mSelector == P_DB;
	} else if (o == O_PLUGIN) {
		*out = false;
	} else if (o == d->id) {
		*out = a->mSelector == P_RATE;
	} else {
		*out = a->mSelector == P_ACTIVE || a->mSelector == P_VFORMAT || a->mSelector == P_PFORMAT;
	}
	return 0;
}

static OSStatus
get_size(DriverRef drv, AudioObjectID o, pid_t pid, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *q,
    UInt32 *size)
{
	if (a == NULL || size == NULL || !has_property(drv, o, pid, a)) {
		return o < O_PLUGIN || o > O_LAST ? ERR_BAD_OBJECT : ERR_UNKNOWN_PROPERTY;
	}
	*size = property(o, a, qsize, q).size;
	return 0;
}

static OSStatus
get_data(DriverRef drv, AudioObjectID o, pid_t pid, const AudioObjectPropertyAddress *a, UInt32 qsize, const void *q,
    UInt32 room, UInt32 *size, void *data)
{
	if (a == NULL || size == NULL || data == NULL || !has_property(drv, o, pid, a)) {
		return o < O_PLUGIN || o > O_LAST ? ERR_BAD_OBJECT : ERR_UNKNOWN_PROPERTY;
	}
	if (o == O_VOLUME && (a->mSelector == P_SCALAR_TO_DB || a->mSelector == P_DB_TO_SCALAR)) {
		if (room < sizeof(Float32)) {
			return ERR_BAD_SIZE;
		}
		Float32 *f = data;
		*f = a->mSelector == P_SCALAR_TO_DB ? to_db(*f) : to_scalar(*f);
		*size = sizeof(Float32);
		return 0;
	}
	pthread_mutex_lock(&lock);
	struct value v = property(o, a, qsize, q);
	pthread_mutex_unlock(&lock);
	if (v.size > room) {
		if (!v.list) {
			return ERR_BAD_SIZE;
		}
		v.size = room - room % 4;
	}
	memcpy(data, &v.u, v.size);
	if (v.cfstring) {
		CFRetain(v.u.str);
	}
	*size = v.size;
	return 0;
}

static OSStatus
set_data(DriverRef drv, AudioObjectID o, pid_t pid, const AudioObjectPropertyAddress *a, __unused UInt32 qsize,
    __unused const void *q, UInt32 size, const void *data)
{
	Boolean ok = false;
	if (a == NULL || data == NULL || is_settable(drv, o, pid, a, &ok) != 0) {
		return ERR_UNKNOWN_PROPERTY;
	}
	if (!ok) {
		return ERR_ILLEGAL;
	}
	if (o == O_VOLUME) {
		if (size != sizeof(Float32)) {
			return ERR_BAD_SIZE;
		}
		Float32 f = *(const Float32 *)data;
		pthread_mutex_lock(&lock);
		volume = a->mSelector == P_DB ? to_scalar(f) : (f < 0 ? 0 : f > 1 ? 1 : f);
		pthread_mutex_unlock(&lock);
		AudioObjectPropertyAddress changed[2] = { { P_SCALAR, SCOPE_GLOBAL, 0 }, { P_DB, SCOPE_GLOBAL, 0 } };
		if (host) {
			host->PropertiesChanged(host, O_VOLUME, 2, changed);
		}
		return 0;
	}
	if (a->mSelector == P_ACTIVE) {
		if (size != sizeof(UInt32)) {
			return ERR_BAD_SIZE;
		}
		pthread_mutex_lock(&lock);
		inactive[o] = *(const UInt32 *)data == 0;
		pthread_mutex_unlock(&lock);
		return 0;
	}
	if (a->mSelector == P_RATE) {
		return size == sizeof(Float64) && *(const Float64 *)data == RATE ? 0 : ERR_FORMAT;
	}
	if (size != sizeof(AudioStreamBasicDescription)) {
		return ERR_BAD_SIZE;
	}
	const AudioStreamBasicDescription *w = data;
	AudioStreamBasicDescription f = format_of(o);
	return w->mSampleRate == f.mSampleRate && w->mFormatID == f.mFormatID && w->mChannelsPerFrame == f.mChannelsPerFrame &&
	       w->mBitsPerChannel == f.mBitsPerChannel && (w->mFormatFlags & kAudioFormatFlagIsSignedInteger) ? 0 : ERR_FORMAT;
}

/* ---- the plug-in ---- */

static HRESULT
query_interface(void *drv, REFIID uuid, LPVOID *out)
{
	CFUUIDRef want = CFUUIDCreateFromUUIDBytes(NULL, uuid);
	Boolean ours = CFEqual(want, IUnknownUUID) || CFEqual(want, DRIVER_INTERFACE);
	CFRelease(want);
	if (out == NULL || !ours) {
		return E_NOINTERFACE;
	}
	*out = drv;             /* one driver, never freed */
	return S_OK;
}

static ULONG
add_ref(__unused void *drv)
{
	return 1;
}

static ULONG
release_ref(__unused void *drv)
{
	return 1;
}

static OSStatus
initialize(__unused DriverRef drv, HostRef h)
{
	mach_timebase_info_data_t tb;
	host = h;
	mach_timebase_info(&tb);
	ticks_per_frame = 1e9 * tb.denom / tb.numer / RATE;
	say("veuxaudio: loaded: Speaker, Hawking, Actuator\n");
	return 0;
}

static OSStatus
create_device(__unused DriverRef drv, __unused CFDictionaryRef desc, __unused const AudioServerPlugInClientInfo *c,
    __unused AudioObjectID *o)
{
	return ERR_UNSUPPORTED;
}

static OSStatus
destroy_device(__unused DriverRef drv, __unused AudioObjectID o)
{
	return ERR_UNSUPPORTED;
}

static OSStatus
device_client(__unused DriverRef drv, __unused AudioObjectID o, __unused const AudioServerPlugInClientInfo *c)
{
	return 0;
}

static OSStatus
config_change(__unused DriverRef drv, __unused AudioObjectID o, __unused UInt64 action, __unused void *info)
{
	return 0;
}

static OSStatus
start_io(__unused DriverRef drv, AudioObjectID o, __unused UInt32 client)
{
	struct device *d = device_of(o);
	if (d == NULL || o != d->id) {
		return ERR_BAD_OBJECT;
	}
	pthread_mutex_lock(&lock);
	if (d->running++ == 0) {
		d->anchor = mach_absolute_time();
		d->periods = 0;
		if (d->id == O_ACTUATOR) {
			if (haptic == -1) {
				haptic = open("/dev/veux-haptic", O_WRONLY | O_NONBLOCK);
				say("veuxaudio: the actuator starts (/dev/veux-haptic: %s)\n", haptic >= 0 ? "open" : strerror(errno));
				if (haptic < 0) {
					haptic = -2;
				}
			}
			haptic_frames = haptic_loud = 0;
		}
	}
	pthread_mutex_unlock(&lock);
	return 0;
}

static OSStatus
stop_io(__unused DriverRef drv, AudioObjectID o, __unused UInt32 client)
{
	struct device *d = device_of(o);
	if (d == NULL || o != d->id) {
		return ERR_BAD_OBJECT;
	}
	pthread_mutex_lock(&lock);
	if (d->running != 0 && --d->running == 0 && d->id == O_ACTUATOR) {
		say("veuxaudio: the actuator stops: %llu frames, %llu of them loud\n", haptic_frames, haptic_loud);
	}
	pthread_mutex_unlock(&lock);
	return 0;
}

static OSStatus
zero_time(__unused DriverRef drv, AudioObjectID o, __unused UInt32 client, Float64 *sample_time, UInt64 *host_time,
    UInt64 *seed)
{
	struct device *d = device_of(o);
	if (d == NULL) {
		return ERR_BAD_OBJECT;
	}
	Float64 per = ticks_per_frame * PERIOD;
	UInt64 now = mach_absolute_time();
	pthread_mutex_lock(&lock);
	while (now >= d->anchor + (UInt64)((Float64)(d->periods + 1) * per)) {
		d->periods++;
	}
	*sample_time = (Float64)d->periods * PERIOD;
	*host_time = d->anchor + (UInt64)((Float64)d->periods * per);
	*seed = 1;
	pthread_mutex_unlock(&lock);
	return 0;
}

static OSStatus
will_do(__unused DriverRef drv, __unused AudioObjectID o, __unused UInt32 client, UInt32 op, Boolean *will,
    Boolean *in_place)
{
	*will = op == IO_READ || op == IO_WRITE_MIX;
	*in_place = true;
	return 0;
}

static OSStatus
begin_end(__unused DriverRef drv, __unused AudioObjectID o, __unused UInt32 client, __unused UInt32 op,
    __unused UInt32 frames, __unused const AudioServerPlugInIOCycleInfo *info)
{
	return 0;
}

static OSStatus
do_io(__unused DriverRef drv, __unused AudioObjectID o, AudioObjectID stream, __unused UInt32 client, UInt32 op,
    UInt32 frames, __unused const AudioServerPlugInIOCycleInfo *info, void *buf, __unused void *secondary)
{
	const struct device *d = device_of(stream);
	if (d == NULL) {
		return ERR_BAD_OBJECT;
	}
	if (op == IO_READ) {
		memset(buf, 0, (size_t)frames * 2 * d->in_channels);   /* every input is silent */
	} else if (op == IO_WRITE_MIX && stream == O_ACTUATOR_OUT) {
		const int16_t *s = buf;
		int peak = 0;
		for (UInt32 i = 0; i < frames; i++) {
			int a = s[i] < 0 ? -s[i] : s[i];
			peak = a > peak ? a : peak;
		}
		haptic_frames += frames;
		if (peak > 1000) {
			static bool said;
			haptic_loud += frames;
			if (!said) {
				said = true;
				say("veuxaudio: the actuator plays: first waveform, peak %d of 32768\n", peak);
			}
		}
		if (haptic >= 0) {
			(void)write(haptic, buf, (size_t)frames * 2);  /* the kernel never waits */
		}
	}
	/* the speaker's output goes nowhere for now */
	return 0;
}

static DriverInterface interface = {
	NULL, query_interface, add_ref, release_ref, initialize, create_device, destroy_device, device_client, device_client,
	config_change, config_change, has_property, is_settable, get_size, get_data, set_data, start_io, stop_io, zero_time,
	will_do, begin_end, do_io, begin_end,
};
static DriverInterface *driver = &interface;

/* The factory the bundle's Info.plist names. */
void *VeuxAudio_Create(CFAllocatorRef allocator, CFUUIDRef type);

void *
VeuxAudio_Create(__unused CFAllocatorRef allocator, CFUUIDRef type)
{
	return CFEqual(type, PLUGIN_TYPE) ? &driver : NULL;
}
