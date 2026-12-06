menu "Bootloader"

    config EKCFG_BOOT
        bool "Enable dual-slot Bootloader & OTA streaming writer (EKCFG_BOOT)"
        depends on EKCFG_ARCH
        default n

    if EKCFG_BOOT

        choice EKCFG_BOOT_KCONF_ROLE
            prompt "Boot image link role (EKCFG_BOOT_ROLE)"
            default EKCFG_BOOT_KCONF_ROLE_BOOT
            help
                CMake ek_platform_add_bootloader() automatically overrides this to 0.

            config EKCFG_BOOT_KCONF_ROLE_BOOT
                bool "0 - Bootloader image"

            config EKCFG_BOOT_KCONF_ROLE_APP
                bool "1 - Application (SLOT0) image"

        endchoice

        config EKCFG_BOOT_ROLE
            int
            default 0 if EKCFG_BOOT_KCONF_ROLE_BOOT
            default 1 if EKCFG_BOOT_KCONF_ROLE_APP

        choice EKCFG_BOOT_KCONF_ALIGN
            prompt "Flash minimum programming alignment (EKCFG_BOOT_PROG_ALIGN)"
            default EKCFG_BOOT_KCONF_ALIGN_4

            config EKCFG_BOOT_KCONF_ALIGN_1
                bool "1 byte"

            config EKCFG_BOOT_KCONF_ALIGN_2
                bool "2 bytes"

            config EKCFG_BOOT_KCONF_ALIGN_4
                bool "4 bytes"

            config EKCFG_BOOT_KCONF_ALIGN_8
                bool "8 bytes"

            config EKCFG_BOOT_KCONF_ALIGN_16
                bool "16 bytes"

            config EKCFG_BOOT_KCONF_ALIGN_32
                bool "32 bytes"

        endchoice

        config EKCFG_BOOT_PROG_ALIGN
            int
            default 1 if EKCFG_BOOT_KCONF_ALIGN_1
            default 2 if EKCFG_BOOT_KCONF_ALIGN_2
            default 4 if EKCFG_BOOT_KCONF_ALIGN_4
            default 8 if EKCFG_BOOT_KCONF_ALIGN_8
            default 16 if EKCFG_BOOT_KCONF_ALIGN_16
            default 32 if EKCFG_BOOT_KCONF_ALIGN_32

        config EKCFG_BOOT_XFER_BUF_SIZE
            int "Bootloader verify/copy buffer size (bytes)"
            range 4 4096
            default 128
            help
                Must be >= EKCFG_BOOT_PROG_ALIGN and a multiple of both
                EKCFG_BOOT_PROG_ALIGN and 4.

    endif # EKCFG_BOOT

endmenu
