/**
 * @file tls.c
 * @brief RTOS 线程局部存储（原生 ELF TLS 块管理与 GCC emutls 多线程隔离）
 * @author N1netyNine99
 */

#include "ek/conf_internal.h"

#if (EKCFG_OS == 1) && (EKCFG_OS_TLS == 1)

#    include "os_priv.h"
#    include "ek/core/arch.h"
#    include "ek/core/def.h"
#    include "ek/mem/heap.h"

#    if EKCFG_PICOLIBC == 1
#        include <picolibc.h>
#        ifdef __THREAD_LOCAL_STORAGE
#            include <picotls.h>
#        endif
#    endif

/* ========================================================================
 * 原生 ELF TLS（.tdata / .tbss + picolibc _init_tls / _set_tls）
 * ======================================================================== */

size_t os_tls_block_size(void)
{
#    if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE)
    return _tls_size();
#    else
    return 0U;
#    endif
}

size_t os_tls_block_align(void)
{
#    if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE)
    size_t align = _tls_align();
    if (align < 8U) return 8U;

    if (align & (align - 1U))
    {
        size_t p = 8U;
        while ((p < align) && (p <= (SIZE_MAX >> 1U)))
        {
            p <<= 1U;
        }
        align = p;
    }
    return align;
#    else
    return 8U;
#    endif
}

void os_tls_init_block(void *tls_block)
{
    if (!tls_block) return;

#    if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE)
    _init_tls(tls_block);
#    endif
}

void os_tls_switch(void *tls_block)
{
#    if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE)
    if (tls_block)
    {
        _set_tls(tls_block);
    }
#    else
    __EK_UNUSED(tls_block);
#    endif
}

/* ========================================================================
 * GCC emutls 多线程接管与回收（兼容编译期 --disable-tls 的交叉工具链）
 * ======================================================================== */

typedef struct
{
    size_t cap; /**< data 数组槽位容量 */
    void *data[]; /**< 各 emutls 变量对齐后的线程私有地址；((void **)p)[-1] 保存原始堆指针 */
} os_emutls_arr_t;

void os_tls_cleanup(void *emutls_ptr)
{
    os_emutls_arr_t *arr = (os_emutls_arr_t *)emutls_ptr;
    if (!arr) return;

    for (size_t i = 0U; i < arr->cap; i++)
    {
        void *p = arr->data[i];
        if (p) ek_free(((void **)p)[-1]);
    }
    ek_free(arr);
}

#    if !defined(__linux__) && !defined(_WIN32) && !defined(__APPLE__)

typedef unsigned int ek_emutls_word_t __attribute__((mode(word)));

struct __emutls_object
{
    ek_emutls_word_t size;
    ek_emutls_word_t align;
    union
    {
        uintptr_t offset;
        void *ptr;
    } loc;
    void *templ;
};

#        if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE) && (defined(__arm__) || defined(__thumb__))
extern struct __emutls_object _ek_emutls_v_errno __asm__("__emutls_v.errno");
extern void *_ek_picolibc_errno_tp_addr(void);
#        endif

static uintptr_t s_emutls_num_objs;
static os_emutls_arr_t *s_boot_emutls;

static void *_emutls_alloc_obj(const struct __emutls_object *obj)
{
    size_t size = obj->size ? (size_t)obj->size : 1U;
    size_t align = obj->align;
    if (align < sizeof(void *)) align = sizeof(void *);

    if (align & (align - 1U))
    {
        size_t p = sizeof(void *);
        while ((p < align) && (p <= (SIZE_MAX >> 1U)))
        {
            p <<= 1U;
        }
        align = p;
    }

    size_t hdr_plus_pad = sizeof(void *) + align - 1U;
    if (size > (SIZE_MAX - hdr_plus_pad)) return NULL;

    void *raw = ek_malloc(size + hdr_plus_pad);
    if (!raw) return NULL;

    uintptr_t aligned = EK_ALIGN_UP((uintptr_t)raw + sizeof(void *), align);
    ((void **)aligned)[-1] = raw;

    if (obj->templ) memcpy((void *)aligned, obj->templ, size);
    else memset((void *)aligned, 0, size);

    return (void *)aligned;
}

void *__emutls_get_address(void *ptr)
{
    struct __emutls_object *obj = (struct __emutls_object *)ptr;
    if (!obj) abort();

#        if (EKCFG_PICOLIBC == 1) && defined(__THREAD_LOCAL_STORAGE) && (defined(__arm__) || defined(__thumb__))
    // 将用户侧 emutls errno 直接桥接至当前线程原生 TLS 块中的 picolibc errno
    if (obj == &_ek_emutls_v_errno)
    {
        return _ek_picolibc_errno_tp_addr();
    }
#        endif

    uintptr_t idx = __atomic_load_n(&obj->loc.offset, __ATOMIC_ACQUIRE);
    if (!idx)
    {
        uint32_t flags = ek_os_kernel_spin_lock();
        idx = obj->loc.offset;
        if (!idx)
        {
            idx = ++s_emutls_num_objs;
            __atomic_store_n(&obj->loc.offset, idx, __ATOMIC_RELEASE);
        }
        ek_os_kernel_spin_unlock(flags);
    }

    os_thread_t *cur = os_sched_current_thread();
    bool in_isr = ek_arch_in_isr();
    os_emutls_arr_t **arr_slot = (!cur || in_isr) ? &s_boot_emutls : (os_emutls_arr_t **)&cur->emutls;

    os_emutls_arr_t *arr = *arr_slot;
    if (arr && (idx <= arr->cap))
    {
        void *ret = arr->data[idx - 1U];
        if (ret) return ret;
    }

    if (in_isr) abort();

    bool locked = cur && (ek_os_kernel_sched_lock() > 0);
    arr = *arr_slot;

    if (!arr || (idx > arr->cap))
    {
        size_t old_cap = arr ? arr->cap : 0U;
        size_t new_cap = old_cap ? (old_cap * 2U) : 4U;
        if (new_cap < idx) new_cap = idx;

        if (new_cap > ((SIZE_MAX - sizeof(os_emutls_arr_t)) / sizeof(void *)))
        {
            if (locked) ek_os_kernel_sched_unlock();
            abort();
        }

        size_t bytes = sizeof(os_emutls_arr_t) + new_cap * sizeof(void *);
        os_emutls_arr_t *new_arr = (os_emutls_arr_t *)(arr ? ek_realloc(arr, bytes) : ek_malloc(bytes));
        if (!new_arr)
        {
            if (locked) ek_os_kernel_sched_unlock();
            abort();
        }

        memset(&new_arr->data[old_cap], 0, (new_cap - old_cap) * sizeof(void *));
        new_arr->cap = new_cap;
        *arr_slot = new_arr;
        arr = new_arr;
    }

    void *ret = arr->data[idx - 1U];
    if (!ret)
    {
        ret = _emutls_alloc_obj(obj);
        if (!ret)
        {
            if (locked) ek_os_kernel_sched_unlock();
            abort();
        }
        arr->data[idx - 1U] = ret;
    }

    if (locked) ek_os_kernel_sched_unlock();
    return ret;
}

void __emutls_register_common(void *ptr, ek_emutls_word_t size, ek_emutls_word_t align, void *templ)
{
    struct __emutls_object *obj = (struct __emutls_object *)ptr;
    if (!obj) return;

    if (obj->size < size)
    {
        obj->size = size;
        obj->templ = NULL;
    }

    if (obj->align < align) obj->align = align;

    if (templ && (size == obj->size)) obj->templ = templ;
}

#    endif /* !__linux__ && !_WIN32 && !__APPLE__ */

#endif /* (EKCFG_OS == 1) && (EKCFG_OS_TLS == 1) */
