menu "Builtin RTOS Options"
    depends on EKCFG_KCONF_SCHED_RTOS

    config EKCFG_OS_KERNEL_TIMEBASE_HZ
        int "Kernel timebase frequency (Hz)"
        range 100 100000000
        default 1000000

    config EKCFG_OS_THREADS_MAX
        int "Max concurrent threads (<= 64)"
        range 1 64
        default 16

    config EKCFG_OS_THREAD_MIN_PRIO
        int "Lowest thread priority (< 32)"
        range 1 31
        default 31

    config EKCFG_OS_THREAD_NAME_LEN
        int "Max thread name length"
        range 4 64
        default 16

    config EKCFG_OS_THREAD_MIN_STACK
        int "Minimum thread stack size (bytes)"
        range 128 16384
        default 256

    config EKCFG_OS_IDLE_THREAD_STACK
        int "Idle thread stack size (bytes)"
        range 128 16384
        default 512

    choice EKCFG_KCONF_STACKOVERFLOW
        prompt "Stack overflow check level"
        default EKCFG_KCONF_STACKOVERFLOW_OFF

        config EKCFG_KCONF_STACKOVERFLOW_OFF
            bool "0 - Disabled"

        config EKCFG_KCONF_STACKOVERFLOW_BOUNDS
            bool "1 - SP bounds & alignment check"

        config EKCFG_KCONF_STACKOVERFLOW_CANARY
            bool "2 - Magic canary & high-water mark"

    endchoice

    config EKCFG_OS_KERNEL_STACKOVERFLOW_CHECK
        int
        default 0 if EKCFG_KCONF_STACKOVERFLOW_OFF
        default 1 if EKCFG_KCONF_STACKOVERFLOW_BOUNDS
        default 2 if EKCFG_KCONF_STACKOVERFLOW_CANARY

    config EKCFG_OS_KERNEL_STATS
        bool "Enable per-thread runtime & CPU usage statistics"
        default n

    config EKCFG_OS_KERNEL_TIMESLICE
        bool "Enable round-robin time-slicing"
        default n

    if EKCFG_OS_KERNEL_TIMESLICE

        config EKCFG_OS_KERNEL_TIMESLICE_MS
            int "Time-slice length (ms)"
            range 1 10000
            default 1

        config EKCFG_OS_KERNEL_TIMESLICE_PRIO
            int "Highest priority eligible for time-slicing (0 = all)"
            range 0 31
            default 0

    endif # EKCFG_OS_KERNEL_TIMESLICE

    config EKCFG_OS_ISR_WORKQ
        bool "Enable built-in kernel ISR work queue"
        default n

    if EKCFG_OS_ISR_WORKQ

        config EKCFG_OS_ISR_WORKQ_PRIO
            int "ISR work queue thread priority"
            range 0 31
            default 0

        config EKCFG_OS_ISR_WORKQ_STACK
            int "ISR work queue thread stack size (bytes)"
            range 128 16384
            default 1024

    endif # EKCFG_OS_ISR_WORKQ

    config EKCFG_OS_TLS
        bool "Enable per-thread TLS (_Thread_local & errno isolation)"
        default n

    if EKCFG_OS_TLS

        config EKCFG_OS_TLS_STATIC_SIZE
            int "Reserved TLS block size in static thread buffers (bytes)"
            range 0 65536
            default 32

    endif # EKCFG_OS_TLS

endmenu
