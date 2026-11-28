#include "ek/boot/boot.h"

#if EKCFG_BOOT == 1
#    include "ek/core/arch.h"

__EK_WEAK void ek_boot_main(void)
{
    while (1)
    {
        ek_arch_idle();
    }
}

#endif // EKCFG_BOOT == 1
