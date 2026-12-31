#pragma once

#include <array>

/// Names of the kernel's functions, after psx-spx; null where there is none.
/// Source-tree only.
namespace BiosNames {

inline constexpr std::array<const char *, 0xB5> kA = {
    "open", "lseek", "read", "write", "close", "ioctl", "exit", "isatty", "getc", "putc", "todigit", "atof",
    "strtoul", "strtol", "abs", "labs", "atoi", "atol", "atob", "setjmp", "longjmp", "strcat", "strncat", "strcmp",
    "strncmp", "strcpy", "strncpy", "strlen", "index", "rindex", "strchr", "strrchr", "strpbrk", "strspn", "strcspn",
    "strtok", "strstr", "toupper", "tolower", "bcopy", "bzero", "bcmp", "memcpy", "memset", "memmove", "memcmp",
    "memchr", "rand", "srand", "qsort", "strtod", "malloc", "free", "lsearch", "bsearch", "calloc", "realloc",
    "InitHeap", "_exit", "getchar", "putchar", "gets", "puts", "printf", "SystemErrorUnresolvedException", "LoadTest",
    "Load", "Exec", "FlushCache", "init_a0_b0_c0_vectors", "GPU_dw", "gpu_send_dma", "SendGP1Command", "GPU_cw",
    "GPU_cwp", "send_gpu_linked_list", "gpu_abort_dma", "GetGPUStatus", "gpu_sync", nullptr, nullptr, "LoadExec",
    "GetSysSp", nullptr, "_96_init", "_bu_init", "_96_remove", nullptr, nullptr, nullptr, nullptr, "dev_tty_init",
    "dev_tty_open", "dev_tty_in_out", "dev_tty_ioctl", "dev_cd_open", "dev_cd_read", "dev_cd_close",
    "dev_cd_firstfile", "dev_cd_nextfile", "dev_cd_chdir", "dev_card_open", "dev_card_read", "dev_card_write",
    "dev_card_close", "dev_card_firstfile", "dev_card_nextfile", "dev_card_erase", "dev_card_undelete",
    "dev_card_format", "dev_card_rename", nullptr, "_bu_init", "_96_init", "_96_remove", nullptr, nullptr, nullptr,
    nullptr, nullptr, "CdAsyncSeekL", nullptr, nullptr, nullptr, "CdAsyncGetStatus", nullptr, "CdAsyncReadSector",
    nullptr, nullptr, "CdAsyncSetMode", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "CdromIoIrqFunc1", "CdromDmaIrqFunc1", "CdromIoIrqFunc2",
    "CdromDmaIrqFunc2", "CdromGetInt5errCode", "CdInitSubFunc", "AddCDROMDevice", "AddMemCardDevice",
    "AddDuartTtyDevice", "add_nullcon_driver", nullptr, nullptr, "SetConf", "GetConf", "SetCdromIrqAutoAbort",
    "SetMem", "_boot", nullptr, "EnqueueCdIntr", "DequeueCdIntr", "CdGetLbn", "CdReadSector", "CdGetStatus",
    "bufs_cb_0", "bufs_cb_1", "bufs_cb_2", "bufs_cb_3", "_card_info", "_card_load", "_card_auto", "bufs_cb_4",
    "card_write_test", nullptr, nullptr, "ioabort_raw", nullptr, "GetSystemInfo",
};

inline constexpr std::array<const char *, 0x5E> kB = {
    "alloc_kernel_memory", "free_kernel_memory", "init_timer", "get_timer", "enable_timer_irq", "disable_timer_irq",
    "restart_timer", "DeliverEvent", "OpenEvent", "CloseEvent", "WaitEvent", "TestEvent", "EnableEvent",
    "DisableEvent", "OpenTh", "CloseTh", "ChangeTh", nullptr, "InitPAD2", "StartPAD2", "StopPAD2", "PAD_init2",
    "PAD_dr", "ReturnFromException", "ResetEntryInt", "HookEntryInt", nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, "UnDeliverEvent", nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr,
    nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, "open", "lseek", "read", "write", "close",
    "ioctl", "exit", "isatty", "getc", "putc", "getchar", "putchar", "gets", "puts", "cd", "format", "firstfile2",
    "nextfile", "rename", "erase", "undelete", "AddDrv", "DelDrv", "PrintInstalledDevices", "InitCARD2", "StartCARD2",
    "StopCARD2", "_card_info_subfunc", "_card_write", "_card_read", "_new_card", "Krom2RawAdd", nullptr,
    "Krom2Offset", "_get_errno", "_get_error", "GetC0Table", "GetB0Table", "_card_chan", "testdevice", nullptr,
    "ChangeClearPAD", "_card_status", "_card_wait",
};

inline constexpr std::array<const char *, 0x1E> kC = {
    "EnqueueTimerAndVblankIrqs", "EnqueueSyscallHandler", "SysEnqIntRP", "SysDeqIntRP", "get_free_EvCB_slot",
    "get_free_TCB_slot", "ExceptionHandler", "InstallExceptionHandlers", "SysInitMemory", "SysInitKernelVariables",
    "ChangeClearRCnt", nullptr, "InitDefInt", "SetIrqAutoAck", nullptr, nullptr, nullptr, nullptr, "InstallDevices",
    "FlushStdInOutPut", nullptr, "_cdevinput", "_cdevscan", "_circgetc", "_circputc", "_ioabort",
    "set_card_find_mode", "KernelRedirect", "AdjustA0Table", "get_card_find_mode",
};

} // namespace BiosNames
