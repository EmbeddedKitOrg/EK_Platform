/**
 * @file mqueue.h
 * @brief POSIX 命名消息队列接口 (<mqueue.h>)
 * @author N1netyNine99
 */

#ifndef _EK_POSIX_MQUEUE_H_
#define _EK_POSIX_MQUEUE_H_

#include "ek/conf_internal.h"

#if (EKCFG_POSIX == 1) && (EKCFG_POSIX_MQUEUE == 1)

#    include <stddef.h>
#    include <stdint.h>
#    include <fcntl.h>
#    include <time.h>
#    include <sys/types.h>

#    ifdef __cplusplus
extern "C"
{
#    endif

typedef int mqd_t;

#    define MQ_PRIO_MAX (32U)

struct mq_attr
{
    long mq_flags; /**< 队列描述符标志（仅支持 O_NONBLOCK） */
    long mq_maxmsg; /**< 队列最大消息条数 */
    long mq_msgsize; /**< 单条消息最大字节数 */
    long mq_curmsgs; /**< 当前队列中的消息条数 */
};

mqd_t mq_open(const char *name, int oflag, ...);
int mq_close(mqd_t mqdes);
int mq_unlink(const char *name);
int mq_getattr(mqd_t mqdes, struct mq_attr *mqstat);
int mq_setattr(mqd_t mqdes, const struct mq_attr *mqstat, struct mq_attr *omqstat);
int mq_send(mqd_t mqdes, const char *msg_ptr, size_t msg_len, unsigned int msg_prio);
int mq_timedsend(
    mqd_t mqdes, const char *msg_ptr, size_t msg_len, unsigned int msg_prio, const struct timespec *abs_timeout);
ssize_t mq_receive(mqd_t mqdes, char *msg_ptr, size_t msg_len, unsigned int *msg_prio);
ssize_t mq_timedreceive(
    mqd_t mqdes, char *msg_ptr, size_t msg_len, unsigned int *msg_prio, const struct timespec *abs_timeout);

#    ifdef __cplusplus
}
#    endif

#endif /* (EKCFG_POSIX == 1) && (EKCFG_POSIX_MQUEUE == 1) */

#endif /* _EK_POSIX_MQUEUE_H_ */
