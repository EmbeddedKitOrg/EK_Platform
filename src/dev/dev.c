/**
 * @file dev.c
 * @brief 通用设备注册表、操作分发与可选 VFS 桥接实现
 * @author N1netyNine99
 */

#include "ek/dev/dev.h"
#include "ek/core/io.h"

#if EKCFG_VFS == 1
#    include "ek/vfs/vfs_core.h"

#    define DEV_VFS_PREFIX   "/dev/"
#    define DEV_VFS_PATH_MAX (sizeof(DEV_VFS_PREFIX) + EKCFG_VFS_NAME_LEN)

static int _dev_format_vfs_path(char *buf, size_t size, const char *name)
{
    if (strlen(name) >= EKCFG_VFS_NAME_LEN) return -ENAMETOOLONG;

    int len = ek_snprintf(buf, size, DEV_VFS_PREFIX "%s", name);
    if (len < 0 || (size_t)len >= size) return -ENAMETOOLONG;

    return 0;
}

static int _dev_vfs_open(void *node_priv, int flags, void **file_priv)
{
    ek_dev_t *dev = (ek_dev_t *)node_priv;
    int err = ek_dev_open(dev, flags);
    if (err < 0) return err;

    *file_priv = dev;
    return 0;
}

static ssize_t _dev_vfs_read(void *file_priv, void *buf, size_t count, ek_off_t *offset)
{
    return ek_dev_read((ek_dev_t *)file_priv, buf, count, offset);
}

static ssize_t _dev_vfs_write(void *file_priv, const void *buf, size_t count, ek_off_t *offset)
{
    return ek_dev_write((ek_dev_t *)file_priv, buf, count, offset);
}

static ek_off_t _dev_vfs_lseek(void *file_priv, ek_off_t offset, int whence, ek_off_t *current)
{
    return ek_dev_lseek((ek_dev_t *)file_priv, offset, whence, current);
}

static int _dev_vfs_ioctl(void *file_priv, uint32_t request, void *arg)
{
    return ek_dev_ioctl((ek_dev_t *)file_priv, request, arg);
}

static int _dev_vfs_poll(void *file_priv, uint32_t events)
{
    return ek_dev_poll((ek_dev_t *)file_priv, events);
}

static int _dev_vfs_close(void *file_priv)
{
    return ek_dev_close((ek_dev_t *)file_priv);
}

static const ek_vfs_ops_t s_dev_vfs_ops = {
    .open = _dev_vfs_open,
    .read = _dev_vfs_read,
    .write = _dev_vfs_write,
    .lseek = _dev_vfs_lseek,
    .ioctl = _dev_vfs_ioctl,
    .poll = _dev_vfs_poll,
    .close = _dev_vfs_close,
    .destroy = NULL, // 由 ek_dev_unregister() 统一调用一次 ops->destroy，避免重复销毁
};
#endif

static ek_list_node_t s_dev_list = EK_LIST_HEAD_INIT(s_dev_list);

static bool _dev_name_valid(const char *name)
{
    if (!name || name[0] == '\0') return false;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return false;
    if (strchr(name, '/') != NULL) return false;
    return true;
}

static inline bool _dev_is_ready(const ek_dev_t *dev)
{
    return dev && (dev->flags & EK_DEV_FLAG_REGISTERED) && dev->ops;
}

int ek_dev_register(ek_dev_t *dev, const char *name, const ek_dev_ops_t *ops, void *priv, uint16_t flags)
{
    if (!dev || !ops || !_dev_name_valid(name)) return -EINVAL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_dev_list)
    {
        ek_dev_t *tmp = EK_CONTAINER_OF(n, ek_dev_t, node);
        if (tmp == dev) return -EINVAL;
        if (!strcmp(tmp->name, name)) return -EEXIST;
    }

    uint16_t dev_flags = (uint16_t)((flags & EK_DEV_FLAG_NO_VFS) | EK_DEV_FLAG_REGISTERED);

    ek_list_init(&dev->node);
    dev->name = name;
    dev->ops = ops;
    dev->priv = priv;
    dev->flags = dev_flags;
#if EKCFG_VFS != 1
    dev->ref_count = 0U;
#endif

#if EKCFG_VFS == 1
    if (!(dev_flags & EK_DEV_FLAG_NO_VFS))
    {
        char path[DEV_VFS_PATH_MAX];
        int err = _dev_format_vfs_path(path, sizeof(path), name);
        if (err < 0)
        {
            memset(dev, 0, sizeof(*dev));
            return err;
        }

        err = ek_vfs_register(path, EK_VFS_DEV, &s_dev_vfs_ops, dev);
        if (err < 0)
        {
            memset(dev, 0, sizeof(*dev));
            return err;
        }

        dev->flags |= EK_DEV_FLAG_VFS_MOUNTED;
    }
#endif

    ek_list_insert_tail(&s_dev_list, &dev->node);
    return 0;
}

int ek_dev_unregister(ek_dev_t *dev)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
#if EKCFG_VFS != 1
    if (dev->ref_count > 0U) return -EBUSY;
#endif

    ek_list_node_t *n = NULL;
    bool found = false;
    ek_list_foreach(n, &s_dev_list)
    {
        if (EK_CONTAINER_OF(n, ek_dev_t, node) == dev)
        {
            found = true;
            break;
        }
    }

    if (!found) return -EINVAL;

#if EKCFG_VFS == 1
    // 先卸载 VFS 节点，确保仍被打开时在 destroy 之前由 VFS 拦住并返回 -EBUSY
    if (dev->flags & EK_DEV_FLAG_VFS_MOUNTED)
    {
        char path[DEV_VFS_PATH_MAX];
        int err = _dev_format_vfs_path(path, sizeof(path), dev->name);
        if (err < 0) return err;

        err = ek_vfs_unregister(path);
        if (err < 0) return err;

        dev->flags &= (uint16_t)(~EK_DEV_FLAG_VFS_MOUNTED);
    }
#endif

    if (dev->ops->destroy)
    {
        int err = dev->ops->destroy(dev);
        if (err < 0) return err;
    }

    ek_list_remove(&dev->node);
    memset(dev, 0, sizeof(*dev));

    return 0;
}

ek_dev_t *ek_dev_find(const char *name)
{
    if (!_dev_name_valid(name)) return NULL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_dev_list)
    {
        ek_dev_t *dev = EK_CONTAINER_OF(n, ek_dev_t, node);
        if (!strcmp(dev->name, name)) return dev;
    }

    return NULL;
}

int ek_dev_foreach(int (*cb)(ek_dev_t *dev, void *user), void *user)
{
    if (!cb) return -EINVAL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_dev_list)
    {
        ek_dev_t *dev = EK_CONTAINER_OF(n, ek_dev_t, node);
        int ret = cb(dev, user);
        if (ret != 0) return ret;
    }

    return 0;
}

int ek_dev_open(ek_dev_t *dev, int flags)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
#if EKCFG_VFS != 1
    if (dev->ref_count == UINT16_MAX) return -EOVERFLOW;
#endif

    if (dev->ops->open)
    {
        int err = dev->ops->open(dev, flags);
        if (err < 0) return err;
    }

#if EKCFG_VFS != 1
    dev->ref_count++;
#endif
    return 0;
}

ssize_t ek_dev_read(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
    if (!dev->ops->read) return -ENOTSUP;
    if (count == 0U) return 0;
    if (!buf) return -EINVAL;

    return dev->ops->read(dev, buf, count, offset);
}

ssize_t ek_dev_write(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
    if (!dev->ops->write) return -ENOTSUP;
    if (count == 0U) return 0;
    if (!buf) return -EINVAL;

    return dev->ops->write(dev, buf, count, offset);
}

ek_off_t ek_dev_lseek(ek_dev_t *dev, ek_off_t offset, int whence, ek_off_t *current)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
    if (!dev->ops->lseek) return -ESPIPE;

    return dev->ops->lseek(dev, offset, whence, current);
}

int ek_dev_ioctl(ek_dev_t *dev, uint32_t request, void *arg)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
    if (!dev->ops->ioctl) return -ENOTTY;

    return dev->ops->ioctl(dev, request, arg);
}

int ek_dev_poll(ek_dev_t *dev, uint32_t events)
{
    if (!_dev_is_ready(dev)) return -EINVAL;
    if (events == 0U) return -EINVAL;
    if (!dev->ops->poll) return -ENOTSUP;

    return dev->ops->poll(dev, events);
}

int ek_dev_close(ek_dev_t *dev)
{
    if (!_dev_is_ready(dev)) return -EINVAL;

    int err = 0;
    if (dev->ops->close) err = dev->ops->close(dev);
#if EKCFG_VFS != 1
    if (dev->ref_count > 0U) dev->ref_count--;
#endif

    return err;
}
