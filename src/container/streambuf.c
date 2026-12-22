/**
 * @file streambuf.c
 * @brief 无锁 SPSC 字节流环形缓冲区实现
 * @author N1netyNine99
 */

#include "ek/container/streambuf.h"

#if EKCFG_STREAMBUF == 1

#    include "ek/core/assert.h"
#    include "ek/mem/heap.h"

#    define STREAMBUF_MAGIC            0x53544246UL
#    define STREAMBUF_HDR              ((size_t)EK_ALIGN_UP(sizeof(uint32_t), alignof(ek_streambuf_t)))
#    define STREAMBUF_FROM_BUF(buf)    ((ek_streambuf_t *)(uintptr_t)((uintptr_t)(buf) + STREAMBUF_HDR))
#    define STREAMBUF_GET_MAGIC(sb)    (*(const uint32_t *)(uintptr_t)((uintptr_t)(sb) - STREAMBUF_HDR))
#    define STREAMBUF_SET_MAGIC(sb, v) (*(uint32_t *)(uintptr_t)((uintptr_t)(sb) - STREAMBUF_HDR) = (uint32_t)(v))

#    define _sb_load_rlx(p)            ek_atomic_load_explicit((p), EK_ATOMIC_RELAXED)
#    define _sb_load_acq(p)            ek_atomic_load_explicit((p), EK_ATOMIC_ACQUIRE)
#    define _sb_store_rel(p, v)        ek_atomic_store_explicit((p), (v), EK_ATOMIC_RELEASE)

static inline bool _sb_pow2_valid(size_t cap)
{
    return (cap >= 2U) && ((cap & (cap - 1U)) == 0U);
}

static inline bool _sb_valid(const ek_streambuf_t *sb)
{
    if (ek_is_err_or_null(sb)) return false;
    if (!sb->mem_owned) return STREAMBUF_GET_MAGIC(sb) == STREAMBUF_MAGIC;
    return true;
}

static size_t _sb_copy_out(const ek_streambuf_t *sb, size_t out, void *buf, size_t size)
{
    size_t in = _sb_load_acq(&sb->in);
    size_t cap = sb->mask + 1U;
    size_t used = in - out;
    if (size > used) size = used;
    if (size == 0U) return 0U;

    size_t off = out & sb->mask;
    size_t first = (size < (cap - off)) ? size : (cap - off);
    memcpy(buf, sb->data + off, first);
    if (first < size)
    {
        memcpy((uint8_t *)buf + first, sb->data, size - first);
    }

    return size;
}

ek_streambuf_t *ek_streambuf_create(size_t cap)
{
    if (cap < 2U) return ek_err_ptr(-EINVAL);
    ek_assert(_sb_pow2_valid(cap) && "'cap' must be a power of 2.");
    if (!_sb_pow2_valid(cap)) return ek_err_ptr(-EINVAL);
    if (cap > (SIZE_MAX - sizeof(ek_streambuf_t))) return ek_err_ptr(-EINVAL);

    ek_streambuf_t *sb = ek_malloc(sizeof(*sb) + cap);
    if (!sb) return ek_err_ptr(-ENOMEM);

    sb->mem_owned = true;
    ek_atomic_init(&sb->in, 0U);
    ek_atomic_init(&sb->out, 0U);
    sb->mask = cap - 1U;

    return sb;
}

ek_streambuf_t *ek_streambuf_create_static(void *buf, size_t size, size_t cap)
{
    if (!buf || cap < 2U) return ek_err_ptr(-EINVAL);
    ek_assert(_sb_pow2_valid(cap) && "'cap' must be a power of 2.");
    if (!_sb_pow2_valid(cap)) return ek_err_ptr(-EINVAL);
    if ((uintptr_t)buf % alignof(ek_streambuf_t)) return ek_err_ptr(-EINVAL);
    if (cap > (SIZE_MAX - STREAMBUF_HDR - sizeof(ek_streambuf_t))) return ek_err_ptr(-EINVAL);
    if (size < EK_STREAMBUF_STATIC_BUF_SIZE(cap)) return ek_err_ptr(-EINVAL);

    ek_streambuf_t *sb = STREAMBUF_FROM_BUF(buf);
    sb->mem_owned = false;
    ek_atomic_init(&sb->in, 0U);
    ek_atomic_init(&sb->out, 0U);
    sb->mask = cap - 1U;
    STREAMBUF_SET_MAGIC(sb, STREAMBUF_MAGIC);

    return sb;
}

void ek_streambuf_destroy(ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return;

    if (sb->mem_owned)
    {
        ek_free(sb);
        return;
    }

    STREAMBUF_SET_MAGIC(sb, 0U);
    ek_atomic_store_explicit(&sb->in, 0U, EK_ATOMIC_RELAXED);
    ek_atomic_store_explicit(&sb->out, 0U, EK_ATOMIC_RELAXED);
    sb->mask = 0U;
}

size_t ek_streambuf_write(ek_streambuf_t *sb, const void *buf, size_t size)
{
    if (!_sb_valid(sb) || !buf || size == 0U) return 0U;

    size_t in = _sb_load_rlx(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    size_t cap = sb->mask + 1U;
    size_t avail = cap - (in - out);
    if (size > avail) size = avail;
    if (size == 0U) return 0U;

    size_t off = in & sb->mask;
    size_t first = (size < (cap - off)) ? size : (cap - off);
    memcpy(sb->data + off, buf, first);
    if (first < size)
    {
        memcpy(sb->data, (const uint8_t *)buf + first, size - first);
    }

    _sb_store_rel(&sb->in, in + size);
    return size;
}

size_t ek_streambuf_read(ek_streambuf_t *sb, void *buf, size_t size)
{
    if (!_sb_valid(sb) || !buf || size == 0U) return 0U;

    size_t out = _sb_load_rlx(&sb->out);
    size_t n = _sb_copy_out(sb, out, buf, size);
    if (n > 0U)
    {
        _sb_store_rel(&sb->out, out + n);
    }

    return n;
}

size_t ek_streambuf_peek(const ek_streambuf_t *sb, void *buf, size_t size)
{
    if (!_sb_valid(sb) || !buf || size == 0U) return 0U;

    size_t out = _sb_load_acq(&sb->out);
    return _sb_copy_out(sb, out, buf, size);
}

size_t ek_streambuf_skip(ek_streambuf_t *sb, size_t size)
{
    if (!_sb_valid(sb) || size == 0U) return 0U;

    size_t out = _sb_load_rlx(&sb->out);
    size_t in = _sb_load_acq(&sb->in);
    size_t used = in - out;
    if (size > used) size = used;
    if (size == 0U) return 0U;

    _sb_store_rel(&sb->out, out + size);
    return size;
}

size_t ek_streambuf_cap(const ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return 0U;
    return sb->mask + 1U;
}

size_t ek_streambuf_used(const ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return 0U;
    size_t in = _sb_load_acq(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    return in - out;
}

size_t ek_streambuf_avail(const ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return 0U;
    size_t in = _sb_load_acq(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    return (sb->mask + 1U) - (in - out);
}

bool ek_streambuf_is_empty(const ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return true;
    size_t in = _sb_load_acq(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    return in == out;
}

bool ek_streambuf_is_full(const ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return false;
    size_t in = _sb_load_acq(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    return (in - out) == (sb->mask + 1U);
}

void ek_streambuf_reset(ek_streambuf_t *sb)
{
    if (!_sb_valid(sb)) return;
    _sb_store_rel(&sb->in, 0U);
    _sb_store_rel(&sb->out, 0U);
}

size_t ek_streambuf_read_linear(const ek_streambuf_t *sb, const uint8_t **ptr)
{
    if (ptr) *ptr = NULL;
    if (!_sb_valid(sb) || !ptr) return 0U;

    size_t out = _sb_load_acq(&sb->out);
    size_t in = _sb_load_acq(&sb->in);
    size_t used = in - out;
    if (used == 0U) return 0U;

    size_t cap = sb->mask + 1U;
    size_t off = out & sb->mask;
    size_t first = (used < (cap - off)) ? used : (cap - off);
    *ptr = sb->data + off;
    return first;
}

size_t ek_streambuf_write_linear(ek_streambuf_t *sb, uint8_t **ptr)
{
    if (ptr) *ptr = NULL;
    if (!_sb_valid(sb) || !ptr) return 0U;

    size_t in = _sb_load_rlx(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    size_t cap = sb->mask + 1U;
    size_t avail = cap - (in - out);
    if (avail == 0U) return 0U;

    size_t off = in & sb->mask;
    size_t first = (avail < (cap - off)) ? avail : (cap - off);
    *ptr = sb->data + off;
    return first;
}

size_t ek_streambuf_commit(ek_streambuf_t *sb, size_t size)
{
    if (!_sb_valid(sb) || size == 0U) return 0U;

    size_t in = _sb_load_rlx(&sb->in);
    size_t out = _sb_load_acq(&sb->out);
    size_t avail = (sb->mask + 1U) - (in - out);
    if (size > avail) size = avail;
    if (size == 0U) return 0U;

    _sb_store_rel(&sb->in, in + size);
    return size;
}

#endif /* EKCFG_STREAMBUF == 1 */
