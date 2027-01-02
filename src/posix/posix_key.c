/**
 * @file posix_key.c
 * @brief POSIX 线程特有数据 (TSD: pthread_key_*) 与线程退出析构实现
 * @author N1netyNine99
 */

#include "posix_priv.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1)

#    include <string.h>
#    include <pthread.h>
#    include "ek/mem/heap.h"

#    if EKCFG_POSIX_PTHREAD_KEYS_MAX > 0

#        define KEY_SLOT_MASK      (0xFFU)
#        define KEY_MAKE(gen, idx) ((((uint32_t)(gen)) << 8U) | ((uint32_t)(idx) & KEY_SLOT_MASK))
#        define KEY_SLOT(k)        ((uint32_t)(k) & KEY_SLOT_MASK)
#        define KEY_GEN(k)         ((uint16_t)(((uint32_t)(k)) >> 8U))

typedef struct
{
    bool used;
    uint16_t gen;
    void (*destructor)(void *);
} posix_key_entry_t;

typedef struct
{
    void *val;
    uint16_t gen;
} posix_tsd_slot_t;

typedef struct
{
    posix_tsd_slot_t slots[EKCFG_POSIX_PTHREAD_KEYS_MAX];
} posix_tsd_t;

static posix_key_entry_t s_keys[EKCFG_POSIX_PTHREAD_KEYS_MAX];
static _Thread_local posix_tsd_t *s_cur_tsd;
static _Thread_local bool s_tsd_destroying;

static inline bool _key_valid_locked(pthread_key_t key, uint32_t *out_slot, uint16_t *out_gen)
{
    uint32_t slot = KEY_SLOT(key);
    uint16_t gen = KEY_GEN(key);

    if ((slot >= (uint32_t)EKCFG_POSIX_PTHREAD_KEYS_MAX) || !gen) return false;
    if (!s_keys[slot].used || (s_keys[slot].gen != gen)) return false;

    if (out_slot) *out_slot = slot;
    if (out_gen) *out_gen = gen;
    return true;
}

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
{
    if (!key) return EINVAL;

    uint32_t flags = ek_os_kernel_spin_lock();
    for (uint32_t i = 0U; i < (uint32_t)EKCFG_POSIX_PTHREAD_KEYS_MAX; i++)
    {
        if (!s_keys[i].used)
        {
            s_keys[i].used = true;
            if (++s_keys[i].gen == 0U) s_keys[i].gen = 1U;
            s_keys[i].destructor = destructor;
            *key = KEY_MAKE(s_keys[i].gen, i);
            ek_os_kernel_spin_unlock(flags);
            return 0;
        }
    }
    ek_os_kernel_spin_unlock(flags);
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    uint32_t slot = 0U;
    if (!_key_valid_locked(key, &slot, NULL))
    {
        ek_os_kernel_spin_unlock(flags);
        return EINVAL;
    }

    s_keys[slot].used = false;
    s_keys[slot].destructor = NULL;
    ek_os_kernel_spin_unlock(flags);
    return 0;
}

void *pthread_getspecific(pthread_key_t key)
{
    uint32_t slot = KEY_SLOT(key);
    uint16_t gen = KEY_GEN(key);
    if ((slot >= (uint32_t)EKCFG_POSIX_PTHREAD_KEYS_MAX) || !gen) return NULL;

    posix_tsd_t *tsd = s_cur_tsd;
    if (!tsd) return NULL;
    if (tsd->slots[slot].gen != gen) return NULL;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool ok = s_keys[slot].used && (s_keys[slot].gen == gen);
    ek_os_kernel_spin_unlock(flags);
    if (!ok) return NULL;

    return tsd->slots[slot].val;
}

int pthread_setspecific(pthread_key_t key, const void *value)
{
    uint32_t slot = 0U;
    uint16_t gen = 0U;

    uint32_t flags = ek_os_kernel_spin_lock();
    bool ok = _key_valid_locked(key, &slot, &gen);
    ek_os_kernel_spin_unlock(flags);
    if (!ok) return EINVAL;

    posix_tsd_t *tsd = s_cur_tsd;
    if (!tsd)
    {
        if (!value) return 0;

        tsd = (posix_tsd_t *)ek_malloc(sizeof(*tsd));
        if (!tsd) return ENOMEM;
        memset(tsd, 0, sizeof(*tsd));
        s_cur_tsd = tsd;
    }

    tsd->slots[slot].val = (void *)(uintptr_t)value;
    tsd->slots[slot].gen = gen;
    return 0;
}

void os_thread_on_exit_hook(void)
{
    if (s_tsd_destroying) return;

    posix_tsd_t *tsd = s_cur_tsd;
    if (!tsd) return;

    s_tsd_destroying = true;

    for (int iter = 0; iter < PTHREAD_DESTRUCTOR_ITERATIONS; iter++)
    {
        bool any = false;
        for (uint32_t i = 0U; i < (uint32_t)EKCFG_POSIX_PTHREAD_KEYS_MAX; i++)
        {
            void *val = tsd->slots[i].val;
            if (!val) continue;

            uint16_t gen = tsd->slots[i].gen;
            tsd->slots[i].val = NULL;

            void (*dtor)(void *) = NULL;
            uint32_t flags = ek_os_kernel_spin_lock();
            if (s_keys[i].used && (s_keys[i].gen == gen))
            {
                dtor = s_keys[i].destructor;
            }
            ek_os_kernel_spin_unlock(flags);

            if (dtor)
            {
                any = true;
                dtor(val);
            }
        }
        if (!any) break;
    }

    s_cur_tsd = NULL;
    ek_free(tsd);
}

#    else /* EKCFG_POSIX_PTHREAD_KEYS_MAX == 0 */

int pthread_key_create(pthread_key_t *key, void (*destructor)(void *))
{
    __EK_UNUSED(key);
    __EK_UNUSED(destructor);
    return EAGAIN;
}

int pthread_key_delete(pthread_key_t key)
{
    __EK_UNUSED(key);
    return EINVAL;
}

void *pthread_getspecific(pthread_key_t key)
{
    __EK_UNUSED(key);
    return NULL;
}

int pthread_setspecific(pthread_key_t key, const void *value)
{
    __EK_UNUSED(key);
    __EK_UNUSED(value);
    return EINVAL;
}

#    endif /* EKCFG_POSIX_PTHREAD_KEYS_MAX > 0 */

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_PTHREAD == 1) */
