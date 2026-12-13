// ring0tool: userspace client for /dev/ring0rw
// build (Termux): clang -O2 -o ring0tool ring0tool.c
// run as root:    su -c './ring0tool <cmd> ...'
#include <ctype.h>
#include <dirent.h>
#include <fcntl.h>
#include <linux/ioctl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

struct ring0rw_req {
	int32_t  pid;
	uint32_t len;
	uint64_t addr;
	uint64_t buf;
};

#define RING0RW_IOC_MAGIC 'R'
#define RING0RW_READ  _IOWR(RING0RW_IOC_MAGIC, 1, struct ring0rw_req)
#define RING0RW_WRITE _IOWR(RING0RW_IOC_MAGIC, 2, struct ring0rw_req)

#define CHUNK ((uint64_t)64 * 1024)

static int dev_fd = -1;

static int dev_open(void)
{
	dev_fd = open("/dev/ring0rw", O_RDWR);
	if (dev_fd < 0) {
		perror("open /dev/ring0rw");
		return -1;
	}
	return 0;
}

static int rw(int32_t pid, uint64_t addr, void *buf, uint32_t len, int write)
{
	struct ring0rw_req req = {
		.pid = pid, .len = len, .addr = addr, .buf = (uint64_t)(uintptr_t)buf,
	};
	if (ioctl(dev_fd, write ? RING0RW_WRITE : RING0RW_READ, &req) < 0) {
		perror("ioctl");
		return -1;
	}
	return (int)req.len;
}

static int find_pid(const char *name)
{
	DIR *d = opendir("/proc");
	struct dirent *e;
	int found = -1;
	if (!d)
		return -1;
	while ((e = readdir(d))) {
		char path[300], cmd[256] = {0};
		FILE *f;
		if (!isdigit((unsigned char)e->d_name[0]))
			continue;
		snprintf(path, sizeof(path), "/proc/%s/cmdline", e->d_name);
		f = fopen(path, "r");
		if (!f)
			continue;
		if (fread(cmd, 1, sizeof(cmd) - 1, f) == 0) {
			fclose(f);
			continue;
		}
		fclose(f);
		if (strcmp(cmd, name) == 0) {
			found = atoi(e->d_name);
			break;
		}
	}
	closedir(d);
	return found;
}

// lowest start address of a mapping whose path contains module, and its file offset 0 base
static int module_base(int32_t pid, const char *module, uint64_t *base, uint64_t *end)
{
	char path[64], line[512];
	FILE *f;
	int ok = 0;
	uint64_t lo = UINT64_MAX, hi = 0;
	snprintf(path, sizeof(path), "/proc/%d/maps", pid);
	f = fopen(path, "r");
	if (!f)
		return -1;
	while (fgets(line, sizeof(line), f)) {
		uint64_t s, e;
		if (!strstr(line, module))
			continue;
		if (sscanf(line, "%lx-%lx", &s, &e) != 2)
			continue;
		if (s < lo) lo = s;
		if (e > hi) hi = e;
		ok = 1;
	}
	fclose(f);
	if (!ok)
		return -1;
	*base = lo;
	*end = hi;
	return 0;
}

static int parse_pattern(const char *pat, uint8_t *bytes, uint8_t *mask, size_t max)
{
	size_t n = 0;
	char *copy = strdup(pat), *tok, *save = NULL;
	if (!copy)
		return -1;
	for (tok = strtok_r(copy, " ", &save); tok && n < max; tok = strtok_r(NULL, " ", &save)) {
		if (!strcmp(tok, "??")) {
			bytes[n] = 0;
			mask[n] = 0;
		} else {
			bytes[n] = (uint8_t)strtoul(tok, NULL, 16);
			mask[n] = 1;
		}
		n++;
	}
	free(copy);
	return (int)n;
}

static int32_t resolve_pid(const char *arg)
{
	if (isdigit((unsigned char)arg[0]))
		return (int32_t)atoi(arg);
	return (int32_t)find_pid(arg);
}

static int32_t need_pid(const char *arg)
{
	int32_t p = resolve_pid(arg);
	if (p <= 0) {
		fprintf(stderr, "process not found: %s (game belum jalan?)\n", arg);
		exit(1);
	}
	return p;
}

static void usage(void)
{
	fprintf(stderr,
		"usage:\n"
		"  ring0tool pid <process-cmdline>\n"
		"  ring0tool base <pid|package> <module-name>\n"
		"  ring0tool read <pid|package> <hexaddr> <len>\n"
		"  ring0tool write <pid|package> <hexaddr> <hexbytes>\n"
		"  ring0tool scan <pid|package> <module-name> \"AA BB ?? CC\"\n");
}

int main(int argc, char **argv)
{
	if (argc < 2) {
		usage();
		return 1;
	}

	if (!strcmp(argv[1], "pid") && argc == 3) {
		int p = find_pid(argv[2]);
		if (p < 0) {
			fprintf(stderr, "not found\n");
			return 1;
		}
		printf("%d\n", p);
		return 0;
	}

	if (dev_open())
		return 1;

	if (!strcmp(argv[1], "base") && argc == 4) {
		uint64_t b, e;
		if (module_base(need_pid(argv[2]), argv[3], &b, &e)) {
			fprintf(stderr, "module not mapped\n");
			return 1;
		}
		printf("base 0x%lx end 0x%lx\n", (unsigned long)b, (unsigned long)e);
		return 0;
	}

	if (!strcmp(argv[1], "read") && argc == 5) {
		int32_t pid = need_pid(argv[2]);
		uint64_t addr = strtoull(argv[3], NULL, 16);
		uint32_t len = (uint32_t)strtoul(argv[4], NULL, 0);
		uint8_t *buf = malloc(len);
		int got;
		if (!buf)
			return 1;
		got = rw(pid, addr, buf, len, 0);
		for (int i = 0; got > 0 && i < got; i++) {
			printf("%02x%s", buf[i], (i % 16 == 15) ? "\n" : " ");
		}
		printf("\n[%d bytes]\n", got);
		free(buf);
		return got > 0 ? 0 : 1;
	}

	if (!strcmp(argv[1], "write") && argc == 5) {
		int32_t pid = need_pid(argv[2]);
		uint64_t addr = strtoull(argv[3], NULL, 16);
		size_t hl = strlen(argv[4]) / 2;
		uint8_t *buf = malloc(hl);
		int put;
		if (!buf)
			return 1;
		for (size_t i = 0; i < hl; i++) {
			char t[3] = { argv[4][i * 2], argv[4][i * 2 + 1], 0 };
			buf[i] = (uint8_t)strtoul(t, NULL, 16);
		}
		put = rw(pid, addr, buf, (uint32_t)hl, 1);
		printf("wrote %d bytes\n", put);
		free(buf);
		return put > 0 ? 0 : 1;
	}

	if (!strcmp(argv[1], "scan") && argc == 5) {
		int32_t pid = need_pid(argv[2]);
		const char *module = argv[3];
		uint8_t pat[256], mask[256];
		int plen = parse_pattern(argv[4], pat, mask, sizeof(pat));
		uint64_t mstart, mend;
		uint8_t *chunk;
		int hits = 0;

		if (plen <= 0) {
			fprintf(stderr, "bad pattern\n");
			return 1;
		}
		if (module_base(pid, module, &mstart, &mend)) {
			fprintf(stderr, "module not mapped\n");
			return 1;
		}
		chunk = malloc((size_t)(CHUNK + plen));
		if (!chunk)
			return 1;

		for (uint64_t a = mstart; a < mend; a += CHUNK) {
			uint64_t left = mend - a;
			uint64_t cap = CHUNK + (uint64_t)plen;
			uint32_t want = (uint32_t)(left < cap ? left : cap);
			int got = rw(pid, a, chunk, want, 0);
			if (got < plen)
				continue;
			for (int i = 0; i + plen <= got; i++) {
				int match = 1;
				for (int j = 0; j < plen; j++) {
					if (mask[j] && chunk[i + j] != pat[j]) {
						match = 0;
						break;
					}
				}
				if (match) {
					printf("0x%lx (offset 0x%lx)\n",
					       (unsigned long)(a + i),
					       (unsigned long)(a + i - mstart));
					hits++;
				}
			}
		}
		printf("%d hit(s)\n", hits);
		free(chunk);
		return 0;
	}

	usage();
	return 1;
}
