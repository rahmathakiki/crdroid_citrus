// fps-booster: client user-space untuk driver Wanbai (/dev/<nama acak>).
// Target: com.dts.freefiremax. Jalankan sebagai root di Termux.
//
// Pemakaian:
//   booster /dev/<nama_device> <nilai_fps>
//
// Nama device acak tiap boot: cari di dmesg (设备创建成功 <nama>).
// Offset di bawah harus diisi dari versi game yang terpasang.
// Program menolak jalan kalau offset masih 0.

#include <dirent.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>

// Harus sama persis dengan drivers/wanbai/comm.h
typedef struct _COPY_MEMORY {
    pid_t pid;
    uintptr_t addr;
    void *buffer;
    size_t size;
} COPY_MEMORY;

typedef struct _MODULE_BASE {
    pid_t pid;
    char *name;
    uintptr_t base;
} MODULE_BASE;

enum OPERATIONS {
    OP_READ_MEM = 0x801,
    OP_WRITE_MEM = 0x802,
    OP_MODULE_BASE = 0x803,
};

#define TARGET_PKG "com.dts.freefiremax"
#define TARGET_LIB "libil2cpp.so"

// FILL: offset relatif terhadap base libil2cpp.so untuk target frame rate (int32).
static const uintptr_t OFFSET_TARGET_FPS = 0;

static pid_t find_pid(const char *pkg) {
    DIR *d = opendir("/proc");
    if (!d) return -1;
    struct dirent *e;
    pid_t found = -1;
    while ((e = readdir(d)) != NULL) {
        if (e->d_name[0] < '0' || e->d_name[0] > '9') continue;
        char path[64], buf[256] = {0};
        snprintf(path, sizeof(path), "/proc/%s/cmdline", e->d_name);
        int fd = open(path, O_RDONLY);
        if (fd < 0) continue;
        ssize_t n = read(fd, buf, sizeof(buf) - 1);
        close(fd);
        if (n > 0 && strcmp(buf, pkg) == 0) {
            found = (pid_t)atoi(e->d_name);
            break;
        }
    }
    closedir(d);
    return found;
}

int main(int argc, char **argv) {
    if (argc != 3) {
        fprintf(stderr, "pemakaian: %s /dev/<nama> <fps>\n", argv[0]);
        return 1;
    }
    if (OFFSET_TARGET_FPS == 0) {
        fprintf(stderr, "offset belum diisi, tidak ada yang ditulis\n");
        return 1;
    }

    int fps = atoi(argv[2]);
    int fd = open(argv[1], O_RDWR);
    if (fd < 0) {
        perror("open device");
        return 1;
    }

    pid_t pid = find_pid(TARGET_PKG);
    if (pid < 0) {
        fprintf(stderr, "%s tidak berjalan\n", TARGET_PKG);
        return 1;
    }

    char name[] = TARGET_LIB;
    MODULE_BASE mb = {.pid = pid, .name = name, .base = 0};
    if (ioctl(fd, OP_MODULE_BASE, &mb) != 0 || mb.base == 0) {
        fprintf(stderr, "base %s tidak ditemukan (pid %d)\n", TARGET_LIB, pid);
        return 1;
    }

    int32_t value = fps;
    COPY_MEMORY cm = {
        .pid = pid,
        .addr = mb.base + OFFSET_TARGET_FPS,
        .buffer = &value,
        .size = sizeof(value),
    };
    if (ioctl(fd, OP_WRITE_MEM, &cm) != 0) {
        fprintf(stderr, "tulis gagal\n");
        return 1;
    }

    printf("pid %d base %p: fps <- %d\n", pid, (void *)mb.base, fps);
    close(fd);
    return 0;
}
