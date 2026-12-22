/**
 * @file arena.c
 * @brief 线性区域分配器实现
 * @author N1netyNine99
 */

#include "ek/mem/arena.h"

#if EKCFG_ARENA == 1

#    define ARENA_MAGIC 0x41524E41UL /* "ARNA" */

static inline bool _arena_valid(const ek_arena_t *arena)
{
    return arena && (arena->magic == ARENA_MAGIC) && arena->buf;
}

int ek_arena_create(ek_arena_t *arena, void *buf, size_t size)
{
    if (!arena || !buf || !size) return -EINVAL;

    arena->magic = ARENA_MAGIC;
    arena->size = size;
    arena->offset = 0U;
    arena->peak = 0U;
    arena->buf = (uint8_t *)buf;

    return 0;
}

void ek_arena_destroy(ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return;

    arena->magic = 0U;
    arena->size = 0U;
    arena->offset = 0U;
    arena->peak = 0U;
    arena->buf = NULL;
}

void *ek_arena_alloc_aligned(ek_arena_t *arena, size_t align, size_t size)
{
    if (!_arena_valid(arena)) return NULL;
    if (!size || !align || (align & (align - 1U))) return NULL;

    uintptr_t cur = (uintptr_t)arena->buf + arena->offset;
    if (cur > (UINTPTR_MAX - (align - 1U))) return NULL;

    uintptr_t aligned = EK_ALIGN_UP(cur, align);
    size_t pad = (size_t)(aligned - cur);
    size_t remain = arena->size - arena->offset;

    if ((pad > remain) || (size > (remain - pad))) return NULL;

    arena->offset += pad + size;
    if (arena->offset > arena->peak) arena->peak = arena->offset;

    return (void *)aligned;
}

void *ek_arena_alloc(ek_arena_t *arena, size_t size)
{
    return ek_arena_alloc_aligned(arena, alignof(max_align_t), size);
}

void *ek_arena_calloc(ek_arena_t *arena, size_t nmemb, size_t size)
{
    if (!nmemb || !size || (nmemb > (SIZE_MAX / size))) return NULL;

    const size_t total = nmemb * size;
    void *ptr = ek_arena_alloc(arena, total);
    if (ptr) memset(ptr, 0, total);

    return ptr;
}

void ek_arena_reset(ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return;
    arena->offset = 0U;
}

ek_arena_mark_t ek_arena_mark(const ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return 0U;
    return arena->offset;
}

void ek_arena_rewind(ek_arena_t *arena, ek_arena_mark_t mark)
{
    if (!_arena_valid(arena)) return;
    if (mark <= arena->offset) arena->offset = mark;
}

size_t ek_arena_total(const ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return 0U;
    return arena->size;
}

size_t ek_arena_used(const ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return 0U;
    return arena->offset;
}

size_t ek_arena_unused(const ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return 0U;
    return arena->size - arena->offset;
}

size_t ek_arena_peak(const ek_arena_t *arena)
{
    if (!_arena_valid(arena)) return 0U;
    return arena->peak;
}

#endif /* EKCFG_ARENA == 1 */
