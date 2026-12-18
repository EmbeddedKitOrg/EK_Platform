#include "ek/boot/boot.h"

#if EKCFG_BOOT == 1
#    include "ek/core/assert.h"
#    include "ek/core/err.h"
#    include "ek/core/log.h"
#    include "ek/core/arch.h"

EK_LOG_MODULE(__FILE_NAME__, EK_LOG_LEVEL_INFO);

extern const uint8_t _ek_slot0_start[];
extern const uint8_t _ek_slot0_end[];

extern const uint8_t _ek_slot1_start[];
extern const uint8_t _ek_slot1_end[];

#    define SLOT0_SIZE ((size_t)((uintptr_t)_ek_slot0_end - (uintptr_t)_ek_slot0_start))
#    define SLOT1_SIZE ((size_t)((uintptr_t)_ek_slot1_end - (uintptr_t)_ek_slot1_start))
#    define MAGIC      (0x424F4F54UL)

static bool _flash_ops_valid(const ek_boot_flash_ops_t *fops)
{
    return fops && fops->erase && fops->program && fops->read;
}

static const ek_boot_flash_ops_t *_slot1_ops(const ek_boot_ops_t *ops)
{
    if (!ops) return NULL;
    return ops->slot1 ? ops->slot1 : ops->slot0;
}

static uint32_t _sf_crc32(uint32_t init, const void *buf, size_t size)
{
    ek_assert(buf != NULL);

    if (size == 0U) return init;

    static const uint32_t table[16] = {
        0x00000000U, 0x1DB71064U, 0x3B6E20C8U, 0x26D930ACU, 0x76DC4190U, 0x6B6B51F4U, 0x4DB26158U, 0x5005713CU,
        0xEDB88320U, 0xF00F9344U, 0xD6D6A3E8U, 0xCB61B38CU, 0x9B64C2B0U, 0x86D3D2D4U, 0xA00AE278U, 0xBDBDF21CU,
    };

    // 首尾各异或一次 0xFFFFFFFF，使上一次返回值可直接作为下一分块的 init 传入
    uint32_t crc = init ^ 0xFFFFFFFFU;
    const uint8_t *p = (const uint8_t *)buf;

    for (size_t i = 0U; i < size; i++)
    {
        crc = table[(crc ^ p[i]) & 0x0FU] ^ (crc >> 4U);
        crc = table[(crc ^ (p[i] >> 4U)) & 0x0FU] ^ (crc >> 4U);
    }

    return crc ^ 0xFFFFFFFFU;
}

static uint32_t _calc_crc32(const ek_boot_ops_t *ops, uint32_t init, const void *buf, size_t size)
{
    return (ops && ops->crc) ? ops->crc(init, buf, size) : _sf_crc32(init, buf, size);
}

static bool _check_meta_fields(const ek_boot_ops_t *ops, const ek_boot_meta_t *meta, size_t slot_size)
{
    if (!meta || slot_size <= sizeof(*meta))
    {
        EK_LOG_ERROR("slot size is too small for metadata.");
        return false;
    }

    if (meta->magic != MAGIC)
    {
        EK_LOG_ERROR("fail to check the metadata`s magic.");
        return false;
    }

    if (_calc_crc32(ops, 0U, meta, offsetof(ek_boot_meta_t, meta_crc)) != meta->meta_crc)
    {
        EK_LOG_ERROR("fail to check the metadata`s crc value.");
        return false;
    }

    size_t max_image_size = slot_size - sizeof(*meta);
    if (meta->image_size == 0U || meta->image_size > max_image_size)
    {
        EK_LOG_ERROR(
            "invalid image_size: %lu (max: %lu).", (unsigned long)meta->image_size, (unsigned long)max_image_size);
        return false;
    }

    return true;
}

static bool _check_image(const ek_boot_ops_t *ops,
                         const ek_boot_flash_ops_t *fops,
                         const ek_boot_meta_t *meta,
                         uintptr_t addr,
                         size_t slot_size,
                         void *buf,
                         size_t buf_size)
{
    if (!_flash_ops_valid(fops) || !meta || !buf || buf_size == 0U || slot_size <= sizeof(*meta)) return false;

    size_t max_image_size = slot_size - sizeof(*meta);
    if (meta->image_size == 0U || meta->image_size > max_image_size) return false;

    uint32_t crc = 0U;
    size_t offset = 0U;

    while (offset < meta->image_size)
    {
        size_t chunk = meta->image_size - offset;
        if (chunk > buf_size) chunk = buf_size;

        if (fops->read((uint32_t)(addr + offset), buf, chunk) < 0)
        {
            EK_LOG_ERROR("fail to read image chunk at offset %lu.", (unsigned long)offset);
            return false;
        }

        crc = _calc_crc32(ops, crc, buf, chunk);
        offset += chunk;
    }

    return crc == meta->image_crc;
}

int ek_boot_writer_init(
    ek_boot_writer_t *w, const ek_boot_ops_t *ops, void *buf, size_t buf_size, const ek_boot_meta_t *meta)
{
    const ek_boot_flash_ops_t *s1 = _slot1_ops(ops);
    if (!w || !_flash_ops_valid(s1) || !buf || !meta) return -EINVAL;

    size_t align = (size_t)EKCFG_BOOT_PROG_ALIGN;
    if (buf_size < align || (buf_size & (align - 1U)) != 0U) return -EINVAL;

    memset(w, 0, sizeof(*w));

    if (!_check_meta_fields(ops, meta, SLOT1_SIZE)) return -EINVAL;

    // 确保镜像不仅能放进 SLOT1，未来也能由 Bootloader 搬进 SLOT0
    if (SLOT0_SIZE <= sizeof(*meta) || meta->image_size > (SLOT0_SIZE - sizeof(*meta)))
    {
        EK_LOG_ERROR("image_size %lu exceeds slot0 capacity.", (unsigned long)meta->image_size);
        return -ENOSPC;
    }

    int err = s1->erase((uint32_t)(uintptr_t)_ek_slot1_start, SLOT1_SIZE);
    if (err < 0) return err;

    w->ops = ops;
    w->meta = *meta;
    w->buf = (uint8_t *)buf;
    w->buf_size = buf_size;
    return 0;
}

int ek_boot_writer_write(ek_boot_writer_t *w, const void *data, size_t size)
{
    const ek_boot_flash_ops_t *s1 = _slot1_ops(w ? w->ops : NULL);
    if (!w || !_flash_ops_valid(s1)) return -EINVAL;
    if (size == 0U) return 0;
    if (!data) return -EINVAL;

    if (size > (w->meta.image_size - w->written))
    {
        return -ENOSPC;
    }

    const uint8_t *src = (const uint8_t *)data;
    size_t remain = size;

    while (remain > 0U)
    {
        size_t space = w->buf_size - w->buf_len;
        size_t copy_len = remain < space ? remain : space;

        memcpy(w->buf + w->buf_len, src, copy_len);
        w->buf_len += copy_len;
        w->written += copy_len;
        src += copy_len;
        remain -= copy_len;

        // 攒满缓冲整块编程，保证地址与长度为写对齐粒度的整数倍
        if (w->buf_len == w->buf_size)
        {
            uintptr_t flash_off = w->written - w->buf_size;
            uintptr_t dst = (uintptr_t)_ek_slot1_start + flash_off;
            int err = s1->program((uint32_t)dst, w->buf, w->buf_size);
            if (err < 0)
            {
                w->ops = NULL;
                return err;
            }
            w->buf_len = 0U;
        }
    }

    return 0;
}

int ek_boot_writer_finish(ek_boot_writer_t *w)
{
    const ek_boot_ops_t *ops = w ? w->ops : NULL;
    const ek_boot_flash_ops_t *s1 = _slot1_ops(ops);
    if (!w || !_flash_ops_valid(s1)) return -EINVAL;

    w->ops = NULL;

    if (w->written != w->meta.image_size)
    {
        EK_LOG_ERROR("slot1 size mismatch: written=%lu, expect=%lu.", w->written, w->meta.image_size);
        return -EINVAL;
    }

    if (w->buf_len > 0U)
    {
        size_t align = (size_t)EKCFG_BOOT_PROG_ALIGN;
        size_t aligned_len = (w->buf_len + align - 1U) & ~(align - 1U);
        size_t flash_off = w->written - w->buf_len;

        if ((flash_off + aligned_len) > (SLOT1_SIZE - sizeof(ek_boot_meta_t)))
        {
            return -ENOSPC;
        }

        if (aligned_len > w->buf_len)
        {
            memset(w->buf + w->buf_len, 0xFF, aligned_len - w->buf_len);
        }

        uintptr_t dst = (uintptr_t)_ek_slot1_start + flash_off;
        int err = s1->program((uint32_t)dst, w->buf, aligned_len);
        if (err < 0) return err;
        w->buf_len = 0U;
    }

    // 复用调用方缓冲区回读校验整包 CRC，确认无误后再落盘末尾元数据
    if (!_check_image(ops, s1, &w->meta, (uintptr_t)_ek_slot1_start, SLOT1_SIZE, w->buf, w->buf_size))
    {
        EK_LOG_ERROR("slot1 image crc verify failed.");
        return -EIO;
    }

    uintptr_t meta_dst = (uintptr_t)_ek_slot1_end - sizeof(ek_boot_meta_t);
    return s1->program((uint32_t)meta_dst, &w->meta, sizeof(ek_boot_meta_t));
}

#    if EKCFG_BOOT_ROLE == 0

static bool _read_and_check_meta(const ek_boot_ops_t *ops,
                                 const ek_boot_flash_ops_t *fops,
                                 uintptr_t slot_end,
                                 size_t slot_size,
                                 ek_boot_meta_t *meta)
{
    if (slot_size <= sizeof(*meta))
    {
        EK_LOG_ERROR("slot size is too small for metadata.");
        return false;
    }

    uintptr_t meta_addr = slot_end - sizeof(*meta);
    if (fops->read((uint32_t)meta_addr, meta, sizeof(*meta)) < 0)
    {
        EK_LOG_ERROR("fail to read metadata from flash.");
        return false;
    }

    return _check_meta_fields(ops, meta, slot_size);
}

static int _mv_to_slot0(const ek_boot_ops_t *ops, const ek_boot_meta_t *meta, void *buf, size_t buf_size)
{
    const ek_boot_flash_ops_t *s0 = ops ? ops->slot0 : NULL;
    const ek_boot_flash_ops_t *s1 = _slot1_ops(ops);
    if (!_flash_ops_valid(s0) || !_flash_ops_valid(s1) || !meta || !buf || buf_size == 0U) return -EINVAL;
    if (SLOT0_SIZE <= sizeof(*meta) || SLOT1_SIZE <= sizeof(*meta)) return -EINVAL;

    size_t size = meta->image_size;
    if (size == 0U) return -EINVAL;
    if (size > (SLOT0_SIZE - sizeof(*meta)) || size > (SLOT1_SIZE - sizeof(*meta))) return -ENOSPC;

    int err = s0->erase((uint32_t)(uintptr_t)_ek_slot0_start, SLOT0_SIZE);
    if (err < 0) return err;

    uintptr_t src_base = (uintptr_t)_ek_slot1_start;
    uintptr_t dst_base = (uintptr_t)_ek_slot0_start;
    size_t align = (size_t)EKCFG_BOOT_PROG_ALIGN;
    size_t offset = 0U;

    while (offset < size)
    {
        size_t chunk = size - offset;
        if (chunk > buf_size) chunk = buf_size;

        err = s1->read((uint32_t)(src_base + offset), buf, chunk);
        if (err < 0) return err;

        size_t prog_len = (chunk + align - 1U) & ~(align - 1U);
        if ((offset + prog_len) > (SLOT0_SIZE - sizeof(*meta))) return -ENOSPC;
        if (prog_len > chunk)
        {
            memset((uint8_t *)buf + chunk, 0xFF, prog_len - chunk);
        }

        err = s0->program((uint32_t)(dst_base + offset), buf, prog_len);
        if (err < 0) return err;

        offset += chunk;
    }

    uintptr_t meta_dst = (uintptr_t)_ek_slot0_end - sizeof(*meta);
    return s0->program((uint32_t)meta_dst, meta, sizeof(*meta));
}

static __EK_NO_RETURN void _log_and_jump(uintptr_t addr, const ek_boot_meta_t *meta)
{
    __EK_UNUSED(meta);
    EK_LOG_INFO("boot app: addr=0x%08lX, ver=%lu, size=%lu B, crc=0x%08lX",
                addr,
                meta->version,
                meta->image_size,
                meta->image_crc);
    ek_arch_boot_jump(addr);
    __builtin_unreachable();
}

void ek_boot_run(const ek_boot_ops_t *ops)
{
    ek_assert(ops != NULL);
    const ek_boot_flash_ops_t *s0 = ops->slot0;
    const ek_boot_flash_ops_t *s1 = _slot1_ops(ops);
    ek_assert(_flash_ops_valid(s0));
    ek_assert(_flash_ops_valid(s1));

    uint32_t xfer_buf[(EKCFG_BOOT_XFER_BUF_SIZE) / sizeof(uint32_t)];

    ek_boot_meta_t meta_slot0;
    bool res0 = _read_and_check_meta(ops, s0, (uintptr_t)_ek_slot0_end, SLOT0_SIZE, &meta_slot0);

    ek_boot_meta_t meta_slot1;
    bool res1 = _read_and_check_meta(ops, s1, (uintptr_t)_ek_slot1_end, SLOT1_SIZE, &meta_slot1);

    if (!res1 && !res0) EK_LOG_FATAL("both slot0`s and slot1`s metadata are broken. abort");

    // 活动分区的 metadata 损坏，但存储分区完好，尝试从 slot1 恢复
    if (!res0 && res1)
    {
        EK_LOG_WARN("slot0`s metadata is broken. try to restore from slot1");
        goto restore_from_slot1;
    }
    // 存储分区的 metadata 损坏，但活动分区完好，直接进入活动区域
    else if (res0 && !res1)
    {
        EK_LOG_WARN("slot1`s metadata is broken. directly jump to slot0");
        goto jump_to_slot0;
    }
    // 双分区都正常，按版本号决定是否从 slot1 升级
    else
    {
        if (meta_slot0.version >= meta_slot1.version) goto jump_to_slot0;

        if (_check_image(ops, s1, &meta_slot1, (uintptr_t)_ek_slot1_start, SLOT1_SIZE, xfer_buf, sizeof(xfer_buf)))
        {
            goto upgrade_from_slot1;
        }
        else
        {
            EK_LOG_WARN("slot1`s image is broken, fallback to slot0");
            goto jump_to_slot0;
        }
    }

jump_to_slot0:
    {
        uintptr_t active_addr = (uintptr_t)_ek_slot0_start;
        if (!_check_image(ops, s0, &meta_slot0, active_addr, SLOT0_SIZE, xfer_buf, sizeof(xfer_buf)))
        {
            EK_LOG_FATAL("slot0`s image is broken. abort");
        }

        _log_and_jump(active_addr, &meta_slot0);
    }

restore_from_slot1:
    {
        if (!_check_image(ops, s1, &meta_slot1, (uintptr_t)_ek_slot1_start, SLOT1_SIZE, xfer_buf, sizeof(xfer_buf)))
        {
            EK_LOG_FATAL("slot1`s image is broken. abort");
        }
    }

upgrade_from_slot1:
    {
        int err = _mv_to_slot0(ops, &meta_slot1, xfer_buf, sizeof(xfer_buf));
        if (err < 0) EK_LOG_FATAL("fail to mv slot1`s image to slot0: %s (%d)", ek_errname(err), err);

        uintptr_t active_addr = (uintptr_t)_ek_slot0_start;
        if (!_check_image(ops, s0, &meta_slot1, active_addr, SLOT0_SIZE, xfer_buf, sizeof(xfer_buf)))
        {
            EK_LOG_FATAL("slot0`s image verify failed after move. abort");
        }

        _log_and_jump(active_addr, &meta_slot1);
    }
}

__EK_WEAK void ek_boot_main(void)
{
    ek_assert(0 && "overwrite `ek_boot_main` function to enter the bootloader");

    while (1)
    {
        ek_arch_idle();
    }
}

#    endif

#endif // EKCFG_BOOT == 1
