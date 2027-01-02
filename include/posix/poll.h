/**
 * @file poll.h
 * @brief POSIX I/O 多路事件轮询接口 (<poll.h>)
 * @author N1netyNine99
 */

#ifndef _EK_POSIX_POLL_H_
#define _EK_POSIX_POLL_H_

#include "ek/conf_internal.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1)

#    ifdef __cplusplus
extern "C"
{
#    endif

#    ifndef POLLIN
#        define POLLIN (0x0001U)
#    endif
#    ifndef POLLPRI
#        define POLLPRI (0x0002U)
#    endif
#    ifndef POLLOUT
#        define POLLOUT (0x0004U)
#    endif
#    ifndef POLLERR
#        define POLLERR (0x0008U)
#    endif
#    ifndef POLLHUP
#        define POLLHUP (0x0010U)
#    endif
#    ifndef POLLNVAL
#        define POLLNVAL (0x0020U)
#    endif

typedef unsigned int nfds_t;

struct pollfd
{
    int fd;
    short events;
    short revents;
};

int poll(struct pollfd *fds, nfds_t nfds, int timeout);

#    ifdef __cplusplus
}
#    endif

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1) */

#endif /* _EK_POSIX_POLL_H_ */
