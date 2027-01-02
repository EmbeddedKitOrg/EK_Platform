/**
 * @file ioctl.h
 * @brief POSIX 设备控制接口 (<sys/ioctl.h>)
 * @author N1netyNine99
 */

#ifndef _EK_POSIX_SYS_IOCTL_H_
#define _EK_POSIX_SYS_IOCTL_H_

#include "ek/conf_internal.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1)

#    ifdef __cplusplus
extern "C"
{
#    endif

int ioctl(int fd, unsigned long request, ...);

#    ifdef __cplusplus
}
#    endif

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_FS == 1) */

#endif /* _EK_POSIX_SYS_IOCTL_H_ */
