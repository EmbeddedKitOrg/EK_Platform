/**
 * @file heap.c
 * @brief 内存管理实现
 * @author N1netyNine99
 */

#include "ek/mem/heap.h"

#if EKCFG_HEAP_TLSF == 1
#    include "ek/core/export.h"
#    if EKCFG_OS == 1
#        include "ek/os/kernel.h"
#        include "ek/core/arch.h"
#    endif
/*
 * 所有堆（全局默认堆与独立堆实例）的 TLSF 索引参数均由内部函数 _heap_resolve_params()
 * 按缓冲区大小在初始化时自动计算；独立堆亦可通过 ek_heap_cfg_t / EK_DEFINE_HEAP*_EX 显式覆盖。
 */

#    define HEAP_MAGIC 0x48454150UL /* "HEAP" */

#    ifdef EKCFG_HEAP_SECTION
static uint8_t s_default_heap[EKCFG_HEAP_SIZE] __EK_ALIGNED(sizeof(void *)) __EK_SECTION(EKCFG_HEAP_SECTION);
#    else
static uint8_t s_default_heap[EKCFG_HEAP_SIZE] __EK_ALIGNED(sizeof(void *));
#    endif
static ek_heap_t s_default_heap_obj;

typedef struct
{
    size_t used;
    size_t unused;
} heap_status_t;

/* ========== 静态函数实现 ========== */

static inline bool _heap_in_isr(void)
{
#    if EKCFG_OS == 1
    return ek_arch_in_isr();
#    else
    return false;
#    endif
}

static inline bool _heap_lock(void)
{
#    if EKCFG_OS == 1
    // 内核未启动时返回 -ESRCH，自动退化为无锁；启动后加调度器锁保护堆操作
    return ek_os_kernel_sched_lock() > 0;
#    else
    return false;
#    endif
}

static inline void _heap_unlock(bool locked)
{
#    if EKCFG_OS == 1
    if (locked) ek_os_kernel_sched_unlock();
#    else
    __EK_UNUSED(locked);
#    endif
}

static inline bool _heap_valid(const ek_heap_t *heap)
{
    return !ek_is_err_or_null(heap) && (heap->magic == HEAP_MAGIC) && heap->tlsf;
}

static inline size_t _heap_hdr_size(void)
{
    return (size_t)EK_ALIGN_UP(sizeof(ek_heap_t), tlsf_align_size());
}

static inline int _heap_auto_fl_max(size_t max_bytes)
{
    for (int fl = TLSF_FL_INDEX_MAX_MIN; fl <= TLSF_FL_INDEX_MAX_MAX; ++fl)
    {
        if (((size_t)1U << fl) >= max_bytes)
        {
            return fl;
        }
    }
    return 0;
}

static inline int _heap_auto_sl_log2(size_t size)
{
    if (size < (16UL * 1024UL)) return 2;
    if (size < (64UL * 1024UL)) return 3;
    if (size < (256UL * 1024UL)) return 4;
    return 5;
}

static bool _heap_resolve_params(size_t size, const ek_heap_cfg_t *cfg, int *fl_out, int *sl_out)
{
    int fl = 0;
    int sl = 0;

    if (cfg && cfg->fl_index_max)
    {
        fl = (int)cfg->fl_index_max;
    }
    else
    {
        size_t max_pool = size;
        if (cfg && cfg->max_pool_size > max_pool)
        {
            max_pool = cfg->max_pool_size;
        }
        fl = _heap_auto_fl_max(max_pool);
    }

    if (cfg && cfg->sl_index_log2)
    {
        sl = (int)cfg->sl_index_log2;
    }
    else
    {
        sl = _heap_auto_sl_log2(size);
    }

    if (!tlsf_size(fl, sl))
    {
        return false;
    }

    *fl_out = fl;
    *sl_out = sl;
    return true;
}

static bool _pool_region_valid(const void *ptr, size_t size, size_t max_block_size)
{
    const size_t align = tlsf_align_size();
    const size_t pool_overhead = tlsf_pool_overhead();

    if (!ptr || (uintptr_t)ptr % align) return false;
    if (size <= pool_overhead) return false;

    const size_t pool_bytes = (size_t)EK_ALIGN_DOWN(size - pool_overhead, align);
    return (pool_bytes >= tlsf_block_size_min()) && (pool_bytes < max_block_size);
}

static void _walker_unused(void *ptr, size_t size, int used, void *user)
{
    __EK_UNUSED(ptr);

    if (!used)
    {
        size_t *count = (size_t *)user;
        *count += size;
    }
}

static void _walker_used(void *ptr, size_t size, int used, void *user)
{
    __EK_UNUSED(ptr);

    if (used)
    {
        size_t *count = (size_t *)user;
        *count += size;
    }
}

static void _walker_stat(void *ptr, size_t size, int used, void *user)
{
    __EK_UNUSED(ptr);

    heap_status_t *acc = (heap_status_t *)user;
    if (used)
    {
        acc->used += size;
    }
    else
    {
        acc->unused += size;
    }
}

/* ========== 独立堆实例操作 ========== */

size_t ek_heap_min_size(int fl_index_max, int sl_index_log2)
{
    const int fl = fl_index_max ? fl_index_max : TLSF_FL_INDEX_MAX_MIN;
    const int sl = sl_index_log2 ? sl_index_log2 : TLSF_SL_INDEX_COUNT_LOG2_MIN;
    const size_t ctrl_size = tlsf_size(fl, sl);
    if (!ctrl_size) return 0U;

    return _heap_hdr_size() + ctrl_size + tlsf_pool_overhead() + tlsf_block_size_min();
}

ek_heap_t *ek_heap_default(void)
{
    return _heap_valid(&s_default_heap_obj) ? &s_default_heap_obj : NULL;
}

ek_heap_t *ek_heap_create_static_ex(void *buf, size_t size, const ek_heap_cfg_t *cfg)
{
    if (!buf) return ek_err_ptr(-EINVAL);

    const size_t align = tlsf_align_size();
    if (((uintptr_t)buf % alignof(ek_heap_t)) || ((uintptr_t)buf % align))
    {
        return ek_err_ptr(-EINVAL);
    }

    int fl_max = 0;
    int sl_log2 = 0;
    if (!_heap_resolve_params(size, cfg, &fl_max, &sl_log2))
    {
        return ek_err_ptr(-EINVAL);
    }

    const size_t hdr_size = _heap_hdr_size();
    const size_t ctrl_size = tlsf_size(fl_max, sl_log2);
    if ((size <= hdr_size) || ((size - hdr_size) <= ctrl_size))
    {
        return ek_err_ptr(-EINVAL);
    }

    uint8_t *tlsf_mem = (uint8_t *)buf + hdr_size;
    uint8_t *pool_mem = tlsf_mem + ctrl_size;
    const size_t pool_region_bytes = size - hdr_size - ctrl_size;

    if (!_pool_region_valid(pool_mem, pool_region_bytes, tlsf_block_size_max(fl_max)))
    {
        return ek_err_ptr(-EINVAL);
    }

    tlsf_t tlsf = tlsf_create_with_pool(tlsf_mem, size - hdr_size, fl_max, sl_log2);
    if (!tlsf) return ek_err_ptr(-EINVAL);

    ek_heap_t *heap = (ek_heap_t *)buf;
    heap->magic = HEAP_MAGIC;
    heap->tlsf = tlsf;
    heap->total_size = pool_region_bytes;
    return heap;
}

ek_heap_t *ek_heap_create_static(void *buf, size_t size)
{
    return ek_heap_create_static_ex(buf, size, NULL);
}

void ek_heap_destroy(ek_heap_t *heap)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return;

    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        tlsf_destroy(heap->tlsf);
        heap->magic = 0U;
        heap->tlsf = NULL;
        heap->total_size = 0U;
    }
    _heap_unlock(locked);
}

void *ek_heap_alloc(ek_heap_t *heap, size_t size)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return NULL;

    void *ptr = NULL;
    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        ptr = tlsf_malloc(heap->tlsf, size);
    }
    _heap_unlock(locked);
    return ptr;
}

void *ek_heap_calloc(ek_heap_t *heap, size_t nmemb, size_t size)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return NULL;
    if (!nmemb || !size || (nmemb > (SIZE_MAX / size))) return NULL;

    const size_t total = nmemb * size;
    void *ptr = ek_heap_alloc(heap, total);
    if (ptr)
    {
        memset(ptr, 0, total);
    }
    return ptr;
}

void *ek_heap_memalign(ek_heap_t *heap, size_t align, size_t size)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return NULL;
    if (!align || (align & (align - 1U)) || !size) return NULL;

    void *ptr = NULL;
    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        const size_t max_blk = tlsf_block_size_max_of(heap->tlsf);
        if ((align < max_blk) && (size < max_blk))
        {
            ptr = tlsf_memalign(heap->tlsf, align, size);
        }
    }
    _heap_unlock(locked);
    return ptr;
}

void *ek_heap_realloc(ek_heap_t *heap, void *ptr, size_t size)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return NULL;

    void *new_ptr = NULL;
    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        new_ptr = tlsf_realloc(heap->tlsf, ptr, size);
    }
    _heap_unlock(locked);
    return new_ptr;
}

void ek_heap_free(ek_heap_t *heap, void *ptr)
{
    if (!ptr || _heap_in_isr() || !_heap_valid(heap)) return;

    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        tlsf_free(heap->tlsf, ptr);
    }
    _heap_unlock(locked);
}

pool_t ek_heap_pool_add(ek_heap_t *heap, void *ptr, size_t size)
{
    if (_heap_in_isr() || !_heap_valid(heap) || !ptr) return NULL;

    pool_t pool = NULL;
    bool locked = _heap_lock();
    if (_heap_valid(heap) && _pool_region_valid(ptr, size, tlsf_block_size_max_of(heap->tlsf)))
    {
        pool = tlsf_add_pool(heap->tlsf, ptr, size);
    }
    _heap_unlock(locked);
    return pool;
}

void ek_heap_pool_remove(ek_heap_t *heap, pool_t pool)
{
    if (_heap_in_isr() || !_heap_valid(heap) || !pool) return;

    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        tlsf_remove_pool(heap->tlsf, pool);
    }
    _heap_unlock(locked);
}

size_t ek_heap_get_total_size(const ek_heap_t *heap)
{
    if (!_heap_valid(heap)) return 0U;
    return heap->total_size;
}

size_t ek_heap_get_unused(const ek_heap_t *heap)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return 0U;

    size_t unused = 0U;
    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        pool_t pool = tlsf_get_pool(heap->tlsf);
        tlsf_walk_pool(pool, _walker_unused, &unused);
    }
    _heap_unlock(locked);
    return unused;
}

size_t ek_heap_get_used(const ek_heap_t *heap)
{
    if (_heap_in_isr() || !_heap_valid(heap)) return 0U;

    size_t used = 0U;
    bool locked = _heap_lock();
    if (_heap_valid(heap))
    {
        pool_t pool = tlsf_get_pool(heap->tlsf);
        tlsf_walk_pool(pool, _walker_used, &used);
    }
    _heap_unlock(locked);
    return used;
}

int ek_heap_get_stat(const ek_heap_t *heap, ek_heap_stat_t *stat)
{
    if (!_heap_valid(heap)) return -ENOENT;
    if (!stat) return -EINVAL;
    if (_heap_in_isr()) return -EPERM;

    int err = 0;
    heap_status_t acc = { 0U, 0U };
    size_t total = 0U;

    bool locked = _heap_lock();
    if (!_heap_valid(heap))
    {
        err = -ENOENT;
    }
    else
    {
        total = heap->total_size;
        pool_t pool = tlsf_get_pool(heap->tlsf);
        tlsf_walk_pool(pool, _walker_stat, &acc);
    }
    _heap_unlock(locked);

    if (!err)
    {
        stat->total = total;
        stat->used = acc.used;
        stat->unused = acc.unused;
    }
    return err;
}

/* ========== 默认堆操作 ========== */

void ek_heap_init(void)
{
    int fl_max = 0;
    int sl_log2 = 0;
    while (!_heap_resolve_params(EKCFG_HEAP_SIZE, NULL, &fl_max, &sl_log2));

    tlsf_t tlsf = tlsf_create_with_pool(s_default_heap, EKCFG_HEAP_SIZE, fl_max, sl_log2);
    while (!tlsf);

    s_default_heap_obj.magic = HEAP_MAGIC;
    s_default_heap_obj.tlsf = tlsf;
    s_default_heap_obj.total_size = EKCFG_HEAP_SIZE - tlsf_size_of(tlsf);
}

EK_EXPORT_CORE(ek_heap_init, EK_EXPORT_ORDER_CORE_HEAP);

void ek_heap_destory(void)
{
    ek_heap_destroy(&s_default_heap_obj);
}

size_t ek_heap_total_size(void)
{
    if (_heap_valid(&s_default_heap_obj))
    {
        return s_default_heap_obj.total_size;
    }

    int fl_max = 0;
    int sl_log2 = 0;
    if (!_heap_resolve_params(EKCFG_HEAP_SIZE, NULL, &fl_max, &sl_log2))
    {
        return 0U;
    }
    const size_t ctrl_size = tlsf_size(fl_max, sl_log2);
    return (EKCFG_HEAP_SIZE > ctrl_size) ? (EKCFG_HEAP_SIZE - ctrl_size) : 0U;
}

pool_t ek_heap_add_pool(void *ptr, size_t size)
{
    return ek_heap_pool_add(&s_default_heap_obj, ptr, size);
}

void ek_heap_remove_pool(pool_t pool)
{
    ek_heap_pool_remove(&s_default_heap_obj, pool);
}

size_t ek_heap_unused(void)
{
    return ek_heap_get_unused(&s_default_heap_obj);
}

size_t ek_heap_used(void)
{
    return ek_heap_get_used(&s_default_heap_obj);
}

/* ========== 内存池信息查询 ========== */

size_t ek_pool_total_size(pool_t pool)
{
    if (!pool || _heap_in_isr()) return 0U;

    heap_status_t acc = { 0U, 0U };
    bool locked = _heap_lock();
    tlsf_walk_pool(pool, _walker_stat, &acc);
    _heap_unlock(locked);
    return acc.unused + acc.used;
}

size_t ek_pool_unused(pool_t pool)
{
    if (!pool || _heap_in_isr()) return 0U;

    size_t unused = 0U;
    bool locked = _heap_lock();
    tlsf_walk_pool(pool, _walker_unused, &unused);
    _heap_unlock(locked);
    return unused;
}

size_t ek_pool_used(pool_t pool)
{
    if (!pool || _heap_in_isr()) return 0U;

    size_t used = 0U;
    bool locked = _heap_lock();
    tlsf_walk_pool(pool, _walker_used, &used);
    _heap_unlock(locked);
    return used;
}

/* ========== 弱函数实现 ========== */

__EK_WEAK void *ek_malloc(size_t size)
{
    return ek_heap_alloc(&s_default_heap_obj, size);
}

__EK_WEAK void *ek_realloc(void *ptr, size_t size)
{
    return ek_heap_realloc(&s_default_heap_obj, ptr, size);
}

__EK_WEAK void ek_free(void *ptr)
{
    ek_heap_free(&s_default_heap_obj, ptr);
}

#endif /* EKCFG_HEAP_TLSF */
