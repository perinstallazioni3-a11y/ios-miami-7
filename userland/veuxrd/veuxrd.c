/*
 * veuxrd: read files off the phone through veuxsh's "run" (raw output, 30 s a run), past "cat"'s 1 MiB.
 *   veuxrd -l DIR            every regular file under DIR, one per line: "SIZE PATH"
 *   veuxrd PATH OFFSET LEN   LEN bytes of PATH from OFFSET, raw
 * Used to copy iOS's unified logs (/private/var/db/diagnostics, /private/var/db/uuidtext) to the PC, where they are
 * read locally and never committed.
 */
#include <dirent.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static void
walk(const char *dir)
{
	DIR *d = opendir(dir);
	if (!d) {
		return;
	}
	struct dirent *e;
	while ((e = readdir(d))) {
		if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) {
			continue;
		}
		char p[1024];
		snprintf(p, sizeof(p), "%s/%s", dir, e->d_name);
		struct stat st;
		if (lstat(p, &st) != 0) {
			continue;
		}
		if (S_ISDIR(st.st_mode)) {
			walk(p);
		} else if (S_ISREG(st.st_mode)) {
			printf("%lld %s\n", (long long)st.st_size, p);
		}
	}
	closedir(d);
}

int
main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "-l")) {
		walk(argv[2]);
		return 0;
	}
	if (argc != 4) {
		fprintf(stderr, "veuxrd -l DIR | veuxrd PATH OFFSET LEN\n");
		return 2;
	}
	int f = open(argv[1], O_RDONLY);
	if (f < 0) {
		perror(argv[1]);
		return 1;
	}
	off_t off = strtoll(argv[2], NULL, 0);
	long long left = strtoll(argv[3], NULL, 0);
	static char buf[65536];
	while (left > 0) {
		ssize_t n = pread(f, buf, left < (long long)sizeof(buf) ? (size_t)left : sizeof(buf), off);
		if (n <= 0) {
			break;
		}
		if (write(1, buf, (size_t)n) != n) {
			return 1;
		}
		off += n;
		left -= n;
	}
	close(f);
	return 0;
}
