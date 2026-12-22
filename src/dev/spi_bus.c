/**
 * @file spi_bus.c
 * @brief SPI 总线注册、互斥锁保护与多段传输分发实现
 * @author N1netyNine99
 */

#include "ek/dev/spi_bus.h"

#if EKCFG_DEV == 1

static ek_list_node_t s_spi_bus_list = EK_LIST_HEAD_INIT(s_spi_bus_list);

static bool _spi_name_valid(const char *name)
{
    if (!name || name[0] == '\0') return false;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return false;
    if (strchr(name, '/') != NULL) return false;
    return true;
}

static inline bool _spi_bus_is_ready(const ek_spi_bus_t *bus)
{
    return bus && (bus->flags & EK_SPI_BUS_FLAG_REGISTERED) && bus->ops && bus->ops->xfer;
}

static inline void _spi_cs_select(const ek_spi_dev_t *dev, bool active)
{
    if (dev->cs_ctrl)
    {
        dev->cs_ctrl(active, dev->cs_arg);
    }
    else if (dev->bus->ops->cs_set)
    {
        dev->bus->ops->cs_set(dev->bus, dev->cs_id, active);
    }
}

int ek_spi_bus_register(ek_spi_bus_t *bus, const char *name, const ek_spi_bus_ops_t *ops, void *priv)
{
    if (!bus || !ops || !ops->xfer || !_spi_name_valid(name)) return -EINVAL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_spi_bus_list)
    {
        ek_spi_bus_t *tmp = EK_CONTAINER_OF(n, ek_spi_bus_t, node);
        if (tmp == bus) return -EINVAL;
        if (!strcmp(tmp->name, name)) return -EEXIST;
    }

    ek_list_init(&bus->node);
    bus->name = name;
    bus->ops = ops;
    bus->priv = priv;
    bus->owner = NULL;
    bus->flags = EK_SPI_BUS_FLAG_REGISTERED;

#    if EKCFG_OS == 1
    ek_os_mutex_t *lock = ek_os_mutex_create_static(bus->lock_buf, sizeof(bus->lock_buf));
    if (ek_is_err(lock))
    {
        int err = ek_ptr_err(lock);
        memset(bus, 0, sizeof(*bus));
        return err;
    }
    bus->lock = lock;
#    endif

    ek_list_insert_tail(&s_spi_bus_list, &bus->node);
    return 0;
}

int ek_spi_bus_unregister(ek_spi_bus_t *bus)
{
    if (!_spi_bus_is_ready(bus)) return -EINVAL;

    ek_list_node_t *n = NULL;
    bool found = false;
    ek_list_foreach(n, &s_spi_bus_list)
    {
        if (EK_CONTAINER_OF(n, ek_spi_bus_t, node) == bus)
        {
            found = true;
            break;
        }
    }

    if (!found) return -EINVAL;

#    if EKCFG_OS == 1
    if (bus->lock) ek_os_mutex_destroy(bus->lock);
#    endif

    ek_list_remove(&bus->node);
    memset(bus, 0, sizeof(*bus));
    return 0;
}

ek_spi_bus_t *ek_spi_bus_find(const char *name)
{
    if (!_spi_name_valid(name)) return NULL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_spi_bus_list)
    {
        ek_spi_bus_t *bus = EK_CONTAINER_OF(n, ek_spi_bus_t, node);
        if (!strcmp(bus->name, name)) return bus;
    }

    return NULL;
}

int ek_spi_bus_lock(ek_spi_bus_t *bus, int64_t timeout)
{
    if (!_spi_bus_is_ready(bus)) return -EINVAL;

#    if EKCFG_OS == 1
    if (!ek_os_kernel_is_running()) return 0;
    return ek_os_mutex_lock(bus->lock, (timeout < 0) ? EK_OS_FOREVER : timeout);
#    else
    __EK_UNUSED(timeout);
    return 0;
#    endif
}

int ek_spi_bus_unlock(ek_spi_bus_t *bus)
{
    if (!_spi_bus_is_ready(bus)) return -EINVAL;

#    if EKCFG_OS == 1
    if (!ek_os_kernel_is_running()) return 0;
    return ek_os_mutex_unlock(bus->lock);
#    else
    return 0;
#    endif
}

int ek_spi_bus_reset(ek_spi_bus_t *bus)
{
    if (!_spi_bus_is_ready(bus)) return -EINVAL;
    if (!bus->ops->reset) return -ENOTSUP;

    int err = ek_spi_bus_lock(bus, -1);
    if (err < 0) return err;

    err = bus->ops->reset(bus);
    bus->owner = NULL;

    ek_spi_bus_unlock(bus);
    return err;
}

int ek_spi_dev_init(ek_spi_dev_t *dev, ek_spi_bus_t *bus, uint16_t cs_id, const ek_spi_cfg_t *cfg)
{
    if (!dev || !bus || !cfg) return -EINVAL;

    dev->bus = bus;
    dev->cfg = *cfg;
    if (dev->cfg.bits_per_word == 0U) dev->cfg.bits_per_word = 8U;
    dev->cs_id = cs_id;
    dev->cs_ctrl = NULL;
    dev->cs_arg = NULL;

    return 0;
}

int ek_spi_transfer(ek_spi_dev_t *dev, const ek_spi_msg_t *msgs, size_t num)
{
    if (!dev || !_spi_bus_is_ready(dev->bus) || !msgs || num == 0U) return -EINVAL;

    bool has_data = false;
    for (size_t i = 0U; i < num; i++)
    {
        if (msgs[i].len > 0U)
        {
            has_data = true;
            break;
        }
    }
    if (!has_data) return 0;

    ek_spi_bus_t *bus = dev->bus;
    int err = ek_spi_bus_lock(bus, -1);
    if (err < 0) return err;

    if (bus->owner != dev)
    {
        if (bus->ops->configure)
        {
            err = bus->ops->configure(bus, &dev->cfg);
            if (err < 0)
            {
                ek_spi_bus_unlock(bus);
                return err;
            }
        }
        bus->owner = dev;
    }

    _spi_cs_select(dev, true);
    err = bus->ops->xfer(bus, msgs, num);
    _spi_cs_select(dev, false);

    ek_spi_bus_unlock(bus);
    return err;
}

#endif /* EKCFG_DEV == 1 */
