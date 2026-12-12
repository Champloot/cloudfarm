// Counting key presses on every keyboard, whatever window has the focus.
// Only that a key went down is used: never which key.

#define _DEFAULT_SOURCE
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <unistd.h>
#ifdef __linux__
#include <linux/input.h>
#endif


#define MAXKB 32
static int kb[MAXKB], nkb;

int keys_open(int *denied) {   // returns how many keyboards it can read
#ifdef __linux__
    DIR *d = opendir("/dev/input");
    if (!d) return 0;
    struct dirent *e;
    while ((e = readdir(d)) && nkb < MAXKB) {
        if (strncmp(e->d_name, "event", 5)) continue;
        char path[300];
        snprintf(path, sizeof path, "/dev/input/%s", e->d_name);
        int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
        if (fd < 0) { if (errno == EACCES || errno == EPERM) *denied = 1; continue; }
        unsigned long bits[KEY_MAX / (8 * sizeof(long)) + 1] = {0};
        #define HAS(k) (bits[(k) / (8 * sizeof(long))] >> ((k) % (8 * sizeof(long))) & 1)
        if (ioctl(fd, EVIOCGBIT(EV_KEY, sizeof bits), bits) >= 0 && HAS(KEY_A) && HAS(KEY_Z) && HAS(KEY_SPACE))
            kb[nkb++] = fd;                          // something with letters: a keyboard
        else close(fd);
    }
    closedir(d);
#else
    (void)denied;
#endif
    return nkb;
}

int keys_poll(void) {             // how many keys went down since last time
    int n = 0;
#ifdef __linux__
    struct input_event ev[64];
    for (int i = 0; i < nkb; i++) {
        ssize_t r;
        while ((r = read(kb[i], ev, sizeof ev)) > 0)
            for (int k = 0; k < (int)(r / sizeof *ev); k++)
                if (ev[k].type == EV_KEY && ev[k].value == 1) n++;
    }
#endif
    return n;
}

