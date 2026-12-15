/*
 * veuxsh: a command server for the phone, over the USB network only (kernel patch 0047: the phone is 192.168.7.2,
 * the PC 192.168.7.1). iOS 16 has no shell, so the commands are built in. One command per TCP connection to
 * 192.168.7.2:5142; the answer comes back on the same connection, which then closes. From the PC:
 *
 *     echo 'ps' | nc 192.168.7.2 5142
 *     tools/veuxsh.py ps           (the repository's client: also sends files for put)
 *
 * Commands:
 *     ls PATH                  the entries of a directory (type, mode, owner, size, name)
 *     cat PATH                 a file, at most 1 MiB
 *     stat PATH                one entry
 *     ps                       every process: pid, parent, uid, name
 *     kill PID [SIGNAL]        (SIGTERM by default)
 *     run PROGRAM [ARGS...]    posix_spawn it, its output and exit status back (30 s at most, then SIGKILL)
 *     spawn PROGRAM [ARGS...]  start it and return at once: its pid, its output in /private/var/veux/spawn-PID.log
 *     sysctl NAME              a string or integer sysctl
 *     ioprop PATH KEY          an IORegistry property, as XML (PATH like IODeviceTree:/product, IOService:/...)
 *     put PATH [MODE]          write a file: the bytes after the command line, up to the end of the connection
 *                              (octal MODE, 0644 by default; written beside it, then renamed), e.g.
 *                              { echo 'put /private/var/veux/t 755'; cat t; } | nc -N 192.168.7.2 5142
 *     gpureg REG [COUNT]       GPU registers, read live (kernel sysctl kern.veuxgpureg; REG in words, hex or decimal)
 *     gpuregw REG VALUE        write one (kern.veuxgpuregw, only with boot-arg veuxgpuregw=1; logged by the kernel)
 *     dmesg                    the kernel's message buffer (what the console log keeps, from boot)
 *     rm PATH                  remove a file
 *     mkdir PATH
 *     reboot [fastboot|recovery]   restart now (kernel patch 0052, sysctl kern.veuxreboot); the mode is a request to
 *                              the bootloader, which may not honour it
 *     help
 *
 * Arguments are separated by spaces; no quoting. Runs as root (launchd job from tools/veux-root-tweaks.py --veuxsh),
 * and only when the kernel was started with boot-arg veuxsh=1: anyone with the phone and a cable would have a root
 * command line, so it is off unless asked for. It binds to 192.168.7.2 only, never to Wi-Fi or cellular.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <poll.h>
#include <pwd.h>
#include <signal.h>
#include <spawn.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>

extern char **environ;
extern int proc_kmsgbuf(void *buffer, uint32_t buffersize);

#define PORT 5142
#define MAX_ARGS 32
#define MAX_LINE 4096

static void
say(int fd, const char *fmt, ...)
{
	char buf[8192];
	va_list ap;
	va_start(ap, fmt);
	int n = vsnprintf(buf, sizeof(buf), fmt, ap);
	va_end(ap);
	if (n > (int)sizeof(buf) - 1) {
		n = (int)sizeof(buf) - 1;
	}
	for (int off = 0; off < n;) {
		ssize_t w = write(fd, buf + off, (size_t)(n - off));
		if (w <= 0) {
			return;
		}
		off += (int)w;
	}
}

static bool
boot_arg_on(void)
{
	char args[1024] = {0};
	size_t len = sizeof(args) - 1;
	if (sysctlbyname("kern.bootargs", args, &len, NULL, 0) != 0) {
		return false;
	}
	for (char *t = strtok(args, " "); t; t = strtok(NULL, " ")) {
		if (strcmp(t, "veuxsh=1") == 0) {
			return true;
		}
	}
	return false;
}

static char
type_of(mode_t m)
{
	return S_ISDIR(m) ? 'd' : S_ISLNK(m) ? 'l' : S_ISCHR(m) ? 'c' : S_ISBLK(m) ? 'b' : S_ISSOCK(m) ? 's' :
	       S_ISFIFO(m) ? 'p' : '-';
}

static void
cmd_ls(int fd, const char *path)
{
	DIR *d = opendir(path);
	if (d == NULL) {
		say(fd, "ls: %s: %s\n", path, strerror(errno));
		return;
	}
	struct dirent *e;
	while ((e = readdir(d)) != NULL) {
		char full[MAXPATHLEN];
		struct stat st;
		snprintf(full, sizeof(full), "%s/%s", path, e->d_name);
		if (lstat(full, &st) != 0) {
			say(fd, "?          %s\n", e->d_name);
			continue;
		}
		say(fd, "%c%04o %5u %5u %10lld %s\n", type_of(st.st_mode), st.st_mode & 07777, st.st_uid, st.st_gid,
		    (long long)st.st_size, e->d_name);
	}
	closedir(d);
}

static void
cmd_stat(int fd, const char *path)
{
	struct stat st;
	if (lstat(path, &st) != 0) {
		say(fd, "stat: %s: %s\n", path, strerror(errno));
		return;
	}
	say(fd, "%c%04o uid %u gid %u size %lld inode %llu mtime %ld\n", type_of(st.st_mode), st.st_mode & 07777,
	    st.st_uid, st.st_gid, (long long)st.st_size, (unsigned long long)st.st_ino, (long)st.st_mtimespec.tv_sec);
}

static void
cmd_cat(int fd, const char *path)
{
	int f = open(path, O_RDONLY);
	if (f < 0) {
		say(fd, "cat: %s: %s\n", path, strerror(errno));
		return;
	}
	char buf[16384];
	size_t total = 0;
	ssize_t n;
	while (total < (1u << 20) && (n = read(f, buf, sizeof(buf))) > 0) {
		if (write(fd, buf, (size_t)n) != n) {
			break;
		}
		total += (size_t)n;
	}
	close(f);
}

static void
cmd_ps(int fd)
{
	int mib[3] = {CTL_KERN, KERN_PROC, KERN_PROC_ALL};
	size_t len = 0;
	if (sysctl(mib, 3, NULL, &len, NULL, 0) != 0) {
		say(fd, "ps: %s\n", strerror(errno));
		return;
	}
	len += len / 4;
	struct kinfo_proc *p = malloc(len);
	if (p == NULL || sysctl(mib, 3, p, &len, NULL, 0) != 0) {
		say(fd, "ps: %s\n", strerror(errno));
		free(p);
		return;
	}
	say(fd, "  PID  PPID   UID NAME\n");
	for (size_t i = 0; i < len / sizeof(*p); i++) {
		say(fd, "%5d %5d %5u %s\n", p[i].kp_proc.p_pid, p[i].kp_eproc.e_ppid, p[i].kp_eproc.e_ucred.cr_uid,
		    p[i].kp_proc.p_comm);
	}
	free(p);
}

static void
cmd_run(int fd, char **argv)
{
	int out[2];
	if (pipe(out) != 0) {
		say(fd, "run: pipe: %s\n", strerror(errno));
		return;
	}
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_adddup2(&fa, out[1], 1);
	posix_spawn_file_actions_adddup2(&fa, out[1], 2);
	posix_spawn_file_actions_addclose(&fa, out[0]);
	pid_t pid;
	int err = posix_spawn(&pid, argv[0], &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	close(out[1]);
	if (err != 0) {
		say(fd, "run: %s: %s\n", argv[0], strerror(err));
		close(out[0]);
		return;
	}
	time_t end = time(NULL) + 30;
	char buf[4096];
	for (;;) {
		struct pollfd pf = {out[0], POLLIN, 0};
		int left = (int)(end - time(NULL));
		if (left <= 0) {
			kill(pid, SIGKILL);
			say(fd, "\nrun: 30 s, killed\n");
			break;
		}
		if (poll(&pf, 1, left * 1000) <= 0) {
			continue;
		}
		ssize_t n = read(out[0], buf, sizeof(buf));
		if (n <= 0) {
			break;
		}
		if (write(fd, buf, (size_t)n) != n) {
			break;
		}
	}
	close(out[0]);
	int status = 0;
	waitpid(pid, &status, 0);
	if (WIFSIGNALED(status)) {
		say(fd, "[pid %d: signal %d]\n", pid, WTERMSIG(status));
	} else {
		say(fd, "[pid %d: status %d]\n", pid, WEXITSTATUS(status));
	}
}

static void
cmd_spawn(int fd, char **argv)
{
	mkdir("/private/var/veux", 0755);
	char tmp[] = "/private/var/veux/spawn-new.log";
	posix_spawn_file_actions_t fa;
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
	posix_spawn_file_actions_addopen(&fa, 1, tmp, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	posix_spawn_file_actions_adddup2(&fa, 1, 2);
	pid_t pid;
	int err = posix_spawn(&pid, argv[0], &fa, NULL, argv, environ);
	posix_spawn_file_actions_destroy(&fa);
	if (err != 0) {
		say(fd, "spawn: %s: %s\n", argv[0], strerror(err));
		return;
	}
	char log[64];
	snprintf(log, sizeof(log), "/private/var/veux/spawn-%d.log", pid);
	rename(tmp, log);
	say(fd, "spawn: pid %d, output in %s\n", pid, log);
}

static void
cmd_sysctl(int fd, const char *name)
{
	char buf[4096];
	size_t len = sizeof(buf);
	if (sysctlbyname(name, buf, &len, NULL, 0) != 0) {
		say(fd, "sysctl: %s: %s\n", name, strerror(errno));
		return;
	}
	if (len == 4) {
		say(fd, "%s = %d\n", name, *(int *)buf);
	} else if (len == 8) {
		say(fd, "%s = %lld\n", name, *(long long *)buf);
	} else {
		say(fd, "%s = %.*s\n", name, (int)len, buf);
	}
}

static void
cmd_ioprop(int fd, const char *path, const char *key)
{
	io_registry_entry_t e = IORegistryEntryFromPath(kIOMainPortDefault, path);
	if (e == MACH_PORT_NULL) {
		say(fd, "ioprop: no entry %s\n", path);
		return;
	}
	CFStringRef k = CFStringCreateWithCString(NULL, key, kCFStringEncodingUTF8);
	CFTypeRef v = IORegistryEntryCreateCFProperty(e, k, NULL, 0);
	CFRelease(k);
	IOObjectRelease(e);
	if (v == NULL) {
		say(fd, "ioprop: %s has no %s\n", path, key);
		return;
	}
	CFDataRef x = CFPropertyListCreateData(NULL, v, kCFPropertyListXMLFormat_v1_0, 0, NULL);
	if (x != NULL) {
		say(fd, "%.*s", (int)CFDataGetLength(x), (const char *)CFDataGetBytePtr(x));
		CFRelease(x);
	}
	CFRelease(v);
}

static void
cmd_put(int fd, const char *path, const char *mode, const char *have, size_t have_len)
{
	char tmp[MAXPATHLEN];
	snprintf(tmp, sizeof(tmp), "%s.veuxsh-put", path);
	int f = open(tmp, O_WRONLY | O_CREAT | O_TRUNC, 0600);
	if (f < 0) {
		say(fd, "put: %s: %s\n", tmp, strerror(errno));
		return;
	}
	size_t total = 0;
	bool ok = true;
	if (have_len > 0) {
		ok = write(f, have, have_len) == (ssize_t)have_len;
		total += have_len;
	}
	char buf[16384];
	while (ok) {
		struct pollfd pf = {fd, POLLIN, 0};
		if (poll(&pf, 1, 30000) <= 0) {
			say(fd, "put: no data for 30 s\n");
			ok = false;
			break;
		}
		ssize_t n = read(fd, buf, sizeof(buf));
		if (n == 0) {
			break;
		}
		if (n < 0 || write(f, buf, (size_t)n) != n) {
			ok = false;
			break;
		}
		total += (size_t)n;
	}
	mode_t m = mode ? (mode_t)strtoul(mode, NULL, 8) : 0644;
	if (close(f) != 0 || !ok || fchmodat(AT_FDCWD, tmp, m & 07777, 0) != 0 || rename(tmp, path) != 0) {
		say(fd, "put: %s: failed (%s)\n", path, strerror(errno));
		unlink(tmp);
		return;
	}
	say(fd, "put: %s: %zu bytes, mode %04o\n", path, total, m & 07777);
}

static void
cmd_dmesg(int fd)
{
	uint32_t size = 4u << 20;
	char *b = malloc(size);
	if (b == NULL) {
		say(fd, "dmesg: no memory\n");
		return;
	}
	int n = proc_kmsgbuf(b, size);
	if (n <= 0) {
		say(fd, "dmesg: %s\n", strerror(errno));
	} else {
		/* the buffer is a ring with NULs where it was never written */
		for (int i = 0; i < n;) {
			int j = i;
			while (j < n && b[j] != 0) {
				j++;
			}
			if (j > i && write(fd, b + i, (size_t)(j - i)) != j - i) {
				break;
			}
			i = j + 1;
		}
	}
	free(b);
}

static void
cmd_gpureg(int fd, const char *reg, const char *count)
{
	uint32_t r = (uint32_t)strtoul(reg, NULL, 0), n = count ? (uint32_t)strtoul(count, NULL, 0) : 1;
	for (uint32_t i = 0; i < n && i < 256; i++) {
		uint32_t sel = r + i, v = 0;
		size_t len = sizeof(v);
		if (sysctlbyname("kern.veuxgpureg", &v, &len, &sel, sizeof(sel)) != 0) {
			say(fd, "gpureg %#x: %s\n", sel, strerror(errno));
			return;
		}
		say(fd, "%#06x = %#010x\n", sel, v);
	}
}

static void
cmd_gpuregw(int fd, const char *reg, const char *value)
{
	uint32_t rv[2] = {(uint32_t)strtoul(reg, NULL, 0), (uint32_t)strtoul(value, NULL, 0)};
	if (sysctlbyname("kern.veuxgpuregw", NULL, NULL, rv, sizeof(rv)) != 0) {
		say(fd, "gpuregw: %s\n", strerror(errno));
		return;
	}
	cmd_gpureg(fd, reg, NULL);
}

static void
cmd_reboot(int fd, const char *mode)
{
	int m = 0;
	if (mode && strcmp(mode, "fastboot") == 0) {
		m = 1;
	} else if (mode && strcmp(mode, "recovery") == 0) {
		m = 2;
	} else if (mode) {
		say(fd, "reboot: fastboot or recovery, or nothing\n");
		return;
	}
	say(fd, "reboot: now\n");
	sync();
	if (sysctlbyname("kern.veuxreboot", NULL, NULL, &m, sizeof(m)) != 0) {
		say(fd, "reboot: kern.veuxreboot: %s\n", strerror(errno));
	}
}

static void
serve(int fd)
{
	char line[MAX_LINE];
	size_t len = 0;
	while (len < sizeof(line) - 1) {
		struct pollfd pf = {fd, POLLIN, 0};
		if (poll(&pf, 1, 10000) <= 0) {
			return;
		}
		ssize_t n = read(fd, line + len, sizeof(line) - 1 - len);
		if (n <= 0) {
			break;
		}
		len += (size_t)n;
		if (memchr(line, '\n', len) != NULL) {
			break;
		}
	}
	line[len] = 0;
	char *rest = NULL;
	size_t rest_len = 0;
	char *nl = memchr(line, '\n', len);
	if (nl) {
		rest = nl + 1;
		rest_len = len - (size_t)(rest - line);
		*nl = 0;
	}
	char *cr = strchr(line, '\r');
	if (cr) {
		*cr = 0;
	}
	char *argv[MAX_ARGS + 1];
	int argc = 0;
	for (char *t = strtok(line, " "); t && argc < MAX_ARGS; t = strtok(NULL, " ")) {
		argv[argc++] = t;
	}
	argv[argc] = NULL;
	if (argc == 0 || strcmp(argv[0], "help") == 0) {
		say(fd, "ls PATH | cat PATH | stat PATH | ps | kill PID [SIG] | run PROGRAM [ARGS] | spawn PROGRAM [ARGS] | sysctl NAME | "
		    "ioprop PATH KEY | gpureg REG [N] | gpuregw REG VAL | dmesg | put PATH [MODE] | rm PATH | mkdir PATH | reboot [fastboot|recovery]\n");
	} else if (strcmp(argv[0], "put") == 0 && (argc == 2 || argc == 3)) {
		cmd_put(fd, argv[1], argc == 3 ? argv[2] : NULL, rest, rest_len);
	} else if (strcmp(argv[0], "gpureg") == 0 && (argc == 2 || argc == 3)) {
		cmd_gpureg(fd, argv[1], argc == 3 ? argv[2] : NULL);
	} else if (strcmp(argv[0], "gpuregw") == 0 && argc == 3) {
		cmd_gpuregw(fd, argv[1], argv[2]);
	} else if (strcmp(argv[0], "dmesg") == 0) {
		cmd_dmesg(fd);
	} else if (strcmp(argv[0], "rm") == 0 && argc == 2) {
		say(fd, unlink(argv[1]) == 0 ? "ok\n" : "rm: failed\n");
	} else if (strcmp(argv[0], "mkdir") == 0 && argc == 2) {
		say(fd, mkdir(argv[1], 0755) == 0 ? "ok\n" : "mkdir: failed\n");
	} else if (strcmp(argv[0], "reboot") == 0 && argc <= 2) {
		cmd_reboot(fd, argc == 2 ? argv[1] : NULL);
	} else if (strcmp(argv[0], "ls") == 0 && argc == 2) {
		cmd_ls(fd, argv[1]);
	} else if (strcmp(argv[0], "cat") == 0 && argc == 2) {
		cmd_cat(fd, argv[1]);
	} else if (strcmp(argv[0], "stat") == 0 && argc == 2) {
		cmd_stat(fd, argv[1]);
	} else if (strcmp(argv[0], "ps") == 0) {
		cmd_ps(fd);
	} else if (strcmp(argv[0], "kill") == 0 && argc >= 2) {
		int sig = argc > 2 ? atoi(argv[2]) : SIGTERM;
		if (kill(atoi(argv[1]), sig) == 0) {
			say(fd, "ok\n");
		} else {
			say(fd, "kill: %s\n", strerror(errno));
		}
	} else if (strcmp(argv[0], "run") == 0 && argc >= 2) {
		cmd_run(fd, argv + 1);
	} else if (strcmp(argv[0], "spawn") == 0 && argc >= 2) {
		cmd_spawn(fd, argv + 1);
	} else if (strcmp(argv[0], "sysctl") == 0 && argc == 2) {
		cmd_sysctl(fd, argv[1]);
	} else if (strcmp(argv[0], "ioprop") == 0 && argc == 3) {
		cmd_ioprop(fd, argv[1], argv[2]);
	} else {
		say(fd, "?: %s (help)\n", argv[0]);
	}
}

int
main(void)
{
	setvbuf(stdout, NULL, _IONBF, 0);
	signal(SIGPIPE, SIG_IGN);
	if (!boot_arg_on()) {
		/* (launchd would start it again: stay, idle, so it is not restarted every 10 s) */
		for (;;) {
			pause();
		}
	}
	struct sockaddr_in a = {0};
	a.sin_len = sizeof(a);
	a.sin_family = AF_INET;
	a.sin_port = htons(PORT);
	a.sin_addr.s_addr = inet_addr("192.168.7.2");
	int s = -1;
	/* the USB interface comes up some time after launchd starts us */
	for (;;) {
		s = socket(AF_INET, SOCK_STREAM, 0);
		int one = 1;
		setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &one, sizeof(one));
		if (s >= 0 && bind(s, (struct sockaddr *)&a, sizeof(a)) == 0 && listen(s, 4) == 0) {
			break;
		}
		if (s >= 0) {
			close(s);
		}
		sleep(5);
	}
	printf("veuxsh: listening on 192.168.7.2:%d\n", PORT);
	for (;;) {
		int c = accept(s, NULL, NULL);
		/* children from spawn that have ended (run waits for its own inside serve) */
		while (waitpid(-1, NULL, WNOHANG) > 0) {
		}
		if (c < 0) {
			continue;
		}
		serve(c);
		close(c);
	}
}
