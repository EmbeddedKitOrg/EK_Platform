/**
 * @file serial.c
 * @brief 轻量串口字符流设备核心实现
 * @author N1netyNine99
 */

#include "ek/dev/serial.h"

#if (EKCFG_DEV == 1) && (EKCFG_STREAMBUF == 1)

#    if EKCFG_ARCH == 1
#        include "ek/core/arch.h"
#    endif
#    if EKCFG_OS == 1
#        include "ek/os/kernel.h"
#    endif

static const ek_dev_ops_t s_serial_dev_ops;

static bool _serial_cfg_valid(const ek_serial_cfg_t *cfg)
{
    if (!cfg || cfg->baudrate == 0U) return false;
    if (cfg->stop_bits > EK_SERIAL_STOP_2) return false;
    if (cfg->parity > EK_SERIAL_PARITY_EVEN) return false;
    if (cfg->flow > EK_SERIAL_FLOW_RTS_CTS) return false;
    return true;
}

#    if EKCFG_OS == 1
static int _serial_lock(ek_os_mutex_t *lock)
{
    if (!lock) return 0;
    if (ek_arch_in_isr()) return -EPERM;
    if (!ek_os_kernel_is_running()) return 0;

    int err = ek_os_mutex_lock(lock, EK_OS_FOREVER);
    return (err == -EPERM) ? 0 : err;
}

static void _serial_unlock(ek_os_mutex_t *lock)
{
    if (!lock || ek_arch_in_isr() || !ek_os_kernel_is_running()) return;
    ek_os_mutex_unlock(lock);
}

static int _serial_wait_sem(ek_os_sem_t *sem)
{
    if (!sem) return 0;
    if (ek_arch_in_isr()) return -EPERM;
    if (!ek_os_kernel_is_running()) return 0;

    int err = ek_os_sem_take(sem, EK_OS_FOREVER);
    return (err == -EPERM) ? 0 : err;
}

static void _serial_signal_sem_isr(ek_os_sem_t *sem)
{
    if (sem && ek_os_kernel_is_running() && ek_os_sem_count(sem) == 0)
    {
        ek_os_sem_give(sem);
    }
}

static void _serial_sync_cleanup(ek_serial_t *serial)
{
    if (serial->rx_sem)
    {
        ek_os_sem_destroy(serial->rx_sem);
        serial->rx_sem = NULL;
    }
    if (serial->tx_sem)
    {
        ek_os_sem_destroy(serial->tx_sem);
        serial->tx_sem = NULL;
    }
    if (serial->rx_lock)
    {
        ek_os_mutex_destroy(serial->rx_lock);
        serial->rx_lock = NULL;
    }
    if (serial->tx_lock)
    {
        ek_os_mutex_destroy(serial->tx_lock);
        serial->tx_lock = NULL;
    }
}

static int _serial_sync_setup(ek_serial_t *serial)
{
    int err = 0;

    if (serial->rx_sb)
    {
        ek_os_sem_t *rx_sem = ek_os_sem_create_static(0U, serial->rx_sem_buf, sizeof(serial->rx_sem_buf));
        if (ek_is_err(rx_sem))
        {
            err = ek_ptr_err(rx_sem);
            goto err_cleanup;
        }
        serial->rx_sem = rx_sem;

        ek_os_mutex_t *rx_lock = ek_os_mutex_create_static(serial->rx_lock_buf, sizeof(serial->rx_lock_buf));
        if (ek_is_err(rx_lock))
        {
            err = ek_ptr_err(rx_lock);
            goto err_cleanup;
        }
        serial->rx_lock = rx_lock;
    }

    if (serial->tx_sb)
    {
        ek_os_sem_t *tx_sem = ek_os_sem_create_static(0U, serial->tx_sem_buf, sizeof(serial->tx_sem_buf));
        if (ek_is_err(tx_sem))
        {
            err = ek_ptr_err(tx_sem);
            goto err_cleanup;
        }
        serial->tx_sem = tx_sem;
    }

    if (serial->tx_sb || serial->ops->putc)
    {
        ek_os_mutex_t *tx_lock = ek_os_mutex_create_static(serial->tx_lock_buf, sizeof(serial->tx_lock_buf));
        if (ek_is_err(tx_lock))
        {
            err = ek_ptr_err(tx_lock);
            goto err_cleanup;
        }
        serial->tx_lock = tx_lock;
    }

    return 0;

err_cleanup:
    _serial_sync_cleanup(serial);
    return err;
}
#    endif /* EKCFG_OS == 1 */

static int _serial_open(ek_dev_t *dev, int flags)
{
    __EK_UNUSED(flags);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    if (serial->open_count == UINT16_MAX) return -EOVERFLOW;

    if (serial->open_count == 0U && serial->ops->startup)
    {
        int err = serial->ops->startup(serial);
        if (err < 0) return err;
    }

    serial->open_count++;
    return 0;
}

static int _serial_close(ek_dev_t *dev)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    if (serial->open_count == 0U) return 0;

    serial->open_count--;
    if (serial->open_count == 0U && serial->ops->shutdown)
    {
        serial->ops->shutdown(serial);
    }

    return 0;
}

static ssize_t _serial_read(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    if (!serial->rx_sb) return -ENOTSUP;

    bool nonblock = (flags & O_NONBLOCK) != 0;

#    if EKCFG_OS == 1
    int lock_err = _serial_lock(serial->rx_lock);
    if (lock_err < 0) return lock_err;
#    endif

    uint8_t *dst = (uint8_t *)buf;
    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        size_t got = ek_streambuf_read(serial->rx_sb, dst + n, count - n);
        if (got > 0U)
        {
            n += got;
            break;
        }

        if (nonblock) break;

#    if EKCFG_OS == 1
        int wait_err = _serial_wait_sem(serial->rx_sem);
        if (wait_err < 0)
        {
            ret = wait_err;
            break;
        }
#    endif
    }

#    if EKCFG_OS == 1
    _serial_unlock(serial->rx_lock);
#    endif

    if (n > 0U) return (ssize_t)n;
    if (ret < 0) return ret;
    if (count > 0U && nonblock) return -EAGAIN;
    return 0;
}

static ssize_t _serial_write_sb(ek_serial_t *serial, const uint8_t *src, size_t count, bool nonblock)
{
    if (!serial->ops->start_tx) return -ENOTSUP;

    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        size_t put = ek_streambuf_write(serial->tx_sb, src + n, count - n);
        if (put > 0U)
        {
            n += put;
            continue;
        }

        serial->ops->start_tx(serial);
        if (nonblock) break;

#    if EKCFG_OS == 1
        int wait_err = _serial_wait_sem(serial->tx_sem);
        if (wait_err < 0)
        {
            ret = wait_err;
            break;
        }
#    endif
    }

    if (n > 0U)
    {
        serial->ops->start_tx(serial);
        return (ssize_t)n;
    }
    if (ret < 0) return ret;
    if (count > 0U && nonblock) return -EAGAIN;
    return 0;
}

static ssize_t _serial_write_poll(ek_serial_t *serial, const uint8_t *src, size_t count, bool nonblock)
{
    if (!serial->ops->putc) return -ENOTSUP;

    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        int err = serial->ops->putc(serial, src[n], nonblock);
        if (err < 0)
        {
            ret = err;
            break;
        }
        n++;
    }

    return (n > 0U) ? (ssize_t)n : ret;
}

static ssize_t _serial_write(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    const uint8_t *src = (const uint8_t *)buf;
    bool nonblock = (flags & O_NONBLOCK) != 0;

#    if EKCFG_ARCH == 1
    // 中断/异常上下文（如 HardFault coredump）绕过互斥锁与 DMA 缓冲，直接走硬件轮询输出
    if (ek_arch_in_isr())
    {
        if (serial->ops->putc) return _serial_write_poll(serial, src, count, false);
        return -EPERM;
    }
#    endif

#    if EKCFG_OS == 1
    int lock_err = _serial_lock(serial->tx_lock);
    if (lock_err < 0) return lock_err;
#    endif

    ssize_t res = serial->tx_sb ? _serial_write_sb(serial, src, count, nonblock)
                                : _serial_write_poll(serial, src, count, nonblock);

#    if EKCFG_OS == 1
    _serial_unlock(serial->tx_lock);
#    endif

    return res;
}

static int _serial_poll(ek_dev_t *dev, uint32_t events)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    uint32_t revents = 0U;

    if ((events & POLLIN) && serial->rx_sb && !ek_streambuf_is_empty(serial->rx_sb))
    {
        revents |= POLLIN;
    }

    if (events & POLLOUT)
    {
        if (serial->tx_sb)
        {
            if (!ek_streambuf_is_full(serial->tx_sb)) revents |= POLLOUT;
        }
        else if (serial->ops->putc)
        {
            if (!serial->ops->tx_empty || serial->ops->tx_empty(serial)) revents |= POLLOUT;
        }
    }

    return (int)revents;
}

static int _serial_flush_rx(ek_serial_t *serial)
{
    if (!serial->rx_sb) return -ENOTSUP;

#    if EKCFG_OS == 1
    int lock_err = _serial_lock(serial->rx_lock);
    if (lock_err < 0) return lock_err;
#    endif

    ek_streambuf_skip(serial->rx_sb, ek_streambuf_used(serial->rx_sb));

#    if EKCFG_OS == 1
    _serial_unlock(serial->rx_lock);
#    endif

    return 0;
}

static int _serial_drain_tx(ek_serial_t *serial)
{
    int ret = 0;

    if (serial->tx_sb)
    {
        if (!serial->ops->start_tx) return -ENOTSUP;

#    if EKCFG_OS == 1
        int lock_err = _serial_lock(serial->tx_lock);
        if (lock_err < 0) return lock_err;
#    endif

        while (!ek_streambuf_is_empty(serial->tx_sb))
        {
            serial->ops->start_tx(serial);
#    if EKCFG_OS == 1
            int wait_err = _serial_wait_sem(serial->tx_sem);
            if (wait_err < 0)
            {
                ret = wait_err;
                break;
            }
#    endif
        }

#    if EKCFG_OS == 1
        _serial_unlock(serial->tx_lock);
#    endif
        if (ret < 0) return ret;
    }

    if (serial->ops->tx_empty)
    {
        while (!serial->ops->tx_empty(serial));
    }

    return 0;
}

static int _serial_ioctl(ek_dev_t *dev, uint32_t request, void *arg)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);

    switch (request)
    {
        case EK_SERIAL_IOCTL_GET_CFG:
            if (!arg) return -EINVAL;
            *(ek_serial_cfg_t *)arg = serial->cfg;
            return 0;

        case EK_SERIAL_IOCTL_SET_CFG:
            {
                if (!arg) return -EINVAL;
                ek_serial_cfg_t next = *(const ek_serial_cfg_t *)arg;
                if (next.data_bits == 0U) next.data_bits = 8U;
                if (!_serial_cfg_valid(&next)) return -EINVAL;
                if (!serial->ops->configure) return -ENOTSUP;

                int err = serial->ops->configure(serial, &next);
                if (err < 0) return err;

                serial->cfg = next;
                return 0;
            }

        case EK_SERIAL_IOCTL_FLUSH_RX:
            return _serial_flush_rx(serial);

        case EK_SERIAL_IOCTL_DRAIN_TX:
            return _serial_drain_tx(serial);

        default:
            if (serial->ops->ioctl) return serial->ops->ioctl(serial, request, arg);
            return -ENOTTY;
    }
}

static int _serial_destroy(ek_dev_t *dev)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);

#    if EKCFG_OS == 1
    _serial_sync_cleanup(serial);
#    endif

    serial->open_count = 0U;
    return 0;
}

static const ek_dev_ops_t s_serial_dev_ops = {
    .open = _serial_open,
    .read = _serial_read,
    .write = _serial_write,
    .lseek = NULL, // 串口为流式字符设备，由 dev 层统一返回 -ESPIPE
    .ioctl = _serial_ioctl,
    .poll = _serial_poll,
    .close = _serial_close,
    .destroy = _serial_destroy,
};

size_t ek_serial_rx_push_isr(ek_serial_t *serial, const uint8_t *data, size_t len)
{
    if (!serial || !data || len == 0U || !serial->rx_sb) return 0U;

    size_t pushed = ek_streambuf_write(serial->rx_sb, data, len);

#    if EKCFG_OS == 1
    if (pushed > 0U) _serial_signal_sem_isr(serial->rx_sem);
#    endif

    return pushed;
}

int ek_serial_tx_pop_isr(ek_serial_t *serial, uint8_t *ch)
{
    if (!serial || !ch || !serial->tx_sb) return -EINVAL;

    if (ek_streambuf_read(serial->tx_sb, ch, 1U) == 0U) return -ENODATA;

#    if EKCFG_OS == 1
    _serial_signal_sem_isr(serial->tx_sem);
#    endif

    return 0;
}

size_t ek_serial_tx_dma_get_isr(ek_serial_t *serial, const uint8_t **ptr)
{
    if (ptr) *ptr = NULL;
    if (!serial || !ptr || !serial->tx_sb) return 0U;
    return ek_streambuf_read_linear(serial->tx_sb, ptr);
}

void ek_serial_tx_dma_done_isr(ek_serial_t *serial, size_t len)
{
    if (!serial || !serial->tx_sb || len == 0U) return;

    size_t skipped = ek_streambuf_skip(serial->tx_sb, len);
#    if EKCFG_OS == 1
    if (skipped > 0U) _serial_signal_sem_isr(serial->tx_sem);
#    else
    __EK_UNUSED(skipped);
#    endif
}

int ek_serial_register(ek_serial_t *serial, const char *name, const ek_serial_ops_t *ops, void *priv, uint16_t flags)
{
    if (!serial || !ops || !name) return -EINVAL;
    if (serial->dev.flags & EK_DEV_FLAG_REGISTERED) return -EINVAL;
    if (serial->tx_sb && !ops->start_tx) return -EINVAL;

    if (serial->cfg.baudrate == 0U)
    {
        serial->cfg = (ek_serial_cfg_t)EK_SERIAL_CFG_DEFAULT;
    }
    else
    {
        if (serial->cfg.data_bits == 0U) serial->cfg.data_bits = 8U;
        if (!_serial_cfg_valid(&serial->cfg)) return -EINVAL;
    }

    serial->ops = ops;
    serial->open_count = 0U;

#    if EKCFG_OS == 1
    int sync_err = _serial_sync_setup(serial);
    if (sync_err < 0) return sync_err;
#    endif

    int err = ek_dev_register(&serial->dev, name, &s_serial_dev_ops, priv, flags);
    if (err < 0)
    {
#    if EKCFG_OS == 1
        _serial_sync_cleanup(serial);
#    endif
        serial->ops = NULL;
        return err;
    }

    return 0;
}

int ek_serial_unregister(ek_serial_t *serial)
{
    if (!serial) return -EINVAL;
    return ek_dev_unregister(&serial->dev);
}

ek_serial_t *ek_serial_find(const char *name)
{
    ek_dev_t *dev = ek_dev_find(name);
    if (!dev || dev->ops != &s_serial_dev_ops) return NULL;
    return EK_CONTAINER_OF(dev, ek_serial_t, dev);
}

#endif /* (EKCFG_DEV == 1) && (EKCFG_STREAMBUF == 1) */
