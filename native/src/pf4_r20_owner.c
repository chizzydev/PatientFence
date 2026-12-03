/* PF-F4 R20: same-host cooperative single-writer gate, fail closed.
 * flock is associated with the open file description; journal library's
 * independent open/close does not release this ownership lock.
 * Caller MUST NOT fork a worker after ownership is acquired.
 * This is not a cross-machine, malicious-admin or disk-rollback authority.
 */
#define _POSIX_C_SOURCE 200809L
#include "pf4_r20_owner.h"
#include <errno.h>
#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <sys/types.h>
#include <unistd.h>

static int owner_fd = -1;
static dev_t owner_dev;
static ino_t owner_ino;
static const char *owner_path = NULL;

int pf4_r20_owner_acquire(const char *path) {
    struct stat st, now;
    int fd;
    int saved;
    if (!path || !*path || owner_fd != -1) { errno = EINVAL; return -1; }
    fd = open(path, O_RDWR | O_NOFOLLOW | O_CLOEXEC);
    if (fd < 0) return -1;
    if (fstat(fd, &st) != 0) {
        saved = errno; (void)close(fd); errno = saved; return -1;
    }
    if (!S_ISREG(st.st_mode) || st.st_size != 128 || st.st_nlink != 1) {
        (void)close(fd); errno = EBADMSG; return -1;
    }
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        saved = errno; (void)close(fd); errno = saved; return -1;
    }
    if (lstat(path, &now) != 0) {
        saved = errno; (void)flock(fd, LOCK_UN); (void)close(fd);
        errno = saved; return -1;
    }
    if (!S_ISREG(now.st_mode) || now.st_dev != st.st_dev ||
        now.st_ino != st.st_ino || now.st_nlink != 1 ||
        now.st_size != 128) {
        (void)flock(fd, LOCK_UN); (void)close(fd);
        errno = ESTALE; return -1;
    }
    owner_fd = fd;
    owner_dev = st.st_dev;
    owner_ino = st.st_ino;
    owner_path = path;
    return 0;
}
int pf4_r20_owner_assert(void) {
    struct stat st;
    struct stat path_st;
    if (owner_fd < 0) { errno = EPERM; return -1; }
    if (fstat(owner_fd, &st) != 0) return -1;
    if (!S_ISREG(st.st_mode) || st.st_size != 128 ||
        st.st_dev != owner_dev || st.st_ino != owner_ino ||
        !owner_path || lstat(owner_path, &path_st) != 0 ||
        !S_ISREG(path_st.st_mode) || path_st.st_nlink != 1 ||
        path_st.st_size != 128 || path_st.st_dev != owner_dev ||
        path_st.st_ino != owner_ino) {
        errno = ESTALE; return -1;
    }
    return 0;
}
void pf4_r20_owner_release(void) {
    if (owner_fd >= 0) {
        (void)flock(owner_fd, LOCK_UN);
        (void)close(owner_fd);
        owner_fd = -1;
        owner_path = NULL;
    }
}
