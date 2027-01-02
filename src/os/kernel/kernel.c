/**
 * @file kernel.c
 * @brief RTOS 内核启动引导、空闲线程、栈溢出检测与系统查询接口
 * @author N1netyNine99
 */

#include "ek/os/kernel.h"

#if EKCFG_OS == 1

#    include "os_priv.h"
#    include "ek/core/def.h"
#    include "ek/core/assert.h"

#    if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0

__EK_WEAK void ek_os_kernel_stackoverflow_hook(int tid, const char *name)
{
    __EK_UNUSED(tid);
    __EK_UNUSED(name);

    // 处于 PendSV 关中断上下文（MSP 栈），兜底 abort 确保断言关闭时也能停机
    ek_assert(0 && "stack overflow");
    abort();
}

void kernel_stackoverflow_check(os_thread_t *thrd)
{
    if (!thrd || !thrd->stack.base || !thrd->stack.size) return;

    uintptr_t base = (uintptr_t)thrd->stack.base;
    uintptr_t top = base + thrd->stack.size;
    uintptr_t sp = thrd->arch.sp;

    // 级别 1 与级别 2 通用：边界指针与对齐检查
    if (sp < base || sp > top || (sp & 0x3U))
    {
        ek_os_kernel_stackoverflow_hook(thrd->tid, thrd->name);
        return;
    }

#        if EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK == 2
    // 级别 2：检查栈底 16 字节魔数哨兵，捕获切出前已返回的瞬时溢栈
    const uint32_t *guard = (const uint32_t *)EK_ALIGN_UP(base, sizeof(uint32_t));
    size_t max_words = (top > (uintptr_t)guard) ? ((top - (uintptr_t)guard) / sizeof(uint32_t)) : 0U;
    size_t n = EK_MIN((size_t)EK_OS_STACK_GUARD_WORDS, max_words);

    for (size_t i = 0U; i < n; i++)
    {
        if (guard[i] != EK_OS_STACK_MAGIC_WORD)
        {
            ek_os_kernel_stackoverflow_hook(thrd->tid, thrd->name);
            return;
        }
    }

    // 切出瞬间 O(1) 刷新当前栈深记录，完整峰值由查询 API 按需扫栈得出
    size_t used = (size_t)(top - sp);
    if (used > thrd->debug.high_water_mark)
    {
        thrd->debug.high_water_mark = used;
    }
#        endif
}
#    endif /* EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK > 0 */

#    if EKCFG_OS_KERNEL_STATS == 1
uint64_t g_switch_time;
uint64_t g_stats_start_time;

void kernel_thread_time(os_thread_t *thrd)
{
    if (!thrd) return;

    uint64_t now = os_timeout_now();

    if (now > g_switch_time)
    {
        thrd->debug.run_time += now - g_switch_time;
    }

    g_switch_time = now;
}
#    endif

__EK_WEAK void ek_os_kernel_idle_hook(void)
{
}

static void *_idle_thread(void *arg)
{
    __EK_UNUSED(arg);
    for (;;)
    {
        os_thread_reap_detached();
        ek_os_kernel_idle_hook();
        ek_arch_idle();
    }

    __builtin_unreachable();
}

static uint8_t s_idle_stack[EK_ALIGN_UP(EKCFG_OS_IDLE_THREAD_STACK, 8) + EK_OS_THREAD_TCB_SIZE] __EK_ALIGNED(8);

__EK_NO_RETURN void ek_os_kernel_start(const ek_os_timer_ops_t *ops)
{
    if (!ops || !ops->now || !ops->set_timeout) abort();

    os_timeout_init(ops);
    os_sched_init();

#    if EKCFG_OS_ISR_WORKQ == 1
    if (kernel_isr_workq_init() < 0) abort();
#    endif

    int tid = ek_os_thread_create_static(
        "kernel idle", _idle_thread, NULL, EKCFG_OS_THREAD_MIN_PRIO, s_idle_stack, sizeof(s_idle_stack));

    if (tid > 0)
    {
        uint32_t flags = ek_os_kernel_spin_lock();
        os_thread_set_idle(os_thread_lookup_locked(tid));
        os_sched_start_first_locked();
        ek_os_kernel_spin_unlock(flags);
        ek_arch_sched_start();

        __builtin_unreachable();
    }

    abort();
}

bool ek_os_kernel_is_running(void)
{
    return os_sched_current_thread() != NULL;
}

uint64_t ek_os_kernel_time(void)
{
    return os_timeout_now();
}

void ek_os_kernel_announce_isr(void)
{
    os_timeout_announce_isr();
}

int ek_os_kernel_current_tid(void)
{
    const os_thread_t *cur = os_sched_current_thread();
    return cur ? cur->tid : -ESRCH;
}

const char *ek_os_kernel_thread_name(int tid)
{
    uint32_t flags = ek_os_kernel_spin_lock();
    const os_thread_t *thrd = os_thread_lookup_locked(tid);
    const char *name = thrd ? thrd->name : NULL;
    ek_os_kernel_spin_unlock(flags);
    return name;
}

#endif /* EKCFG_OS == 1 */
