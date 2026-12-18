/**
 * @file err.c
 * @brief 紧凑错误名查询表实现（类似 Linux lib/errname.c）
 * @author N1netyNine99
 */

#include "ek/core/err.h"

#if EKCFG_ERR_NAME == 1

typedef struct
{
    const char *name;
    uint16_t code;
} ek_err_entry_t;

#    define _EK_ERR_ENTRY(e) { "-" #e, (uint16_t)(e) }

static const ek_err_entry_t s_err_table[] = {
#    ifdef EPERM
    _EK_ERR_ENTRY(EPERM),
#    endif
#    ifdef ENOENT
    _EK_ERR_ENTRY(ENOENT),
#    endif
#    ifdef ESRCH
    _EK_ERR_ENTRY(ESRCH),
#    endif
#    ifdef EINTR
    _EK_ERR_ENTRY(EINTR),
#    endif
#    ifdef EIO
    _EK_ERR_ENTRY(EIO),
#    endif
#    ifdef ENXIO
    _EK_ERR_ENTRY(ENXIO),
#    endif
#    ifdef EBADF
    _EK_ERR_ENTRY(EBADF),
#    endif
#    ifdef EAGAIN
    _EK_ERR_ENTRY(EAGAIN),
#    endif
#    ifdef ENOMEM
    _EK_ERR_ENTRY(ENOMEM),
#    endif
#    ifdef EACCES
    _EK_ERR_ENTRY(EACCES),
#    endif
#    ifdef EFAULT
    _EK_ERR_ENTRY(EFAULT),
#    endif
#    ifdef EBUSY
    _EK_ERR_ENTRY(EBUSY),
#    endif
#    ifdef EEXIST
    _EK_ERR_ENTRY(EEXIST),
#    endif
#    ifdef ENODEV
    _EK_ERR_ENTRY(ENODEV),
#    endif
#    ifdef ENOTDIR
    _EK_ERR_ENTRY(ENOTDIR),
#    endif
#    ifdef EISDIR
    _EK_ERR_ENTRY(EISDIR),
#    endif
#    ifdef EINVAL
    _EK_ERR_ENTRY(EINVAL),
#    endif
#    ifdef ENFILE
    _EK_ERR_ENTRY(ENFILE),
#    endif
#    ifdef EMFILE
    _EK_ERR_ENTRY(EMFILE),
#    endif
#    ifdef ENOTTY
    _EK_ERR_ENTRY(ENOTTY),
#    endif
#    ifdef ENOSPC
    _EK_ERR_ENTRY(ENOSPC),
#    endif
#    ifdef ESPIPE
    _EK_ERR_ENTRY(ESPIPE),
#    endif
#    ifdef EROFS
    _EK_ERR_ENTRY(EROFS),
#    endif
#    ifdef EPIPE
    _EK_ERR_ENTRY(EPIPE),
#    endif
#    ifdef EDOM
    _EK_ERR_ENTRY(EDOM),
#    endif
#    ifdef ERANGE
    _EK_ERR_ENTRY(ERANGE),
#    endif
#    ifdef EDEADLK
    _EK_ERR_ENTRY(EDEADLK),
#    endif
#    ifdef ENAMETOOLONG
    _EK_ERR_ENTRY(ENAMETOOLONG),
#    endif
#    ifdef ENOSYS
    _EK_ERR_ENTRY(ENOSYS),
#    endif
#    ifdef ENOTEMPTY
    _EK_ERR_ENTRY(ENOTEMPTY),
#    endif
#    ifdef ENODATA
    _EK_ERR_ENTRY(ENODATA),
#    endif
#    ifdef EPROTO
    _EK_ERR_ENTRY(EPROTO),
#    endif
#    ifdef EBADMSG
    _EK_ERR_ENTRY(EBADMSG),
#    endif
#    ifdef EOVERFLOW
    _EK_ERR_ENTRY(EOVERFLOW),
#    endif
#    ifdef ENOTSUP
    _EK_ERR_ENTRY(ENOTSUP),
#    endif
#    ifdef ETIMEDOUT
    _EK_ERR_ENTRY(ETIMEDOUT),
#    endif
#    ifdef EALREADY
    _EK_ERR_ENTRY(EALREADY),
#    endif
#    ifdef EINPROGRESS
    _EK_ERR_ENTRY(EINPROGRESS),
#    endif
#    ifdef ECANCELED
    _EK_ERR_ENTRY(ECANCELED),
#    endif
};

#    undef _EK_ERR_ENTRY

const char *ek_errname(int err)
{
    if (err == 0) return "OK";

    const bool neg = (err < 0);
    const unsigned int code = neg ? (0U - (unsigned int)err) : (unsigned int)err;
    const char *name = "-EUNKNOWN";

    for (size_t i = 0U; i < EK_ARRAY_LEN(s_err_table); i++)
    {
        if (s_err_table[i].code == code)
        {
            name = s_err_table[i].name;
            break;
        }
    }

    return neg ? name : (name + 1);
}

#endif /* EKCFG_ERR_NAME == 1 */
