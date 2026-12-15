/*
 * veuxbluetool: stands in for /usr/sbin/BlueTool (launchd job com.apple.BlueTool, a mach service) on veux.
 *
 * bluetoothd asks BlueTool over XPC to run its "boot", "init" and "deepsleep" scripts (message RunBuiltinScript,
 * keys "script" and "btaddress"; reply "result" 0 for success, "firmware", "manufacturer") and single commands
 * (RunCommand, "command"; reply "output"). Apple's scripts are for Broadcom/Apple chips: on veux BlueTool exits 1
 * and bluetoothd never opens the controller. The WCN3990 here is already up when iOS starts (the kernel downloads
 * its firmware, veuxbtfw=1), so every script is answered as done. Each message is printed (veuxnull shows it in
 * the kernel log as |BlueTool| lines).
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dispatch/dispatch.h>

/* libxpc (in libSystem); the iPhoneOS SDK ships no <xpc/xpc.h>, so its few declarations used here */
typedef void *xpc_object_t;
typedef void *xpc_connection_t;
typedef const struct _xpc_type_s *xpc_type_t;
typedef void (^xpc_handler_t)(xpc_object_t);
extern const struct _xpc_type_s _xpc_type_dictionary, _xpc_type_connection;
#define XPC_TYPE_DICTIONARY (&_xpc_type_dictionary)
#define XPC_TYPE_CONNECTION (&_xpc_type_connection)
#define XPC_CONNECTION_MACH_SERVICE_LISTENER (1 << 0)
xpc_type_t xpc_get_type(xpc_object_t);
char *xpc_copy_description(xpc_object_t);
xpc_object_t xpc_dictionary_create_reply(xpc_object_t);
void xpc_dictionary_set_int64(xpc_object_t, const char *, int64_t);
void xpc_dictionary_set_string(xpc_object_t, const char *, const char *);
void xpc_connection_send_message(xpc_connection_t, xpc_object_t);
void xpc_release(xpc_object_t);
xpc_connection_t xpc_connection_create_mach_service(const char *, dispatch_queue_t, uint64_t);
void xpc_connection_set_event_handler(xpc_connection_t, xpc_handler_t);
void xpc_connection_resume(xpc_connection_t);

static void
answer(xpc_connection_t peer, xpc_object_t msg)
{
	if (xpc_get_type(msg) != XPC_TYPE_DICTIONARY) {
		return;
	}
	char *d = xpc_copy_description(msg);
	printf("veuxbluetool: asked %s\n", d ? d : "?");
	free(d);
	xpc_object_t reply = xpc_dictionary_create_reply(msg);
	if (reply == NULL) {
		fflush(stdout);
		return;
	}
	xpc_dictionary_set_int64(reply, "result", 0);
	xpc_dictionary_set_string(reply, "firmware", "WCN3990 (veux kernel)");
	xpc_dictionary_set_int64(reply, "manufacturer", 29);   /* Qualcomm, as Read_Local_Version answers */
	xpc_dictionary_set_string(reply, "output", "");
	xpc_connection_send_message(peer, reply);
	xpc_release(reply);
	printf("veuxbluetool: answered result 0\n");
	fflush(stdout);
}

int
main(int argc, char **argv)
{
	(void)argc; (void)argv;
	setvbuf(stdout, NULL, _IOLBF, 0);
	xpc_connection_t listener = xpc_connection_create_mach_service("com.apple.BlueTool", NULL,
	    XPC_CONNECTION_MACH_SERVICE_LISTENER);
	xpc_connection_set_event_handler(listener, ^(xpc_object_t peer) {
		if (xpc_get_type(peer) != XPC_TYPE_CONNECTION) {
			return;
		}
		xpc_connection_t c = (xpc_connection_t)peer;
		xpc_connection_set_event_handler(c, ^(xpc_object_t msg) { answer(c, msg); });
		xpc_connection_resume(c);
	});
	xpc_connection_resume(listener);
	printf("veuxbluetool: listening on com.apple.BlueTool\n");
	dispatch_main();
}
