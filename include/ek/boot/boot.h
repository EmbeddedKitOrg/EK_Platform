/**
 * @file boot.h
 * @brief Bootloader 双槽镜像校验、升级搬运与 SLOT1 流式写入接口
 * @author N1netyNine99
 */

#ifndef EK_BOOT_H
#define EK_BOOT_H

#include "ek/conf_internal.h"

#if EKCFG_BOOT == 1
#    include "ek/core/def.h"

#    ifdef __cplusplus
extern "C"
{
#    endif

typedef struct ek_boot_flash_ops ek_boot_flash_ops_t;
typedef struct ek_boot_ops ek_boot_ops_t;
typedef struct ek_boot_meta ek_boot_meta_t;
typedef struct ek_boot_writer ek_boot_writer_t;

/**
 * @brief 单个存储介质的 Flash 操作表（片内/片外 Flash 各自实现一套即可）
 */
struct ek_boot_flash_ops
{
    /**
     * @brief 擦除指定地址范围内的 Flash 区域
     * @param addr 物理地址或片外存储偏移
     * @param size 擦除字节数
     * @return 成功返回 0，失败返回负 errno
     */
    int (*erase)(uint32_t addr, size_t size);
    /**
     * @brief 编程写入指定地址的 Flash 区域
     * @param addr 物理地址或片外存储偏移
     * @param buf 待写入数据缓冲区
     * @param size 写入字节数
     * @return 成功返回 0，失败返回负 errno
     */
    int (*program)(uint32_t addr, const void *buf, size_t size);
    /**
     * @brief 读取指定地址的 Flash 数据
     * @param addr 物理地址或片外存储偏移
     * @param buf 读取输出缓冲区
     * @param size 读取字节数
     * @return 成功返回 0，失败返回负 errno
     */
    int (*read)(uint32_t addr, void *buf, size_t size);
};

/**
 * @brief Bootloader 按槽位组合的操作表
 */
struct ek_boot_ops
{
    const ek_boot_flash_ops_t *slot0; /**< 活动区 Flash 驱动（ek_boot_run 必填；仅调用 writer 时可为 NULL） */
    const ek_boot_flash_ops_t *slot1; /**< 备选区 Flash 驱动（为 NULL 时默认复用 slot0） */
    /**
     * @brief 增量 CRC-32 计算回调（可选，NULL 时回退至内置软件 CRC-32）
     * @param init 上一分块的 CRC 返回值；首块（或单次整块计算）传入 0
     * @param buf 数据缓冲区
     * @param size 数据字节数
     * @return 当前累计 CRC-32 值
     */
    uint32_t (*crc)(uint32_t init, const void *buf, size_t size);
};

/**
 * @brief 固件镜像元数据（固定 32 字节小端结构，存放于槽位末尾 slot_end - 32）
 */
struct ek_boot_meta
{
    uint32_t magic; /**< 魔数标识，固定为 0x424F4F54 ("BOOT") */
    uint32_t version; /**< 固件版本号（数值越大越新，用于双槽仲裁） */
    uint32_t image_size; /**< 有效固件正文字节数（不含本元数据与对齐填充） */
    uint32_t image_crc; /**< 固件正文的 IEEE 802.3 CRC-32 校验值 */
    uint32_t reserved[3]; /**< 保留字段，打包时须填充为 0（对齐 32 字节并兼容大位宽 Flash） */
    uint32_t meta_crc; /**< 元数据前 28 字节的 IEEE 802.3 CRC-32 校验值 */
};

/**
 * @brief SLOT1 流式写入上下文（由调用方分配，库内不占用静态 RAM）
 * @note 内部状态字段由 ek_boot_writer_* 维护，调用方无需手动修改。
 */
struct ek_boot_writer
{
    const ek_boot_ops_t *ops; /**< 底层 Flash 与校验操作表指针（会话期间须保持有效，finish/失败后清为 NULL） */
    ek_boot_meta_t meta; /**< 待写入固件的预期元数据副本 */
    uint8_t *buf; /**< 调用方传入的写入拼包与回读校验缓冲区 */
    size_t buf_size; /**< 缓冲区总字节数（须为 EKCFG_BOOT_PROG_ALIGN 的整数倍） */
    size_t buf_len; /**< 当前缓冲区内已攒存但尚未编程写入 Flash 的尾字节数 */
    size_t written; /**< 已通过 ek_boot_writer_write() 接收的固件正文累计字节数 */
};

/**
 * @brief 初始化 SLOT1 流式写入上下文并擦除 SLOT1
 *
 * 提前校验元数据魔数、meta_crc 与镜像体积上限，通过后擦除整个 SLOT1。
 * 写入与擦除通过 ops->slot1（若为 NULL 则复用 ops->slot0）完成。
 *
 * @param w 调用方持有的写入上下文（可放在栈上，用完即销毁）
 * @param ops 操作表（须确保 slot1 或 slot0 至少其一有效，会话期间保持有效）
 * @param buf 调用方提供的写入/校验缓冲区（建议按 Flash 编程字宽对齐）
 * @param buf_size 缓冲区字节数（须 >= EKCFG_BOOT_PROG_ALIGN 且为其整数倍）
 * @param meta 预期写入的新固件元数据指针
 * @return 成功返回 0，失败返回负 errno
 */
int ek_boot_writer_init(
    ek_boot_writer_t *w, const ek_boot_ops_t *ops, void *buf, size_t buf_size, const ek_boot_meta_t *meta);

/**
 * @brief 向 SLOT1 流式追加固件正文分片
 *
 * 内部通过 w->buf 缓存零碎分片，攒满整块时调用 SLOT1 的 program() 写入 Flash。
 *
 * @param w 写入上下文指针
 * @param data 分片数据指针
 * @param size 分片字节数
 * @return 成功返回 0，失败返回负 errno
 */
int ek_boot_writer_write(ek_boot_writer_t *w, const void *data, size_t size);

/**
 * @brief 完成 SLOT1 固件写入、回读校验 CRC 并落盘末尾元数据
 *
 * 将残余尾字节按 0xFF 补齐至 EKCFG_BOOT_PROG_ALIGN 后刷入 Flash，
 * 校验写入总长与整包回读 CRC-32 全部通过后，最后将元数据写入 SLOT1 末尾。
 * 无论成功或失败，调用结束后会话自动关闭。
 *
 * @param w 写入上下文指针
 * @return 成功返回 0，失败返回负 errno
 */
int ek_boot_writer_finish(ek_boot_writer_t *w);

#    if EKCFG_BOOT_ROLE == 0
/**
 * @brief 执行 Bootloader 镜像校验、升级搬运与跳转流程
 *
 * 在用户覆写的 ek_boot_main() 中初始化底层外设后调用此函数，成功跳转后永不返回。
 *
 * @param ops 操作表（slot0 必填；slot1 为 NULL 时复用 slot0；crc 可为 NULL）
 */
void ek_boot_run(const ek_boot_ops_t *ops);

/**
 * @brief Bootloader 启动入口函数（弱函数）
 *
 * 当 EKCFG_BOOT == 1 且 EKCFG_BOOT_ROLE == 0 时由启动文件调用，替代 main()。
 * 用户应覆写此函数以初始化底层外设并调用 ek_boot_run(&ops)。
 */
void ek_boot_main(void);
#    endif

#    ifdef __cplusplus
}
#    endif

#endif

#endif // EK_BOOT_H
