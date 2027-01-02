/**
 * @file picolibc_port.c
 * @brief picolibc 适配层
 * @author N1netyNine99
 *
 * 统一 picolibc 与 ek_utils 的内存分配器和字符输出：
 * - A (EKCFG_HEAP_TLSF=1): picolibc 的 malloc/free/realloc → ek_malloc/ek_free/ek_realloc (TLSF)
 * - B (EKCFG_HEAP_TLSF=0): ek_malloc/ek_free/ek_realloc → picolibc 的 malloc/free/realloc
 * - stdin/stdout/stderr → ek_io_getc / ek_io_putc（由 VFS fd 0/1/2 或 ek_io_ops_t 承载）
 */

#include "ek/conf_internal.h"

#if EKCFG_PICOLIBC == 1

#    include <picolibc.h>
#    ifdef __THREAD_LOCAL_STORAGE
#        include <picotls.h>
#    endif

#    include "ek/mem/heap.h"
#    include "ek/core/io.h"

#    ifdef __THREAD_LOCAL_STORAGE
extern char __tls_base[];

#        if defined(__arm__) || defined(__thumb__)
/*
 * 兼容编译期开启了 --disable-tls 的 arm-none-eabi-gcc（例如部分 Linux 发行版自带工具链）：
 * 用户侧代码引用 <errno.h> 时会生成对 __emutls_v.errno 的符号依赖，而预编译 picolibc 内部
 * 通过 __aeabi_read_tp + R_ARM_TLS_LE32(errno) 访问原生 .tbss 段。
 * - EKCFG_OS_TLS=1 时：由内核 tls.c 接管 __emutls_get_address 并按线程动态桥接，
 *   在原生支持 ELF TLS 的工具链下不会被引用，由 --gc-sections 自动裁剪；
 * - EKCFG_OS_TLS=0 或裸机时：在 _ek_clib_tls_boot_init() 中预先将 loc.ptr 指向启动期原生
 *   errno，使 libgcc 单线程 __emutls_get_address 零堆分配并直接与 picolibc 共享同一 errno。
 */
typedef unsigned int _ek_emutls_word_t __attribute__((mode(word)));

struct _ek_emutls_obj
{
    _ek_emutls_word_t size;
    _ek_emutls_word_t align;
    union
    {
        uintptr_t offset;
        void *ptr;
    } loc;
    void *templ;
};

__EK_WEAK struct _ek_emutls_obj _ek_emutls_v_errno __asm__("__emutls_v.errno") = {
    .size = sizeof(int),
    .align = alignof(int),
    .loc = { .offset = 0U },
    .templ = NULL,
};

extern void *__aeabi_read_tp(void);

void *_ek_picolibc_errno_tp_addr(void)
{
    char *tp = (char *)__aeabi_read_tp();
    int off;
    __EK_ASM("ldr %0, 1f\n\t"
             "b 2f\n\t"
             ".align 2\n"
             "1: .word errno(tpoff)\n"
             "2:" : "=r"(off));
    return tp + off;
}
#        endif /* __arm__ || __thumb__ */

void _ek_clib_tls_boot_init(void)
{
    if (_tls_size())
    {
        _init_tls(__tls_base);
        _set_tls(__tls_base);
#        if (!defined(EKCFG_OS_TLS) || (EKCFG_OS_TLS != 1)) && (defined(__arm__) || defined(__thumb__))
        _ek_emutls_v_errno.loc.ptr = _ek_picolibc_errno_tp_addr();
#        endif
    }
}
#    endif /* __THREAD_LOCAL_STORAGE */

#    if EKCFG_HEAP_TLSF == 1

void *malloc(size_t size)
{
    return ek_malloc(size);
}

void free(void *ptr)
{
    ek_free(ptr);
}

void *realloc(void *ptr, size_t size)
{
    return ek_realloc(ptr, size);
}

#    else /* EKCFG_HEAP_TLSF == 0 */

void *ek_malloc(size_t size)
{
    return malloc(size);
}

void ek_free(void *ptr)
{
    free(ptr);
}

void *ek_realloc(void *ptr, size_t size)
{
    return realloc(ptr, size);
}

#    endif /* EKCFG_HEAP_TLSF */

static int _ek_picolibc_stdin_getc(FILE *file)
{
    __EK_UNUSED(file);
    int ch = ek_io_getc(EK_IO_STDIN);
    return (ch >= 0) ? ch : _FDEV_EOF;
}

static int _ek_picolibc_stdout_putc(char ch, FILE *file)
{
    __EK_UNUSED(file);
    return (ek_io_putc(EK_IO_STDOUT, (unsigned char)ch) >= 0) ? (unsigned char)ch : _FDEV_EOF;
}

static int _ek_picolibc_stderr_putc(char ch, FILE *file)
{
    __EK_UNUSED(file);
    return (ek_io_putc(EK_IO_STDERR, (unsigned char)ch) >= 0) ? (unsigned char)ch : _FDEV_EOF;
}

static FILE __stdin = FDEV_SETUP_STREAM(NULL, _ek_picolibc_stdin_getc, NULL, _FDEV_SETUP_READ);
static FILE __stdout = FDEV_SETUP_STREAM(_ek_picolibc_stdout_putc, NULL, NULL, _FDEV_SETUP_WRITE);
static FILE __stderr = FDEV_SETUP_STREAM(_ek_picolibc_stderr_putc, NULL, NULL, _FDEV_SETUP_WRITE);

FILE *const stdin = &__stdin;
FILE *const stdout = &__stdout;
FILE *const stderr = &__stderr;

__EK_WEAK void _exit(int status)
{
    __EK_UNUSED(status);
    while (1)
    {
    }
}

#endif /* EKCFG_PICOLIBC */
