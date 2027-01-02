/**
 * @file posix_fs.c
 * @brief POSIX 文件 I/O 适配层（对接 ek_platform VFS：open/read/write/close/lseek/pread/pwrite/ioctl/fcntl/stat/fstat/poll/isatty/access/mkdir/rmdir）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1)

#    include <stdarg.h>
#    include <string.h>
#    include <fcntl.h>
#    include <unistd.h>
#    include <poll.h>
#    include <sys/stat.h>
#    include <sys/ioctl.h>

#    include "ek/vfs/vfs_core.h"

static void _fill_posix_stat(const ek_vfs_stat_t *vst, struct stat *st)
{
    memset(st, 0, sizeof(*st));

    switch (vst->type)
    {
        case EK_VFS_DIR:
        case EK_VFS_MOUNT:
            st->st_mode = (mode_t)(S_IFDIR | 0755U);
            break;
        case EK_VFS_DEV:
        default:
            st->st_mode = (mode_t)(S_IFCHR | 0666U);
            break;
    }

    st->st_nlink = (nlink_t)1U;
    st->st_size = (off_t)vst->size;
    st->st_blksize = (blksize_t)512;
    st->st_blocks = (blkcnt_t)((vst->size + 511) / 512);
}

int open(const char *path, int flags, ...)
{
    if (!path)
    {
        errno = EINVAL;
        return -1;
    }

    int ret;
    if (flags & O_CREAT)
    {
        va_list ap;
        va_start(ap, flags);
        mode_t mode = (mode_t)va_arg(ap, unsigned int);
        va_end(ap);
        ret = ek_vfs_open(path, flags, mode);
    }
    else
    {
        ret = ek_vfs_open(path, flags);
    }

    return posix_errno_ret(ret);
}

ssize_t read(int fd, void *buf, size_t count)
{
    ssize_t ret = ek_vfs_read(fd, buf, count);
    if (ret < 0)
    {
        errno = (int)(-ret);
        return -1;
    }
    return ret;
}

ssize_t write(int fd, const void *buf, size_t count)
{
    ssize_t ret = ek_vfs_write(fd, buf, count);
    if (ret < 0)
    {
        errno = (int)(-ret);
        return -1;
    }
    return ret;
}

int close(int fd)
{
    int ret = ek_vfs_close(fd);
    return posix_errno_ret(ret);
}

off_t lseek(int fd, off_t offset, int whence)
{
    ek_off_t ret = ek_vfs_lseek(fd, (ek_off_t)offset, whence);
    if (ret < 0)
    {
        errno = (int)(-ret);
        return (off_t)-1;
    }
    return (off_t)ret;
}

ssize_t pread(int fd, void *buf, size_t count, off_t offset)
{
    ssize_t ret = ek_vfs_pread(fd, buf, count, (ek_off_t)offset);
    if (ret < 0)
    {
        errno = (int)(-ret);
        return -1;
    }
    return ret;
}

ssize_t pwrite(int fd, const void *buf, size_t count, off_t offset)
{
    ssize_t ret = ek_vfs_pwrite(fd, buf, count, (ek_off_t)offset);
    if (ret < 0)
    {
        errno = (int)(-ret);
        return -1;
    }
    return ret;
}

int ioctl(int fd, unsigned long request, ...)
{
    va_list ap;
    va_start(ap, request);
    void *arg = va_arg(ap, void *);
    va_end(ap);

    int ret = ek_vfs_ioctl(fd, (uint32_t)request, arg);
    return posix_errno_ret(ret);
}

int fcntl(int fd, int cmd, ...)
{
    switch (cmd)
    {
        case F_GETFD:
            {
                int fl = ek_vfs_get_flags(fd);
                if (fl < 0) return posix_errno_ret(fl);
                return 0;
            }
        case F_SETFD:
            {
                int fl = ek_vfs_get_flags(fd);
                if (fl < 0) return posix_errno_ret(fl);
                va_list ap;
                va_start(ap, cmd);
                int fd_flags = va_arg(ap, int);
                va_end(ap);
                __EK_UNUSED(fd_flags);
                return 0;
            }
        case F_GETFL:
            {
                int fl = ek_vfs_get_flags(fd);
                return posix_errno_ret(fl);
            }
        case F_SETFL:
            {
                va_list ap;
                va_start(ap, cmd);
                int new_flags = va_arg(ap, int);
                va_end(ap);
                int ret = ek_vfs_set_flags(fd, new_flags);
                return posix_errno_ret(ret);
            }
        default:
            errno = ENOSYS;
            return -1;
    }
}

int stat(const char *path, struct stat *st)
{
    if (!path || !st)
    {
        errno = EINVAL;
        return -1;
    }

    ek_vfs_stat_t vst;
    int ret = ek_vfs_stat(path, &vst);
    if (ret < 0) return posix_errno_ret(ret);

    _fill_posix_stat(&vst, st);
    return 0;
}

int lstat(const char *path, struct stat *st)
{
    return stat(path, st);
}

int fstat(int fd, struct stat *st)
{
    if (!st)
    {
        errno = EINVAL;
        return -1;
    }

    ek_vfs_stat_t vst;
    int ret = ek_vfs_fstat(fd, &vst);
    if (ret < 0) return posix_errno_ret(ret);

    _fill_posix_stat(&vst, st);
    return 0;
}

int access(const char *path, int amode)
{
    if (!path || (amode & ~(F_OK | R_OK | W_OK | X_OK)))
    {
        errno = EINVAL;
        return -1;
    }

    ek_vfs_stat_t vst;
    int ret = ek_vfs_stat(path, &vst);
    return posix_errno_ret(ret);
}

int isatty(int fd)
{
    ek_vfs_stat_t vst;
    int ret = ek_vfs_fstat(fd, &vst);
    if (ret < 0)
    {
        errno = -ret;
        return 0;
    }

    if ((fd >= 0) && (fd <= 2)) return 1;
    if ((vst.type == EK_VFS_DEV) && !vst.seekable) return 1;

    errno = ENOTTY;
    return 0;
}

int fsync(int fd)
{
    int fl = ek_vfs_get_flags(fd);
    if (fl < 0) return posix_errno_ret(fl);
    return 0;
}

int mkdir(const char *path, mode_t mode)
{
    __EK_UNUSED(mode);

    if (!path || (path[0] != '/'))
    {
        errno = EINVAL;
        return -1;
    }

    /* 按 POSIX 语义先校验父目录存在且为目录（不自动创建缺失的中间目录） */
    size_t len = strlen(path);
    while ((len > 1U) && (path[len - 1U] == '/'))
    {
        len--;
    }

    const char *last_slash = NULL;
    for (size_t i = len; i > 0U; i--)
    {
        if (path[i - 1U] == '/')
        {
            last_slash = &path[i - 1U];
            break;
        }
    }

    if (last_slash && (last_slash > path))
    {
        size_t plen = (size_t)(last_slash - path);
        char parent_buf[128];
        if (plen >= sizeof(parent_buf))
        {
            errno = ENAMETOOLONG;
            return -1;
        }
        memcpy(parent_buf, path, plen);
        parent_buf[plen] = '\0';

        ek_vfs_stat_t pst;
        int pret = ek_vfs_stat(parent_buf, &pst);
        if (pret < 0) return posix_errno_ret(pret);
        if (pst.type != EK_VFS_DIR)
        {
            errno = ENOTDIR;
            return -1;
        }
    }

    int ret = ek_vfs_register(path, EK_VFS_DIR, NULL, NULL);
    return posix_errno_ret(ret);
}

int rmdir(const char *path)
{
    if (!path || (path[0] != '/'))
    {
        errno = EINVAL;
        return -1;
    }

    ek_vfs_stat_t vst;
    int ret = ek_vfs_stat(path, &vst);
    if (ret < 0) return posix_errno_ret(ret);
    if (vst.type != EK_VFS_DIR)
    {
        errno = ENOTDIR;
        return -1;
    }

    ret = ek_vfs_unregister(path);
    return posix_errno_ret(ret);
}

static int _poll_scan(struct pollfd *fds, nfds_t nfds)
{
    int ready = 0;

    for (nfds_t i = 0U; i < nfds; i++)
    {
        fds[i].revents = 0;
        if (fds[i].fd < 0) continue;

        if (!fds[i].events)
        {
            ek_vfs_stat_t vst;
            if (ek_vfs_fstat(fds[i].fd, &vst) == -EBADF)
            {
                fds[i].revents = (short)POLLNVAL;
                ready++;
            }
            continue;
        }

        int rev = ek_vfs_poll(fds[i].fd, (uint32_t)(uint16_t)fds[i].events);
        if (rev == -EBADF)
        {
            fds[i].revents = (short)POLLNVAL;
            ready++;
        }
        else if (rev == -ENOTSUP)
        {
            short mask = (short)(fds[i].events & (short)(POLLIN | POLLOUT));
            if (mask)
            {
                fds[i].revents = mask;
                ready++;
            }
        }
        else if (rev < 0)
        {
            fds[i].revents = (short)POLLERR;
            ready++;
        }
        else if (rev > 0)
        {
            short mask = (short)(rev & ((int)(uint16_t)fds[i].events | (int)POLLERR | (int)POLLHUP | (int)POLLNVAL));
            if (mask)
            {
                fds[i].revents = mask;
                ready++;
            }
        }
    }

    return ready;
}

int poll(struct pollfd *fds, nfds_t nfds, int timeout)
{
    if (nfds && !fds)
    {
        errno = EFAULT;
        return -1;
    }

    int ready = _poll_scan(fds, nfds);
    if (ready || !timeout) return ready;

    uint64_t deadline = 0ULL;
    bool has_deadline = (timeout > 0);
    if (has_deadline)
    {
        int64_t wait_ticks = posix_ns_to_ticks_ceil((int64_t)timeout * EK_POSIX_NSEC_PER_MSEC);
        deadline = ek_os_kernel_time() + (uint64_t)wait_ticks;
    }

    int64_t step_ticks = EK_MAX(EK_OS_MSEC(1), 1LL);

    for (;;)
    {
        int64_t sleep_ticks = step_ticks;
        if (has_deadline)
        {
            uint64_t now = ek_os_kernel_time();
            if (now >= deadline) return 0;
            uint64_t rem = deadline - now;
            if (rem < (uint64_t)sleep_ticks) sleep_ticks = (int64_t)rem;
        }

        int sret = ek_os_thread_sleep(sleep_ticks);
        if (sret == -EINTR)
        {
            errno = EINTR;
            return -1;
        }
        if (sret < 0) return posix_errno_ret(sret);

        ready = _poll_scan(fds, nfds);
        if (ready) return ready;
    }
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1) */
