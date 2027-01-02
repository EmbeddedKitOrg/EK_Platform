/*
 * @file cortexm.ld.S
 * @brief 通用 Cortex-M 链接脚本模板
 *
 * 由 ek_platform/cmake/linker.cmake 用 C 预处理器生成 .ld。
 * 宏来源：
 *   EKCFG_*  ek_conf.h + conf_internal.h
 *   EKLD_*   ek_board.h
 *
 * 不要直接用 ld 链接本文件。
 */

#define _EKLD_ARCH_CORTEXM (1)
#include "ek/board_internal.h"

ENTRY(ek_reset_handler)

_sp = ORIGIN(RAM) + LENGTH(RAM);

_Min_Heap_Size  = EKLD_MIN_HEAP_SIZE;
_Min_Stack_Size = EKLD_STACK_SIZE;

MEMORY
{
#if defined(EKCFG_BOOT) && (EKCFG_BOOT == 1)
    BOOT (rx)   : ORIGIN = EKLD_BOOT_ORIGIN, LENGTH = EKLD_BOOT_LENGTH
#    if (EKCFG_BOOT_ROLE) == 1
    SLOT0 (rx)  : ORIGIN = (EKLD_SLOT0_ORIGIN) + (EKLD_BOOT_HDR_SIZE), LENGTH = (EKLD_SLOT0_LENGTH) - (EKLD_BOOT_HDR_SIZE)
#    else
    SLOT0 (rx)  : ORIGIN = EKLD_SLOT0_ORIGIN, LENGTH = EKLD_SLOT0_LENGTH
#    endif
#    if (EKLD_SLOT1_EXTERNAL) == 0
    SLOT1 (rx)  : ORIGIN = EKLD_SLOT1_ORIGIN, LENGTH = EKLD_SLOT1_LENGTH
#    endif
#else
    FLASH (rx)  : ORIGIN = EKLD_FLASH_ORIGIN, LENGTH = EKLD_FLASH_LENGTH
#endif
    RAM (xrw)   : ORIGIN = EKLD_RAM_ORIGIN, LENGTH = EKLD_RAM_LENGTH
#if defined(EKLD_TCMRAM_LENGTH) && (EKLD_TCMRAM_LENGTH > 0)
    TCMRAM (rw) : ORIGIN = EKLD_TCMRAM_ORIGIN, LENGTH = EKLD_TCMRAM_LENGTH
#endif
#if defined(EKLD_SDRAM0_LENGTH) && (EKLD_SDRAM0_LENGTH > 0)
    SDRAM0 (xrw) : ORIGIN = EKLD_SDRAM0_ORIGIN, LENGTH = EKLD_SDRAM0_LENGTH
#endif
#if defined(EKLD_SDRAM1_LENGTH) && (EKLD_SDRAM1_LENGTH > 0)
    SDRAM1 (xrw) : ORIGIN = EKLD_SDRAM1_ORIGIN, LENGTH = EKLD_SDRAM1_LENGTH
#endif
}

#if defined(EKCFG_BOOT) && (EKCFG_BOOT == 1)
PROVIDE(_ek_boot_start  = EKLD_BOOT_ORIGIN);
PROVIDE(_ek_boot_end    = EKLD_BOOT_ORIGIN + EKLD_BOOT_LENGTH);
PROVIDE(_ek_slot0_start = EKLD_SLOT0_ORIGIN);
PROVIDE(_ek_slot0_end   = EKLD_SLOT0_ORIGIN + EKLD_SLOT0_LENGTH);
PROVIDE(_ek_slot1_start = EKLD_SLOT1_ORIGIN);
PROVIDE(_ek_slot1_end   = EKLD_SLOT1_ORIGIN + EKLD_SLOT1_LENGTH);
#endif

SECTIONS
{
    .vectors :
    {
        . = ALIGN(EKLD_VECTOR_ALIGN);
        _flash_vtor_start = .;
        KEEP(*(.ek_vectors))
        KEEP(*(.vectors))
        KEEP(*(.isr_vector))
        KEEP(*(.isr_vectors))
        . = ALIGN(EKLD_VECTOR_ALIGN);
        _flash_vtor_end = .;
    } > _EKLD_FLASH_REGION

#if defined(EKCFG_ARCH_RAM_VECTOR) && (EKCFG_ARCH_RAM_VECTOR == 1)
    .ram_vector (NOLOAD) :
    {
        . = ALIGN(EKLD_VECTOR_ALIGN);
        _sram_vtor_start = .;
        . = . + SIZEOF(.vectors);
        _sram_vtor_end = .;
    } >RAM
#endif

    .text :
    {
        . = ALIGN(4);
        *(.text)           
        *(.text*)          
        *(.glue_7)         
        *(.glue_7t)        
        *(.eh_frame)

        KEEP (*(.init))
        KEEP (*(.fini))

        . = ALIGN(4);
        _etext = .;        
    } > _EKLD_FLASH_REGION

    .rodata :
    {
        . = ALIGN(4);
        *(.rodata)         
        *(.rodata*)        
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    .ARM.extab (READONLY) : 
    {
        . = ALIGN(4);
        *(.ARM.extab* .gnu.linkonce.armextab.*)
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    .ARM (READONLY) : 
    {
        . = ALIGN(4);
        __exidx_start = .;
        *(.ARM.exidx*)
        __exidx_end = .;
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    .preinit_array (READONLY) : 
    {
        . = ALIGN(4);
        PROVIDE_HIDDEN (__preinit_array_start = .);
        PROVIDE_HIDDEN (__bothinit_array_start = .);
        KEEP (*(.preinit_array*))
        PROVIDE_HIDDEN (__preinit_array_end = .);
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    .init_array (READONLY) : 
    {
        . = ALIGN(4);
        PROVIDE_HIDDEN (__init_array_start = .);
        KEEP (*(SORT(.init_array.*)))
        KEEP (*(.init_array*))
        PROVIDE_HIDDEN (__init_array_end = .);
        PROVIDE_HIDDEN (__bothinit_array_end = .);
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    .fini_array (READONLY) : 
    {
        . = ALIGN(4);
        PROVIDE_HIDDEN (__fini_array_start = .);
        KEEP (*(SORT(.fini_array.*)))
        KEEP (*(.fini_array*))
        PROVIDE_HIDDEN (__fini_array_end = .);
        . = ALIGN(4);
    } > _EKLD_FLASH_REGION

    
    _sidata = LOADADDR(.data);

    
    .data :
    {
        . = ALIGN(4);
        _sdata = .;        
        *(.data)           
        *(.data*)          
        *(.RamFunc)        
        *(.RamFunc*)       

        . = ALIGN(4);
        _edata = .;        

    } >RAM AT> _EKLD_FLASH_REGION

    .tdata :
    {
        PROVIDE(__tdata_start = .);
        *(.tdata .tdata.* .gnu.linkonce.td.*)
        PROVIDE(__tdata_end = .);
    } >RAM AT> _EKLD_FLASH_REGION

    .tbss (NOLOAD) :
    {
        PROVIDE(__tbss_start = .);
        *(.tbss .tbss.* .gnu.linkonce.tb.*)
        *(.tcommon)
        PROVIDE(__tbss_end = .);
    } >RAM

    .tbss_space (NOLOAD) :
    {
        . = ADDR(.tbss);
        . = . + SIZEOF(.tbss);
    } >RAM

    PROVIDE(__tls_start = SIZEOF(.tdata) ? ADDR(.tdata) : ADDR(.tbss));
    PROVIDE(__tls_end = SIZEOF(.tbss) ? (ADDR(.tbss) + SIZEOF(.tbss)) : (ADDR(.tdata) + SIZEOF(.tdata)));
    PROVIDE(__tls_align = MAX(ALIGNOF(.tdata), ALIGNOF(.tbss)));
    PROVIDE(__tdata_source = LOADADDR(.tdata));
    PROVIDE(__tdata_size = SIZEOF(.tdata));
    PROVIDE(__tbss_offset = ADDR(.tbss) - __tls_start);
    PROVIDE(__tbss_size = SIZEOF(.tbss));
    PROVIDE(__tls_raw_size = __tls_end - __tls_start);
    PROVIDE(__tls_size = ALIGN(__tls_raw_size, __tls_align));
    PROVIDE(__tls_base = __tls_start);
    PROVIDE(__arm32_tls_tcb_offset = MAX(8, __tls_align));

    
    . = ALIGN(4);
    .bss :
    {
        
        _sbss = .;         
        __bss_start__ = _sbss;
        *(.bss)
        *(.bss*)
        *(COMMON)

        . = ALIGN(4);
        _ebss = .;         
        __bss_end__ = _ebss;
    } >RAM

    
    ._user_heap_stack :
    {
        . = ALIGN(8);
        PROVIDE ( end = . );
        PROVIDE ( _end = . );
        PROVIDE ( __heap_start = end );
        PROVIDE ( __heap_end = end + _Min_Heap_Size );
        . = . + _Min_Heap_Size;
        . = . + _Min_Stack_Size;
        . = ALIGN(8);
    } >RAM

#if defined(EKLD_TCMRAM_LENGTH) && (EKLD_TCMRAM_LENGTH > 0)
    
    _sitcmram = LOADADDR(.tcmram);

    
    .tcmram :
    {
        . = ALIGN(4);
        _stcmram = .;       
        *(.tcmram)          
        *(.tcmram*)         

        *(.ccmram)          
        *(.ccmram*)

        . = ALIGN(4);
        _etcmram = .;       
    } >TCMRAM AT> _EKLD_FLASH_REGION
#endif

    
#if defined(EKCFG_PICOLIBC) && (EKCFG_PICOLIBC != 0)
    /DISCARD/ :
    {
        libc.a ( * )
        libm.a ( * )
        libgcc.a ( * )
    }
#endif

    .ARM.attributes 0 : { *(.ARM.attributes) }

    
#if defined(EKCFG_EXPORT) && (EKCFG_EXPORT != 0)
    .ek_export :
    {
        . = ALIGN(4);
        _ek_export_fn_start = .;
        KEEP(*(SORT(.ek_export_fn*)))
        . = ALIGN(4);
        _ek_export_fn_end = .;
    } > _EKLD_FLASH_REGION
#endif

#if defined(EKCFG_STATIC_ALLOC) && (EKCFG_STATIC_ALLOC != 0)
    .ek_static_alloc :
    {
        . = ALIGN(4);
        _ek_static_alloc_start = .;
        KEEP(*(SORT(.ek_static_alloc*)))
        . = ALIGN(4);
        _ek_static_alloc_end = .;
    } > _EKLD_FLASH_REGION
#endif

#if defined(EKCFG_SHELL) && (EKCFG_SHELL != 0)
    .ek_shell_cmd :
    {
        . = ALIGN(4);
        _ek_shell_cmd_start = .;
        KEEP(*(SORT(.ek_shell_cmd*)))
        . = ALIGN(4);
        _ek_shell_cmd_end = .;
    } > _EKLD_FLASH_REGION
#endif

#if defined(EKLD_SDRAM0_LENGTH) && (EKLD_SDRAM0_LENGTH > 0)
    .sdram0_data (NOLOAD) :
    {
        . = ALIGN(4);
        _sdram0_data_start = .;
        *(.sdram0_data)
        *(.sdram0_data*)
        *(.sdram_data)
        *(.sdram_data*)
        . = ALIGN(4);
        _sdram0_data_end = .;
    } > SDRAM0
#endif

#if defined(EKLD_SDRAM1_LENGTH) && (EKLD_SDRAM1_LENGTH > 0)
    .sdram1_data (NOLOAD) :
    {
        . = ALIGN(4);
        _sdram1_data_start = .;
        *(.sdram1_data)
        *(.sdram1_data*)
        . = ALIGN(4);
        _sdram1_data_end = .;
    } > SDRAM1
#endif
}
