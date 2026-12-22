/**
 * @file slab.c
 * @brief 固定块大小分配器实现
 * @author N1netyNine99
 */

#include "ek/mem/slab.h"

#if EKCFG_SLAB == 1

#    if EKCFG_ARCH == 1
#        include "ek/core/arch.h"
#    endif

#    define SLAB_MAGIC 0x534C4142UL /* "SLAB" */

static inline uint32_t _slab_lock(void)
{
#    if EKCFG_ARCH == 1
    return ek_arch_irq_lock();
#    else
    return 0U;
#    endif
}

static inline void _slab_unlock(uint32_t flags)
{
#    if EKCFG_ARCH == 1
    ek_arch_irq_unlock(flags);
#    else
    __EK_UNUSED(flags);
#    endif
}

static inline bool _slab_valid(const ek_slab_t *slab)
{
    return slab && (slab->magic == SLAB_MAGIC) && slab->pool_start;
}

int ek_slab_create(ek_slab_t *slab, void *start, size_t stride, size_t count)
{
    if (!slab || !start || !stride || !count) return -EINVAL;
    if ((uintptr_t)start % alignof(ek_slab_node_t)) return -EINVAL;
    if ((stride < sizeof(ek_slab_node_t)) || (stride % alignof(ek_slab_node_t))) return -EINVAL;
    if (count > (SIZE_MAX / stride)) return -EINVAL;

    slab->magic = SLAB_MAGIC;
    slab->pool_start = (uint8_t *)start;
    slab->stride = stride;
    slab->total = count;
    slab->used = 0U;
    slab->bump = 0U;
    slab->free_list = NULL;

    return 0;
}

void ek_slab_destroy(ek_slab_t *slab)
{
    if (!slab) return;

    uint32_t flags = _slab_lock();
    slab->magic = 0U;
    slab->pool_start = NULL;
    slab->stride = 0U;
    slab->total = 0U;
    slab->used = 0U;
    slab->bump = 0U;
    slab->free_list = NULL;
    _slab_unlock(flags);
}

void *ek_slab_alloc(ek_slab_t *slab)
{
    if (!_slab_valid(slab)) return NULL;

    uint32_t flags = _slab_lock();
    void *block = NULL;

    if (!_slab_valid(slab)) goto end;

    // 优先复用空闲链表；链表为空时按 bump 游标直接切出全新块（lazy-init）
    if (slab->free_list)
    {
        ek_slab_node_t *node = slab->free_list;
        slab->free_list = node->next;
        block = node;
    }
    else if (slab->bump < slab->total)
    {
        block = slab->pool_start + (slab->bump++) * slab->stride;
    }

    if (block) slab->used++;

end:
    _slab_unlock(flags);
    return block;
}

void ek_slab_free(ek_slab_t *slab, void *ptr)
{
    if (!ptr || !_slab_valid(slab)) return;

    uint32_t flags = _slab_lock();

    if (!_slab_valid(slab) || !slab->used) goto end;

    uintptr_t addr = (uintptr_t)ptr;
    uintptr_t start = (uintptr_t)slab->pool_start;
    uintptr_t end_addr = start + slab->bump * slab->stride;
    if ((addr < start) || (addr >= end_addr) || ((addr - start) % slab->stride)) goto end;

    ek_slab_node_t *node = (ek_slab_node_t *)ptr;
    node->next = slab->free_list;
    slab->free_list = node;
    slab->used--;

end:
    _slab_unlock(flags);
}

size_t ek_slab_total(const ek_slab_t *slab)
{
    if (!_slab_valid(slab)) return 0U;
    return slab->total;
}

size_t ek_slab_used(const ek_slab_t *slab)
{
    if (!_slab_valid(slab)) return 0U;

    uint32_t flags = _slab_lock();
    size_t used = _slab_valid(slab) ? slab->used : 0U;
    _slab_unlock(flags);
    return used;
}

size_t ek_slab_unused(const ek_slab_t *slab)
{
    if (!_slab_valid(slab)) return 0U;

    uint32_t flags = _slab_lock();
    size_t unused = _slab_valid(slab) ? (slab->total - slab->used) : 0U;
    _slab_unlock(flags);
    return unused;
}

size_t ek_slab_peak(const ek_slab_t *slab)
{
    if (!_slab_valid(slab)) return 0U;

    uint32_t flags = _slab_lock();
    size_t peak = _slab_valid(slab) ? slab->bump : 0U;
    _slab_unlock(flags);
    return peak;
}

#endif /* EKCFG_SLAB == 1 */
