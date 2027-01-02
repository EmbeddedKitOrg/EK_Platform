/**
 * @file posix_mqueue.c
 * @brief POSIX 命名消息队列实现（优先级出队、变长拷贝、引用计数与超时收发）
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_MQUEUE == 1)

#    include <stdarg.h>
#    include <string.h>
#    include <mqueue.h>

#    include "ek/mem/heap.h"
#    include "ek/os/mutex.h"
#    include "ek/os/condvar.h"

#    define MQ_NAME_MAX       (32U)
#    define MQ_DESC_SLOT_MASK (0xFFU)
#    define MQ_DESC_MAKE(gen, slot) \
        ((mqd_t)((((uint32_t)(gen)) << 8U) | ((uint32_t)(slot) & MQ_DESC_SLOT_MASK)))
#    define MQ_DESC_SLOT(d) ((uint32_t)(d) & MQ_DESC_SLOT_MASK)
#    define MQ_DESC_GEN(d)  ((uint16_t)(((uint32_t)(d)) >> 8U))

typedef struct mq_msg_hdr
{
    struct mq_msg_hdr *next;
    size_t len;
    unsigned int prio;
} mq_msg_hdr_t;

typedef struct
{
    bool used;
    bool unlinked;
    uint32_t ref_count;
    char name[MQ_NAME_MAX];
    long maxmsg;
    long msgsize;
    long curmsgs;
    size_t stride;
    uint8_t *pool;
    mq_msg_hdr_t *free_head;
    mq_msg_hdr_t *msg_head;
    ek_os_mutex_t *mtx;
    ek_os_condvar_t *not_empty;
    ek_os_condvar_t *not_full;
    EK_OS_MUTEX_STATIC_BUF(mtx_buf);
    EK_OS_CONDVAR_STATIC_BUF(not_empty_buf);
    EK_OS_CONDVAR_STATIC_BUF(not_full_buf);
} posix_mq_obj_t;

typedef struct
{
    bool used;
    uint16_t gen;
    int flags;
    posix_mq_obj_t *obj;
} posix_mq_desc_t;

static posix_mq_obj_t s_mq_objs[EKCFG_POSIX_MQUEUE_MAX];
static posix_mq_desc_t s_mq_descs[EKCFG_POSIX_MQUEUE_MAX_DESCS];

static EK_OS_MUTEX_STATIC_BUF(s_mq_tbl_mtx_buf);
static ek_os_mutex_t *s_mq_tbl_mtx;

static int _mq_tbl_lock(void)
{
    if (!__atomic_load_n(&s_mq_tbl_mtx, __ATOMIC_ACQUIRE))
    {
        bool locked = ek_os_kernel_sched_lock() > 0;
        if (!s_mq_tbl_mtx)
        {
            ek_os_mutex_t *m = ek_os_mutex_create_static(s_mq_tbl_mtx_buf, sizeof(s_mq_tbl_mtx_buf));
            if (ek_is_err(m))
            {
                if (locked) ek_os_kernel_sched_unlock();
                return ek_ptr_err(m);
            }
            __atomic_store_n(&s_mq_tbl_mtx, m, __ATOMIC_RELEASE);
        }
        if (locked) ek_os_kernel_sched_unlock();
    }

    return ek_os_mutex_lock(s_mq_tbl_mtx, EK_OS_FOREVER);
}

static void _mq_tbl_unlock(void)
{
    ek_os_mutex_unlock(s_mq_tbl_mtx);
}

static bool _mq_name_valid(const char *name)
{
    if (!name || (name[0] != '/') || (name[1] == '\0')) return false;

    size_t len = 1U;
    while (name[len] != '\0')
    {
        if (name[len] == '/') return false;
        len++;
        if (len >= MQ_NAME_MAX) return false;
    }

    return true;
}

static posix_mq_obj_t *_mq_find_locked(const char *name)
{
    for (size_t i = 0U; i < (size_t)EKCFG_POSIX_MQUEUE_MAX; i++)
    {
        if (s_mq_objs[i].used && !s_mq_objs[i].unlinked && !strcmp(s_mq_objs[i].name, name))
        {
            return &s_mq_objs[i];
        }
    }
    return NULL;
}

static void _mq_destroy_obj_locked(posix_mq_obj_t *obj)
{
    if (obj->not_full) ek_os_condvar_destroy(obj->not_full);
    if (obj->not_empty) ek_os_condvar_destroy(obj->not_empty);
    if (obj->mtx) ek_os_mutex_destroy(obj->mtx);
    if (obj->pool) ek_free(obj->pool);
    memset(obj, 0, sizeof(*obj));
}

static int _mq_create_obj_locked(const char *name, long maxmsg, long msgsize, posix_mq_obj_t **out_obj)
{
    if ((maxmsg <= 0L) || (msgsize <= 0L)) return -EINVAL;

    size_t hdr_aligned = EK_ALIGN_UP(sizeof(mq_msg_hdr_t), sizeof(void *));
    if ((size_t)msgsize > (SIZE_MAX - hdr_aligned - (sizeof(void *) - 1U))) return -EINVAL;
    size_t stride = EK_ALIGN_UP(hdr_aligned + (size_t)msgsize, sizeof(void *));
    if ((size_t)maxmsg > (SIZE_MAX / stride)) return -ENOMEM;

    posix_mq_obj_t *slot = NULL;
    for (size_t i = 0U; i < (size_t)EKCFG_POSIX_MQUEUE_MAX; i++)
    {
        if (!s_mq_objs[i].used)
        {
            slot = &s_mq_objs[i];
            break;
        }
    }
    if (!slot) return -ENOSPC;

    uint8_t *pool = (uint8_t *)ek_malloc(stride * (size_t)maxmsg);
    if (!pool) return -ENOMEM;

    memset(slot, 0, sizeof(*slot));
    ek_os_mutex_t *mtx = ek_os_mutex_create_static(slot->mtx_buf, sizeof(slot->mtx_buf));
    ek_os_condvar_t *ne = ek_os_condvar_create_static(slot->not_empty_buf, sizeof(slot->not_empty_buf));
    ek_os_condvar_t *nf = ek_os_condvar_create_static(slot->not_full_buf, sizeof(slot->not_full_buf));
    if (ek_is_err(mtx) || ek_is_err(ne) || ek_is_err(nf))
    {
        if (!ek_is_err(nf)) ek_os_condvar_destroy(nf);
        if (!ek_is_err(ne)) ek_os_condvar_destroy(ne);
        if (!ek_is_err(mtx)) ek_os_mutex_destroy(mtx);
        ek_free(pool);
        memset(slot, 0, sizeof(*slot));
        return -ENOMEM;
    }

    slot->used = true;
    slot->unlinked = false;
    slot->ref_count = 0U;
    strncpy(slot->name, name, MQ_NAME_MAX - 1U);
    slot->name[MQ_NAME_MAX - 1U] = '\0';
    slot->maxmsg = maxmsg;
    slot->msgsize = msgsize;
    slot->curmsgs = 0L;
    slot->stride = stride;
    slot->pool = pool;
    slot->mtx = mtx;
    slot->not_empty = ne;
    slot->not_full = nf;
    slot->msg_head = NULL;
    slot->free_head = NULL;

    for (long i = maxmsg - 1L; i >= 0L; i--)
    {
        mq_msg_hdr_t *node = (mq_msg_hdr_t *)(void *)(pool + (size_t)i * stride);
        node->next = slot->free_head;
        node->len = 0U;
        node->prio = 0U;
        slot->free_head = node;
    }

    *out_obj = slot;
    return 0;
}

static mqd_t _mq_alloc_desc_locked(posix_mq_obj_t *obj, int oflag)
{
    for (uint32_t i = 0U; i < (uint32_t)EKCFG_POSIX_MQUEUE_MAX_DESCS; i++)
    {
        if (!s_mq_descs[i].used)
        {
            s_mq_descs[i].used = true;
            if (++s_mq_descs[i].gen == 0U) s_mq_descs[i].gen = 1U;
            s_mq_descs[i].flags = oflag & (O_ACCMODE | O_NONBLOCK);
            s_mq_descs[i].obj = obj;
            obj->ref_count++;
            return MQ_DESC_MAKE(s_mq_descs[i].gen, i);
        }
    }
    return (mqd_t)-1;
}

static posix_mq_desc_t *_mq_lookup_desc_locked(mqd_t mqdes)
{
    if (mqdes <= 0) return NULL;

    uint32_t slot = MQ_DESC_SLOT(mqdes);
    uint16_t gen = MQ_DESC_GEN(mqdes);
    if ((slot >= (uint32_t)EKCFG_POSIX_MQUEUE_MAX_DESCS) || !gen) return NULL;

    posix_mq_desc_t *desc = &s_mq_descs[slot];
    if (!desc->used || (desc->gen != gen) || !desc->obj) return NULL;
    return desc;
}

static inline uint8_t *_mq_msg_payload(mq_msg_hdr_t *hdr)
{
    return (uint8_t *)hdr + EK_ALIGN_UP(sizeof(mq_msg_hdr_t), sizeof(void *));
}

mqd_t mq_open(const char *name, int oflag, ...)
{
    if (!_mq_name_valid(name))
    {
        errno = EINVAL;
        return (mqd_t)-1;
    }

    int acc = oflag & O_ACCMODE;
    if ((acc != O_RDONLY) && (acc != O_WRONLY) && (acc != O_RDWR))
    {
        errno = EINVAL;
        return (mqd_t)-1;
    }

    const struct mq_attr *attr = NULL;
    if (oflag & O_CREAT)
    {
        va_list ap;
        va_start(ap, oflag);
        mode_t mode = (mode_t)va_arg(ap, unsigned int);
        attr = va_arg(ap, const struct mq_attr *);
        va_end(ap);
        __EK_UNUSED(mode);
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0)
    {
        errno = -lerr;
        return (mqd_t)-1;
    }

    posix_mq_obj_t *obj = _mq_find_locked(name);
    bool created = false;
    if (obj)
    {
        if ((oflag & O_CREAT) && (oflag & O_EXCL))
        {
            _mq_tbl_unlock();
            errno = EEXIST;
            return (mqd_t)-1;
        }
    }
    else
    {
        if (!(oflag & O_CREAT))
        {
            _mq_tbl_unlock();
            errno = ENOENT;
            return (mqd_t)-1;
        }

        long maxmsg = attr ? attr->mq_maxmsg : (long)EKCFG_POSIX_MQUEUE_DEFAULT_MAXMSG;
        long msgsize = attr ? attr->mq_msgsize : (long)EKCFG_POSIX_MQUEUE_DEFAULT_MSGSIZE;
        int cerr = _mq_create_obj_locked(name, maxmsg, msgsize, &obj);
        if (cerr < 0)
        {
            _mq_tbl_unlock();
            errno = -cerr;
            return (mqd_t)-1;
        }
        created = true;
    }

    mqd_t mqdes = _mq_alloc_desc_locked(obj, oflag);
    if (mqdes == (mqd_t)-1)
    {
        if (created) _mq_destroy_obj_locked(obj);
        _mq_tbl_unlock();
        errno = EMFILE;
        return (mqd_t)-1;
    }

    _mq_tbl_unlock();
    return mqdes;
}

int mq_close(mqd_t mqdes)
{
    int lerr = _mq_tbl_lock();
    if (lerr < 0) return posix_errno_ret(lerr);

    posix_mq_desc_t *desc = _mq_lookup_desc_locked(mqdes);
    if (!desc)
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    posix_mq_obj_t *obj = desc->obj;
    desc->used = false;
    desc->flags = 0;
    desc->obj = NULL;

    if (obj->ref_count) obj->ref_count--;
    if (!obj->ref_count && obj->unlinked)
    {
        _mq_destroy_obj_locked(obj);
    }

    _mq_tbl_unlock();
    return 0;
}

int mq_unlink(const char *name)
{
    if (!_mq_name_valid(name))
    {
        errno = EINVAL;
        return -1;
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0) return posix_errno_ret(lerr);

    posix_mq_obj_t *obj = _mq_find_locked(name);
    if (!obj)
    {
        _mq_tbl_unlock();
        errno = ENOENT;
        return -1;
    }

    obj->unlinked = true;
    obj->name[0] = '\0';
    if (!obj->ref_count)
    {
        _mq_destroy_obj_locked(obj);
    }

    _mq_tbl_unlock();
    return 0;
}

int mq_getattr(mqd_t mqdes, struct mq_attr *mqstat)
{
    if (!mqstat)
    {
        errno = EINVAL;
        return -1;
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0) return posix_errno_ret(lerr);

    posix_mq_desc_t *desc = _mq_lookup_desc_locked(mqdes);
    if (!desc)
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    posix_mq_obj_t *obj = desc->obj;
    long dflags = (desc->flags & O_NONBLOCK) ? (long)O_NONBLOCK : 0L;
    _mq_tbl_unlock();

    ek_os_mutex_lock(obj->mtx, EK_OS_FOREVER);
    mqstat->mq_flags = dflags;
    mqstat->mq_maxmsg = obj->maxmsg;
    mqstat->mq_msgsize = obj->msgsize;
    mqstat->mq_curmsgs = obj->curmsgs;
    ek_os_mutex_unlock(obj->mtx);
    return 0;
}

int mq_setattr(mqd_t mqdes, const struct mq_attr *mqstat, struct mq_attr *omqstat)
{
    if (!mqstat)
    {
        errno = EINVAL;
        return -1;
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0) return posix_errno_ret(lerr);

    posix_mq_desc_t *desc = _mq_lookup_desc_locked(mqdes);
    if (!desc)
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    posix_mq_obj_t *obj = desc->obj;
    long old_flags = (desc->flags & O_NONBLOCK) ? (long)O_NONBLOCK : 0L;
    if (mqstat->mq_flags & O_NONBLOCK)
    {
        desc->flags |= O_NONBLOCK;
    }
    else
    {
        desc->flags &= ~O_NONBLOCK;
    }
    _mq_tbl_unlock();

    if (omqstat)
    {
        ek_os_mutex_lock(obj->mtx, EK_OS_FOREVER);
        omqstat->mq_flags = old_flags;
        omqstat->mq_maxmsg = obj->maxmsg;
        omqstat->mq_msgsize = obj->msgsize;
        omqstat->mq_curmsgs = obj->curmsgs;
        ek_os_mutex_unlock(obj->mtx);
    }

    return 0;
}

static int _mq_send_common(
    mqd_t mqdes, const char *msg_ptr, size_t msg_len, unsigned int msg_prio, const struct timespec *abs_timeout)
{
    if (msg_len && !msg_ptr)
    {
        errno = EINVAL;
        return -1;
    }
    if (msg_prio >= MQ_PRIO_MAX)
    {
        errno = EINVAL;
        return -1;
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0) return posix_errno_ret(lerr);

    posix_mq_desc_t *desc = _mq_lookup_desc_locked(mqdes);
    if (!desc)
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    int acc = desc->flags & O_ACCMODE;
    if ((acc != O_WRONLY) && (acc != O_RDWR))
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    bool nonblock = (desc->flags & O_NONBLOCK) != 0;
    posix_mq_obj_t *obj = desc->obj;
    obj->ref_count++;
    _mq_tbl_unlock();

    int ret = 0;
    ek_os_mutex_lock(obj->mtx, EK_OS_FOREVER);

    if (msg_len > (size_t)obj->msgsize)
    {
        ret = -EMSGSIZE;
    }
    else
    {
        while (!obj->free_head)
        {
            if (nonblock)
            {
                ret = -EAGAIN;
                break;
            }

            int64_t ticks = EK_OS_FOREVER;
            if (abs_timeout)
            {
                int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abs_timeout, &ticks);
                if (cerr < 0)
                {
                    ret = cerr;
                    break;
                }
            }

            int werr = ek_os_condvar_wait(obj->not_full, obj->mtx, ticks);
            if (werr < 0)
            {
                ret = werr;
                break;
            }
        }

        if (!ret)
        {
            mq_msg_hdr_t *node = obj->free_head;
            obj->free_head = node->next;
            node->len = msg_len;
            node->prio = msg_prio;
            if (msg_len) memcpy(_mq_msg_payload(node), msg_ptr, msg_len);

            /* 按优先级降序插入（同优先级严格 FIFO 挂在同级尾部） */
            mq_msg_hdr_t **pp = &obj->msg_head;
            while (*pp && ((*pp)->prio >= msg_prio))
            {
                pp = &(*pp)->next;
            }
            node->next = *pp;
            *pp = node;
            obj->curmsgs++;

            ek_os_condvar_signal(obj->not_empty);
        }
    }

    ek_os_mutex_unlock(obj->mtx);

    if (!_mq_tbl_lock())
    {
        if (obj->ref_count) obj->ref_count--;
        if (!obj->ref_count && obj->unlinked) _mq_destroy_obj_locked(obj);
        _mq_tbl_unlock();
    }

    return posix_errno_ret(ret);
}

int mq_send(mqd_t mqdes, const char *msg_ptr, size_t msg_len, unsigned int msg_prio)
{
    return _mq_send_common(mqdes, msg_ptr, msg_len, msg_prio, NULL);
}

int mq_timedsend(
    mqd_t mqdes, const char *msg_ptr, size_t msg_len, unsigned int msg_prio, const struct timespec *abs_timeout)
{
    return _mq_send_common(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}

static ssize_t _mq_recv_common(
    mqd_t mqdes, char *msg_ptr, size_t msg_len, unsigned int *msg_prio, const struct timespec *abs_timeout)
{
    if (!msg_ptr)
    {
        errno = EINVAL;
        return -1;
    }

    int lerr = _mq_tbl_lock();
    if (lerr < 0)
    {
        errno = -lerr;
        return -1;
    }

    posix_mq_desc_t *desc = _mq_lookup_desc_locked(mqdes);
    if (!desc)
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    int acc = desc->flags & O_ACCMODE;
    if ((acc != O_RDONLY) && (acc != O_RDWR))
    {
        _mq_tbl_unlock();
        errno = EBADF;
        return -1;
    }

    bool nonblock = (desc->flags & O_NONBLOCK) != 0;
    posix_mq_obj_t *obj = desc->obj;
    obj->ref_count++;
    _mq_tbl_unlock();

    ssize_t ret = 0;
    ek_os_mutex_lock(obj->mtx, EK_OS_FOREVER);

    if (msg_len < (size_t)obj->msgsize)
    {
        ret = -EMSGSIZE;
    }
    else
    {
        while (!obj->msg_head)
        {
            if (nonblock)
            {
                ret = -EAGAIN;
                break;
            }

            int64_t ticks = EK_OS_FOREVER;
            if (abs_timeout)
            {
                int cerr = posix_abstime_to_timeout(CLOCK_REALTIME, abs_timeout, &ticks);
                if (cerr < 0)
                {
                    ret = cerr;
                    break;
                }
            }

            int werr = ek_os_condvar_wait(obj->not_empty, obj->mtx, ticks);
            if (werr < 0)
            {
                ret = werr;
                break;
            }
        }

        if (!ret)
        {
            mq_msg_hdr_t *node = obj->msg_head;
            obj->msg_head = node->next;
            size_t len = node->len;
            unsigned int prio = node->prio;
            if (len) memcpy(msg_ptr, _mq_msg_payload(node), len);
            if (msg_prio) *msg_prio = prio;

            node->next = obj->free_head;
            obj->free_head = node;
            obj->curmsgs--;

            ek_os_condvar_signal(obj->not_full);
            ret = (ssize_t)len;
        }
    }

    ek_os_mutex_unlock(obj->mtx);

    if (!_mq_tbl_lock())
    {
        if (obj->ref_count) obj->ref_count--;
        if (!obj->ref_count && obj->unlinked) _mq_destroy_obj_locked(obj);
        _mq_tbl_unlock();
    }

    if (ret < 0)
    {
        errno = (int)(-ret);
        return -1;
    }
    return ret;
}

ssize_t mq_receive(mqd_t mqdes, char *msg_ptr, size_t msg_len, unsigned int *msg_prio)
{
    return _mq_recv_common(mqdes, msg_ptr, msg_len, msg_prio, NULL);
}

ssize_t mq_timedreceive(
    mqd_t mqdes, char *msg_ptr, size_t msg_len, unsigned int *msg_prio, const struct timespec *abs_timeout)
{
    return _mq_recv_common(mqdes, msg_ptr, msg_len, msg_prio, abs_timeout);
}

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_MQUEUE == 1) */
