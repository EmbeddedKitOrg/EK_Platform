/**
 * @file static_alloc.c
 * @brief 静态对象自动注册与初始化实现
 * @author N1netyNine99
 */

#include "ek/mem/static_alloc.h"

#if EKCFG_STATIC_ALLOC == 1
#    include "ek/core/err.h"
#    include "ek/core/export.h"
#    if EKCFG_LOG == 1
#        include "ek/core/log.h"
EK_LOG_MODULE(__FILE_NAME__, EK_LOG_LEVEL_ERROR);
#    endif

extern const ek_static_alloc_item_t _ek_static_alloc_start;
extern const ek_static_alloc_item_t _ek_static_alloc_end;

static int s_static_alloc_error;
#    if EKCFG_LOG == 1
static const char *s_static_alloc_failed_name;
static size_t s_static_alloc_failed_count;
#    endif

void ek_static_alloc_init(void)
{
    const ek_static_alloc_item_t *start = &_ek_static_alloc_start;
    const ek_static_alloc_item_t *end = &_ek_static_alloc_end;
    const size_t count = (size_t)(end - start);

    s_static_alloc_error = 0;
#    if EKCFG_LOG == 1
    s_static_alloc_failed_name = NULL;
    s_static_alloc_failed_count = 0U;
#    endif

    for (size_t i = 0; i < count; i++)
    {
        if (start[i].fn == NULL) continue;
        const int err = start[i].fn();
        if (err < 0)
        {
            if (s_static_alloc_error == 0) s_static_alloc_error = err;
#    if EKCFG_LOG == 1
            if (s_static_alloc_failed_name == NULL) s_static_alloc_failed_name = start[i].name;
            s_static_alloc_failed_count++;
#        if EKCFG_EXPORT == 0
            EK_LOG_ERROR("static allocation init failed: %s: %s (%d)", start[i].name, ek_errname(err), err);
#        endif
#    endif
        }
    }
}

EK_EXPORT_CORE(ek_static_alloc_init, EK_EXPORT_ORDER_CORE_STATIC_ALLOC);

#    if EKCFG_EXPORT == 1 && EKCFG_LOG == 1
static void _ek_static_alloc_report(void)
{
    if (s_static_alloc_error != 0)
    {
        EK_LOG_ERROR("static allocation init failed (%u error(s), first: %s: %s (%d))",
                     (unsigned)s_static_alloc_failed_count,
                     s_static_alloc_failed_name ? s_static_alloc_failed_name : "unknown",
                     ek_errname(s_static_alloc_error),
                     s_static_alloc_error);
    }
}

EK_EXPORT_SERVICE(_ek_static_alloc_report, EK_EXPORT_ORDER_SERVICE_STATIC_ALLOC_REPORT);
#    endif

int ek_static_alloc_get_init_error(void)
{
    return s_static_alloc_error;
}

#endif /* EKCFG_STATIC_ALLOC == 1 */
