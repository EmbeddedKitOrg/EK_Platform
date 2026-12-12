/**
 * @file serial.c
 * @brief 通用串口字符流设备核心实现（参考 Linux serial_core）
 * @author N1netyNine99
 */

#include "ek/dev/serial.h"

#if EKCFG_DEV == 1

#    if (EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1) && (EKCFG_RTOS == 1)
#        include "ek/core/arch.h"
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

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
static size_t _serial_spsc_hdr_size(void)
{
    return EK_RINGBUF_SPSC_STATIC_BUF_SIZE(sizeof(uint8_t), 0U);
}

static int _serial_spsc_validate_buf(const void *buf, size_t size)
{
    if (!buf) return 0;

    size_t hdr = _serial_spsc_hdr_size();
    if (size <= hdr + 1U) return -EINVAL;
    if (((uintptr_t)buf % alignof(ek_ringbuf_spsc_t)) != 0U) return -EINVAL;
    if ((size - hdr) > (size_t)UINT32_MAX) return -EINVAL;
    return 0;
}

#        if EKCFG_RTOS == 1
static int _serial_lock(ek_os_mutex_t *lock)
{
    if (!lock) return 0;
    if (ek_arch_in_isr()) return -EPERM;
    if (!ek_os_kernel_is_running()) return 0;

    int err = ek_os_mutex_lock(lock, EK_OS_FOREVER);
    if (err == -EPERM) return 0;
    return err;
}

static void _serial_unlock(ek_os_mutex_t *lock)
{
    if (!lock || ek_arch_in_isr() || !ek_os_kernel_is_running()) return;
    ek_os_mutex_unlock(lock);
}

static int _serial_wait_sem(ek_os_sem_t *sem, int64_t timeout)
{
    if (!sem) return 0;
    if (ek_arch_in_isr()) return -EPERM;
    if (!ek_os_kernel_is_running()) return 0;

    int err = ek_os_sem_take(sem, timeout);
    if (err == -EPERM) return 0;
    return err;
}

static void _serial_signal_sem_isr(ek_os_sem_t *sem)
{
    if (sem && ek_os_kernel_is_running() && ek_os_sem_count(sem) == 0)
    {
        ek_os_sem_give(sem);
    }
}
#        endif /* EKCFG_RTOS == 1 */

static void _serial_spsc_cleanup(ek_serial_t *serial)
{
#        if EKCFG_RTOS == 1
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
#        endif

    if (serial->rx_rb_owned)
    {
        ek_ringbuf_destroy_spsc(serial->rx_rb);
        serial->rx_rb = NULL;
        serial->rx_rb_owned = false;
    }
    if (serial->tx_rb_owned)
    {
        ek_ringbuf_destroy_spsc(serial->tx_rb);
        serial->tx_rb = NULL;
        serial->tx_rb_owned = false;
    }
}

static int _serial_spsc_setup(ek_serial_t *serial)
{
    serial->rx_rb_owned = false;
    serial->tx_rb_owned = false;

    if (!serial->rx_rb && serial->rx_buf)
    {
        uint32_t amount = (uint32_t)(serial->rx_buf_size - _serial_spsc_hdr_size());
        serial->rx_rb = ek_ringbuf_create_spsc_static(serial->rx_buf, serial->rx_buf_size, sizeof(uint8_t), amount);
        if (!serial->rx_rb) return -EINVAL;
        serial->rx_rb_owned = true;
    }

    if (!serial->tx_rb && serial->tx_buf)
    {
        uint32_t amount = (uint32_t)(serial->tx_buf_size - _serial_spsc_hdr_size());
        serial->tx_rb = ek_ringbuf_create_spsc_static(serial->tx_buf, serial->tx_buf_size, sizeof(uint8_t), amount);
        if (!serial->tx_rb)
        {
            _serial_spsc_cleanup(serial);
            return -EINVAL;
        }
        serial->tx_rb_owned = true;
    }

#        if EKCFG_RTOS == 1
    serial->rx_timeout = EK_OS_FOREVER;
    serial->tx_timeout = EK_OS_FOREVER;

    if (serial->rx_rb)
    {
        serial->rx_sem = ek_os_sem_create_static(0U, serial->rx_sem_buf, sizeof(serial->rx_sem_buf));
        serial->rx_lock = ek_os_mutex_create_static(serial->rx_lock_buf, sizeof(serial->rx_lock_buf));
        if (!serial->rx_sem || !serial->rx_lock)
        {
            _serial_spsc_cleanup(serial);
            return -ENOMEM;
        }
    }

    if (serial->tx_rb)
    {
        serial->tx_sem = ek_os_sem_create_static(0U, serial->tx_sem_buf, sizeof(serial->tx_sem_buf));
        if (!serial->tx_sem)
        {
            _serial_spsc_cleanup(serial);
            return -ENOMEM;
        }
    }

    if (serial->tx_rb || serial->ops->putc)
    {
        serial->tx_lock = ek_os_mutex_create_static(serial->tx_lock_buf, sizeof(serial->tx_lock_buf));
        if (!serial->tx_lock)
        {
            _serial_spsc_cleanup(serial);
            return -ENOMEM;
        }
    }
#        endif

    return 0;
}
#    endif /* EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1 */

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
    if (serial->open_count == 0U)
    {
        if (serial->ops->stop_tx) serial->ops->stop_tx(serial);
        if (serial->ops->stop_rx) serial->ops->stop_rx(serial);
        if (serial->ops->shutdown) serial->ops->shutdown(serial);
    }

    return 0;
}

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1

static ssize_t _serial_read(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    if (!serial->rx_rb) return -ENOTSUP;

    bool nonblock = (flags & O_NONBLOCK) != 0;

#        if EKCFG_RTOS == 1
    int lock_err = _serial_lock(serial->rx_lock);
    if (lock_err < 0) return lock_err;
#        endif

    uint8_t *dst = (uint8_t *)buf;
    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        if (ek_ringbuf_read_spsc(serial->rx_rb, &dst[n]) == 0)
        {
            n++;
            continue;
        }

        if (n > 0U || nonblock) break;

#        if EKCFG_RTOS == 1
        int wait_err = _serial_wait_sem(serial->rx_sem, serial->rx_timeout);
        if (wait_err < 0)
        {
            ret = wait_err;
            break;
        }
#        endif
    }

#        if EKCFG_RTOS == 1
    _serial_unlock(serial->rx_lock);
#        endif

    if (n > 0U) return (ssize_t)n;
    if (ret < 0) return ret;
    if (count > 0U && nonblock) return -EAGAIN;
    return 0;
}

static ssize_t _serial_write_rb(ek_serial_t *serial, const uint8_t *src, size_t count, bool nonblock)
{
    if (!serial->ops->start_tx) return -ENOTSUP;

    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        if (ek_ringbuf_write_spsc(serial->tx_rb, &src[n]) == 0)
        {
            n++;
            continue;
        }

        serial->ops->start_tx(serial);
        if (nonblock) break;

#        if EKCFG_RTOS == 1
        int wait_err = _serial_wait_sem(serial->tx_sem, serial->tx_timeout);
        if (wait_err < 0)
        {
            ret = wait_err;
            break;
        }
#        endif
    }

    if (n > 0U) serial->ops->start_tx(serial);

    if (n > 0U) return (ssize_t)n;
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

        serial->stats.tx_bytes++;
        n++;
    }

    if (n > 0U) return (ssize_t)n;
    return ret;
}

static ssize_t _serial_write(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    const uint8_t *src = (const uint8_t *)buf;
    bool nonblock = (flags & O_NONBLOCK) != 0;

#        if EKCFG_RTOS == 1
    int lock_err = _serial_lock(serial->tx_lock);
    if (lock_err < 0) return lock_err;
#        endif

    ssize_t res = serial->tx_rb ? _serial_write_rb(serial, src, count, nonblock)
                                : _serial_write_poll(serial, src, count, nonblock);

#        if EKCFG_RTOS == 1
    _serial_unlock(serial->tx_lock);
#        endif

    return res;
}

static int _serial_poll(ek_dev_t *dev, uint32_t events)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    uint32_t revents = 0U;

    if ((events & POLLIN) && serial->rx_rb && !ek_ringbuf_empty_spsc(serial->rx_rb))
    {
        revents |= POLLIN;
    }

    if (events & POLLOUT)
    {
        if (serial->tx_rb)
        {
            if (!ek_ringbuf_full_spsc(serial->tx_rb)) revents |= POLLOUT;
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
    if (!serial->rx_rb) return -ENOTSUP;

#        if EKCFG_RTOS == 1
    int lock_err = _serial_lock(serial->rx_lock);
    if (lock_err < 0) return lock_err;
#        endif

    while (ek_ringbuf_read_spsc(serial->rx_rb, NULL) == 0);

#        if EKCFG_RTOS == 1
    _serial_unlock(serial->rx_lock);
#        endif

    return 0;
}

static int _serial_drain_tx(ek_serial_t *serial)
{
    int ret = 0;

    if (serial->tx_rb)
    {
        if (!serial->ops->start_tx) return -ENOTSUP;

#        if EKCFG_RTOS == 1
        int lock_err = _serial_lock(serial->tx_lock);
        if (lock_err < 0) return lock_err;
#        endif

        while (!ek_ringbuf_empty_spsc(serial->tx_rb))
        {
            serial->ops->start_tx(serial);
#        if EKCFG_RTOS == 1
            int wait_err = _serial_wait_sem(serial->tx_sem, serial->tx_timeout);
            if (wait_err < 0)
            {
                ret = wait_err;
                break;
            }
#        endif
        }

#        if EKCFG_RTOS == 1
        _serial_unlock(serial->tx_lock);
#        endif
        if (ret < 0) return ret;
    }

    if (serial->ops->tx_empty)
    {
        while (!serial->ops->tx_empty(serial));
    }

    return 0;
}

size_t ek_serial_rx_push_isr(ek_serial_t *serial, const uint8_t *data, size_t len)
{
    if (!serial || !data || len == 0U || !serial->rx_rb) return 0U;

    size_t pushed = 0U;
    for (size_t i = 0U; i < len; i++)
    {
        if (ek_ringbuf_write_spsc(serial->rx_rb, &data[i]) == 0)
        {
            pushed++;
            serial->stats.rx_bytes++;
        }
        else
        {
            serial->stats.rx_overrun++;
        }
    }

#        if EKCFG_RTOS == 1
    if (pushed > 0U) _serial_signal_sem_isr(serial->rx_sem);
#        endif

    return pushed;
}

int ek_serial_tx_pop_isr(ek_serial_t *serial, uint8_t *ch)
{
    if (!serial || !ch || !serial->tx_rb) return -EINVAL;

    int err = ek_ringbuf_read_spsc(serial->tx_rb, ch);
    if (err < 0) return err;

    serial->stats.tx_bytes++;
#        if EKCFG_RTOS == 1
    _serial_signal_sem_isr(serial->tx_sem);
#        endif

    return 0;
}

#    else /* EKCFG_DEV_SERIAL_SPSC_RINGBUF == 0 */

static ssize_t _serial_read(ek_dev_t *dev, void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    bool nonblock = (flags & O_NONBLOCK) != 0;

    if (serial->ops->read)
    {
        ssize_t n = serial->ops->read(serial, buf, count, nonblock);
        if (n > 0) serial->stats.rx_bytes += (uint32_t)n;
        return n;
    }

    if (!serial->ops->getc) return -ENOTSUP;

    uint8_t *dst = (uint8_t *)buf;
    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        int ch = serial->ops->getc(serial);
        if (ch >= 0)
        {
            dst[n++] = (uint8_t)ch;
            serial->stats.rx_bytes++;
            continue;
        }

        if (ch == -EAGAIN)
        {
            if (n > 0U || nonblock) break;
            continue;
        }

        ret = ch;
        break;
    }

    if (n > 0U) return (ssize_t)n;
    if (ret < 0) return ret;
    if (count > 0U && nonblock) return -EAGAIN;
    return 0;
}

static ssize_t _serial_write(ek_dev_t *dev, const void *buf, size_t count, ek_off_t *offset, int flags)
{
    __EK_UNUSED(offset);
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    bool nonblock = (flags & O_NONBLOCK) != 0;

    if (serial->ops->write)
    {
        ssize_t n = serial->ops->write(serial, buf, count, nonblock);
        if (n > 0) serial->stats.tx_bytes += (uint32_t)n;
        return n;
    }

    if (!serial->ops->putc) return -ENOTSUP;

    const uint8_t *src = (const uint8_t *)buf;
    size_t n = 0U;
    int ret = 0;

    while (n < count)
    {
        int err = serial->ops->putc(serial, src[n], nonblock);
        if (err < 0)
        {
            if (err == -EAGAIN && !nonblock) continue;
            ret = err;
            break;
        }

        serial->stats.tx_bytes++;
        n++;
    }

    if (n > 0U) return (ssize_t)n;
    return ret;
}

static int _serial_poll(ek_dev_t *dev, uint32_t events)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);
    if (!serial->ops->poll) return -ENOTSUP;
    return serial->ops->poll(serial, events);
}

static int _serial_flush_rx(ek_serial_t *serial)
{
    if (!serial->ops->flush_rx) return -ENOTSUP;
    return serial->ops->flush_rx(serial);
}

static int _serial_drain_tx(ek_serial_t *serial)
{
    if (!serial->ops->tx_empty) return -ENOTSUP;
    while (!serial->ops->tx_empty(serial));
    return 0;
}

#    endif /* EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1 */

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

        case EK_SERIAL_IOCTL_GET_STATS:
            if (!arg) return -EINVAL;
            *(ek_serial_stats_t *)arg = serial->stats;
            return 0;

        case EK_SERIAL_IOCTL_SET_RX_TO:
#    if (EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1) && (EKCFG_RTOS == 1)
            if (!arg) return -EINVAL;
            serial->rx_timeout = *(const int64_t *)arg;
            return 0;
#    else
            return -ENOTSUP;
#    endif

        case EK_SERIAL_IOCTL_SET_TX_TO:
#    if (EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1) && (EKCFG_RTOS == 1)
            if (!arg) return -EINVAL;
            serial->tx_timeout = *(const int64_t *)arg;
            return 0;
#    else
            return -ENOTSUP;
#    endif

        default:
            if (serial->ops->ioctl) return serial->ops->ioctl(serial, request, arg);
            return -ENOTTY;
    }
}

static int _serial_destroy(ek_dev_t *dev)
{
    ek_serial_t *serial = EK_CONTAINER_OF(dev, ek_serial_t, dev);

    if (serial->ops->destroy)
    {
        int err = serial->ops->destroy(serial);
        if (err < 0) return err;
    }

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
    _serial_spsc_cleanup(serial);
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

int ek_serial_register(ek_serial_t *serial)
{
    if (!serial || !serial->ops || !serial->name) return -EINVAL;
    if (serial->dev.flags & EK_DEV_FLAG_REGISTERED) return -EINVAL;

    if (serial->cfg.baudrate == 0U)
    {
        serial->cfg = (ek_serial_cfg_t)EK_SERIAL_CFG_DEFAULT;
    }
    else
    {
        if (serial->cfg.data_bits == 0U) serial->cfg.data_bits = 8U;
        if (!_serial_cfg_valid(&serial->cfg)) return -EINVAL;
    }

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
    if (!serial->rx_rb && _serial_spsc_validate_buf(serial->rx_buf, serial->rx_buf_size) < 0) return -EINVAL;
    if (!serial->tx_rb && _serial_spsc_validate_buf(serial->tx_buf, serial->tx_buf_size) < 0) return -EINVAL;
    if ((serial->tx_rb || serial->tx_buf) && !serial->ops->start_tx) return -EINVAL;
#    endif

    memset(&serial->stats, 0, sizeof(serial->stats));
    serial->open_count = 0U;

#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
    int spsc_err = _serial_spsc_setup(serial);
    if (spsc_err < 0) return spsc_err;
#    endif

    int err = ek_dev_register(&serial->dev, serial->name, &s_serial_dev_ops, serial, serial->flags);
    if (err < 0)
    {
#    if EKCFG_DEV_SERIAL_SPSC_RINGBUF == 1
        _serial_spsc_cleanup(serial);
#    endif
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

#endif /* EKCFG_DEV == 1 */
