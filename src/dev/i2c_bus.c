/**
 * @file i2c_bus.c
 * @brief I2C 总线注册、互斥锁保护与事务传输分发实现
 * @author N1netyNine99
 */

#include "ek/dev/i2c_bus.h"

#if EKCFG_DEV == 1

static ek_list_node_t s_i2c_bus_list = EK_LIST_HEAD_INIT(s_i2c_bus_list);

static bool _i2c_name_valid(const char *name)
{
    if (!name || name[0] == '\0') return false;
    if (!strcmp(name, ".") || !strcmp(name, "..")) return false;
    if (strchr(name, '/') != NULL) return false;
    return true;
}

static inline bool _i2c_bus_is_ready(const ek_i2c_bus_t *bus)
{
    return bus && (bus->flags & EK_I2C_BUS_FLAG_REGISTERED) && bus->ops && bus->ops->xfer;
}

static inline bool _i2c_addr_valid(uint16_t addr, uint16_t flags)
{
    return (flags & EK_I2C_ADDR_10BIT) ? (addr <= 0x03FFU) : (addr <= 0x007FU);
}

int ek_i2c_bus_register(ek_i2c_bus_t *bus, const char *name, const ek_i2c_bus_ops_t *ops, void *priv)
{
    if (!bus || !ops || !ops->xfer || !_i2c_name_valid(name)) return -EINVAL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_i2c_bus_list)
    {
        ek_i2c_bus_t *tmp = EK_CONTAINER_OF(n, ek_i2c_bus_t, node);
        if (tmp == bus) return -EINVAL;
        if (!strcmp(tmp->name, name)) return -EEXIST;
    }

    ek_list_init(&bus->node);
    bus->name = name;
    bus->ops = ops;
    bus->priv = priv;
    bus->flags = EK_I2C_BUS_FLAG_REGISTERED;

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

    ek_list_insert_tail(&s_i2c_bus_list, &bus->node);
    return 0;
}

int ek_i2c_bus_unregister(ek_i2c_bus_t *bus)
{
    if (!_i2c_bus_is_ready(bus)) return -EINVAL;

    ek_list_node_t *n = NULL;
    bool found = false;
    ek_list_foreach(n, &s_i2c_bus_list)
    {
        if (EK_CONTAINER_OF(n, ek_i2c_bus_t, node) == bus)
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

ek_i2c_bus_t *ek_i2c_bus_find(const char *name)
{
    if (!_i2c_name_valid(name)) return NULL;

    ek_list_node_t *n = NULL;
    ek_list_foreach(n, &s_i2c_bus_list)
    {
        ek_i2c_bus_t *bus = EK_CONTAINER_OF(n, ek_i2c_bus_t, node);
        if (!strcmp(bus->name, name)) return bus;
    }

    return NULL;
}

int ek_i2c_bus_lock(ek_i2c_bus_t *bus, int64_t timeout)
{
    if (!_i2c_bus_is_ready(bus)) return -EINVAL;

#    if EKCFG_OS == 1
    if (!ek_os_kernel_is_running()) return 0;
    return ek_os_mutex_lock(bus->lock, (timeout < 0) ? EK_OS_FOREVER : timeout);
#    else
    __EK_UNUSED(timeout);
    return 0;
#    endif
}

int ek_i2c_bus_unlock(ek_i2c_bus_t *bus)
{
    if (!_i2c_bus_is_ready(bus)) return -EINVAL;

#    if EKCFG_OS == 1
    if (!ek_os_kernel_is_running()) return 0;
    return ek_os_mutex_unlock(bus->lock);
#    else
    return 0;
#    endif
}

int ek_i2c_bus_transfer(ek_i2c_bus_t *bus, const ek_i2c_msg_t *msgs, size_t num)
{
    if (!_i2c_bus_is_ready(bus) || !msgs || num == 0U) return -EINVAL;

    for (size_t i = 0U; i < num; i++)
    {
        if (!_i2c_addr_valid(msgs[i].addr, msgs[i].flags)) return -EINVAL;
        if (msgs[i].len > 0U && !msgs[i].buf) return -EINVAL;
        if (i == 0U && (msgs[i].flags & EK_I2C_NO_START)) return -EINVAL;
    }

    int err = ek_i2c_bus_lock(bus, -1);
    if (err < 0) return err;

    err = bus->ops->xfer(bus, msgs, num);

    ek_i2c_bus_unlock(bus);
    return err;
}

int ek_i2c_bus_probe(ek_i2c_bus_t *bus, uint16_t addr, uint16_t flags)
{
    if (!_i2c_bus_is_ready(bus) || !_i2c_addr_valid(addr, flags)) return -EINVAL;

    if (bus->ops->probe)
    {
        int err = ek_i2c_bus_lock(bus, -1);
        if (err < 0) return err;

        err = bus->ops->probe(bus, addr, (uint16_t)(flags & EK_I2C_ADDR_10BIT));

        ek_i2c_bus_unlock(bus);
        return err;
    }

    const ek_i2c_msg_t msg = {
        .addr = addr,
        .flags = (uint16_t)((flags & EK_I2C_ADDR_10BIT) | EK_I2C_WR),
        .buf = NULL,
        .len = 0U,
    };
    return ek_i2c_bus_transfer(bus, &msg, 1U);
}

int ek_i2c_bus_reset(ek_i2c_bus_t *bus)
{
    if (!_i2c_bus_is_ready(bus)) return -EINVAL;
    if (!bus->ops->reset) return -ENOTSUP;

    int err = ek_i2c_bus_lock(bus, -1);
    if (err < 0) return err;

    err = bus->ops->reset(bus);

    ek_i2c_bus_unlock(bus);
    return err;
}

int ek_i2c_dev_init(ek_i2c_dev_t *dev, ek_i2c_bus_t *bus, uint16_t addr, uint16_t flags)
{
    if (!dev || !bus || !_i2c_addr_valid(addr, flags)) return -EINVAL;

    dev->bus = bus;
    dev->addr = addr;
    dev->flags = (uint16_t)(flags & EK_I2C_ADDR_10BIT);

    return 0;
}

#endif /* EKCFG_DEV == 1 */
