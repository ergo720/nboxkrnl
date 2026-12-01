/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2022
*
* This program is free software; you can redistribute it
* and/or modify it under the terms of the GNU General Public
* License as published by the Free Software Foundation; either
* version 2 of the License, or (at your option) any later version.
*
* This program is distributed in the hope that it will be useful,
* but WITHOUT ANY WARRANTY; without even the implied warranty
* of MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
* GNU General Public License for more details.
*
* You should have received a copy of the GNU General Public License
* along with this program; if not, write to the Free Software Foundation, Inc.,
* 51 Franklin Street, Fifth Floor, Boston, MA 02110-1301, USA.
*/

#pragma once

#include "..\types.hpp"

#define KiB(x) ((x) *    1024 ) // = 0x00000400
#define MiB(x) ((x) * KiB(1024)) // = 0x00100000
#define X64K   (KiB(64)) // = 0x00010000

#define PAGE_SHIFT                          12 // 2^12 = 4 KiB
#define PAGE_SIZE                           (1 << PAGE_SHIFT) // = 0x00001000 = KiB(4)
#define PAGE_MASK                           (PAGE_SIZE - 1)
#define PAGE_LARGE_SHIFT                    22 // 2^22 = 4 MiB
#define PAGE_LARGE_SIZE                     (1 << PAGE_LARGE_SHIFT) // = 0x00400000 = 4 MiB
#define PAGE_LARGE_MASK                     (PAGE_LARGE_SIZE - 1)
#define PTE_PER_PAGE                        1024

// Page masks
#define PAGE_NOACCESS          0x01
#define PAGE_READONLY          0x02
#define PAGE_READWRITE         0x04
#define PAGE_EXECUTE           0x10
#define PAGE_EXECUTE_READ      0x20
#define PAGE_EXECUTE_READWRITE 0x40
#define PAGE_EXECUTE_WRITECOPY 0x80
#define PAGE_GUARD             0x100
#define PAGE_NOCACHE           0x200
#define PAGE_WRITECOMBINE      0x400

// Memory Masks
#define MEM_COMMIT             0x1000
#define MEM_RESERVE            0x2000
#define MEM_DECOMMIT           0x4000
#define MEM_RELEASE            0x8000
#define MEM_FREE               0x10000
#define MEM_PRIVATE            0x20000
#define MEM_RESET              0x80000
#define MEM_TOP_DOWN           0x100000
#define MEM_NOZERO             0x800000

#define MAXIMUM_ZERO_BITS                   21
#define NV2A_INSTANCE_PAGE_COUNT            16
#define PAGE_DIRECTORY_PHYSICAL_ADDRESS     0x0F000
#define MAX_VIRTUAL_ADDRESS                 0xFFFFFFFF

// Common page calculations
#define ROUND_UP_4K(size)                   (((ULONG_PTR)(size) + PAGE_MASK) & (~PAGE_MASK)) // WARN: this macro fails on the last page because the addition overflows
#define ROUND_UP(size, alignment)           (((ULONG_PTR)(size) + ((ULONG_PTR)(alignment) - 1)) & (~((ULONG_PTR)(alignment) - 1)))
#define ROUND_DOWN_4K(size)                 ((ULONG_PTR)(size) & (~PAGE_MASK))
#define ROUND_DOWN(size, alignment)         ((ULONG_PTR)(size) & (~((ULONG_PTR)(alignment) - 1)))
#define PAGES_SPANNED(Va, Size)             ((ULONG)((((ULONG_PTR)(Va) & (PAGE_SIZE - 1)) + (Size) + (PAGE_SIZE - 1)) >> PAGE_SHIFT))
#define PAGES_SPANNED_LARGE(Va, Size)       ((ULONG)((((ULONG_PTR)(Va) & (PAGE_LARGE_SIZE - 1)) + (Size) + (PAGE_LARGE_SIZE - 1)) >> PAGE_LARGE_SHIFT))
#define CHECK_ALIGNMENT(size, alignment)    (((ULONG_PTR)(size) % (alignment)) == 0)
#define BYTE_OFFSET(Va)                     ((ULONG)((ULONG_PTR)(Va) & (PAGE_SIZE - 1)))
#define BYTE_LARGE_OFFSET(Va)               ((ULONG)((ULONG_PTR)(Va) & (PAGE_LARGE_SIZE - 1)))
#define BYTES_TO_PAGES(size)                (((ULONG_PTR)(size) >> PAGE_SHIFT) + (((ULONG_PTR)(size) & PAGE_MASK) != 0))

// Memory size per system
#define XBOX_MEMORY_SIZE                    (MiB(64))
#define CHIHIRO_MEMORY_SIZE                 (MiB(128))
#define MB256_MEMORY_SIZE                   (MiB(256))

// Page frame database and nv2a instance memory configuration for the different systems
// nv2a_inst 3fe0 3fef pfn_data  3ff0 3fff                      xbox
// pfn_data  7fd0 7fef nv2a_inst 7ff0 7fff                      chihiro
// nv2a_inst 3fe0 3fef pfn_data  3ff0 400f nv2a_inst2 7fe0 7fef devkit_128 (devkit_64 == xbox)
// nv2a_inst 7fe0 7fef pfn_data  7ff0 802f                      xbox_256 == chihiro_256 == devkit_256

// NOTE: the maximum contiguous address that can be allocated must be below 128 MiB, as the DMA instance object of the GPU has a limit set to slightly below
// 128 MiB. Thus the GPU will flag an exception if it's placed above that limit. It's also necessary that the NV2A instance memory (aka RAMIN) is placed below
// the same limit too, as putting above it seems to break RAMIN accesses

// Define page frame numbers used by the system
#define XBOX_CONTIGUOUS_MEMORY_LIMIT        0x03FDF
#define XBOX_INSTANCE_PHYSICAL_PAGE         0x03FE0
#define XBOX_PFN_DATABASE_PHYSICAL_PAGE     0x03FF0
#define XBOX_HIGHEST_PHYSICAL_PAGE          0x03FFF
#define X64M_PHYSICAL_PAGE                  0x04000
#define DEBUGKIT_FIRST_UPPER_HALF_PAGE      X64M_PHYSICAL_PAGE // = 0x4000

#define CHIHIRO_CONTIGUOUS_MEMORY_LIMIT     0x07FCF
#define CHIHIRO_PFN_DATABASE_PHYSICAL_PAGE  0x07FD0
#define CHIHIRO_INSTANCE_PHYSICAL_PAGE      0x07FF0
#define CHIHIRO_HIGHEST_PHYSICAL_PAGE       0x07FFF

#define MB256_CONTIGUOUS_MEMORY_LIMIT       0x07FDF
#define MB256_INSTANCE_PHYSICAL_PAGE        0x07FE0
#define MB256_PFN_DATABASE_PHYSICAL_PAGE    0x07FF0
#define MB256_HIGHEST_PHYSICAL_PAGE         0x0FFFF

// Memory ranges
#define LOWEST_USER_ADDRESS                 0x00010000
#define HIGHEST_USER_ADDRESS                0x7FFEFFFF
#define HIGHEST_VAD_ADDRESS                 (HIGHEST_USER_ADDRESS - X64K) // for NtAllocateVirtualMemory
#define USER_MEMORY_SIZE                    (HIGHEST_USER_ADDRESS - LOWEST_USER_ADDRESS + 1) // 0x7FFE0000 = 2 GiB - 128 KiB

#define PHYSICAL_MAP_BASE                   0x80000000
#define PHYSICAL_MAP_SIZE                   (MiB(256)) // = 0x10000000
#define PHYSICAL_MAP_END                    (PHYSICAL_MAP_BASE + PHYSICAL_MAP_SIZE - 1) // 0x8FFFFFFF

#define CONTIGUOUS_MEMORY_BASE              PHYSICAL_MAP_BASE
#define XBOX_CONTIGUOUS_MEMORY_SIZE         XBOX_MEMORY_SIZE
#define CHIHIRO_CONTIGUOUS_MEMORY_SIZE      CHIHIRO_MEMORY_SIZE
#define MB256_CONTIGUOUS_MEMORY_SIZE        MB256_MEMORY_SIZE

#define DEVKIT_MEMORY_BASE                  0xB0000000
#define DEVKIT_MEMORY_SIZE                  (MiB(256)) // = 0x10000000
#define DEVKIT_MEMORY_END                   (DEVKIT_MEMORY_BASE + DEVKIT_MEMORY_SIZE - 1) // 0xBFFFFFFF

#define PAGE_TABLES_BASE                    0xC0000000
#define PAGE_TABLES_SIZE                    (MiB(4)) // = 0x00400000
#define PAGE_TABLES_END                     (PAGE_TABLES_BASE + PAGE_TABLES_SIZE - 1) // 0xC03FFFFF

#define PAGE_DIRECTORY_BASE                 0xC0300000

#define SYSTEM_MEMORY_BASE                  0xD0000000
#define SYSTEM_MEMORY_SIZE                  (MiB(512)) // = 0x20000000
#define SYSTEM_MEMORY_END                   (SYSTEM_MEMORY_BASE + SYSTEM_MEMORY_SIZE - 1) // 0xEFFFFFFF

#define WRITE_COMBINED_BASE                 0xF0000000 // WC (The WC memory is another name of the tiled memory)
#define WRITE_COMBINED_SIZE                 (MiB(128)) // = 0x08000000
#define WRITE_COMBINED_END                  (WRITE_COMBINED_BASE + WRITE_COMBINED_SIZE - 1) // 0xF7FFFFFF

#define UNCACHED_BASE                       0xF8000000 // UC
#define UNCACHED_SIZE                       (MiB(128)) // = 0x08000000
#define UNCACHED_END                        (UNCACHED_BASE + (UNCACHED_SIZE - 1)) // 0xFFFFFFFF

#define XBOX_PFN_ADDRESS                    ((XBOX_PFN_DATABASE_PHYSICAL_PAGE << PAGE_SHIFT) + (PCHAR)PHYSICAL_MAP_BASE)
#define CHIHIRO_PFN_ADDRESS                 ((CHIHIRO_PFN_DATABASE_PHYSICAL_PAGE << PAGE_SHIFT) + (PCHAR)PHYSICAL_MAP_BASE)
#define MB256_PFN_ADDRESS                   ((MB256_PFN_DATABASE_PHYSICAL_PAGE << PAGE_SHIFT) + (PCHAR)PHYSICAL_MAP_BASE) // xbox/chihiro only, for devkit it's xbox+0x4000000

// These macros check if the supplied address is inside a known range
#define IS_PHYSICAL_ADDRESS(Va) (((ULONG)(Va) - PHYSICAL_MAP_BASE) <= (PHYSICAL_MAP_END - PHYSICAL_MAP_BASE))
#define IS_SYSTEM_ADDRESS(Va) (((ULONG)(Va) - SYSTEM_MEMORY_BASE) <= (SYSTEM_MEMORY_END - SYSTEM_MEMORY_BASE))
#define IS_DEVKIT_ADDRESS(Va) (((ULONG)(Va) - DEVKIT_MEMORY_BASE) <= (DEVKIT_MEMORY_END - DEVKIT_MEMORY_BASE))
#define IS_USER_ADDRESS(Va) (((ULONG)(Va) - LOWEST_USER_ADDRESS) <= (HIGHEST_USER_ADDRESS - LOWEST_USER_ADDRESS))


struct MMGLOBALDATA {
	PVOID RetailPfnRegion;
	PVOID SystemPteRange;
	PVOID AvailablePages;
	PVOID AllocatedPagesByUsage;
	PVOID AddressSpaceLock;
	PVOID *VadRoot;
	PVOID *VadHint;
	PVOID *VadFreeHint;
};

struct MM_STATISTICS {
	ULONG Length;
	ULONG TotalPhysicalPages;
	ULONG AvailablePages;
	ULONG VirtualMemoryBytesCommitted;
	ULONG VirtualMemoryBytesReserved;
	ULONG CachePagesCommitted;
	ULONG PoolPagesCommitted;
	ULONG StackPagesCommitted;
	ULONG ImagePagesCommitted;
};
using PMM_STATISTICS = MM_STATISTICS *;

using PHYSICAL_ADDRESS = ULONG;

#ifdef __cplusplus
extern "C" {
#endif

EXPORTNUM(102) DLLEXPORT extern MMGLOBALDATA MmGlobalData;

EXPORTNUM(165) DLLEXPORT PVOID XBOXAPI MmAllocateContiguousMemory
(
	ULONG NumberOfBytes
);

EXPORTNUM(166) DLLEXPORT PVOID XBOXAPI MmAllocateContiguousMemoryEx
(
	ULONG NumberOfBytes,
	PHYSICAL_ADDRESS LowestAcceptableAddress,
	PHYSICAL_ADDRESS HighestAcceptableAddress,
	ULONG Alignment,
	ULONG ProtectionType
);

EXPORTNUM(167) DLLEXPORT PVOID XBOXAPI MmAllocateSystemMemory
(
	ULONG NumberOfBytes,
	ULONG Protect
);

EXPORTNUM(168) DLLEXPORT PVOID XBOXAPI MmClaimGpuInstanceMemory
(
	SIZE_T NumberOfBytes,
	SIZE_T *NumberOfPaddingBytes
);

EXPORTNUM(169) DLLEXPORT PVOID XBOXAPI MmCreateKernelStack
(
	ULONG NumberOfBytes,
	BOOLEAN DebuggerThread
);

EXPORTNUM(170) DLLEXPORT VOID XBOXAPI MmDeleteKernelStack
(
	PVOID StackBase,
	PVOID StackLimit
);

EXPORTNUM(171) DLLEXPORT VOID XBOXAPI MmFreeContiguousMemory
(
	PVOID BaseAddress
);

EXPORTNUM(172) DLLEXPORT ULONG XBOXAPI MmFreeSystemMemory
(
	PVOID BaseAddress,
	ULONG NumberOfBytes
);

EXPORTNUM(173) DLLEXPORT PHYSICAL_ADDRESS XBOXAPI MmGetPhysicalAddress
(
	PVOID BaseAddress
);

EXPORTNUM(174) DLLEXPORT BOOLEAN XBOXAPI MmIsAddressValid
(
	PVOID   VirtualAddress
);

EXPORTNUM(175) DLLEXPORT VOID XBOXAPI MmLockUnlockBufferPages
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes,
	BOOLEAN UnlockPages
);

EXPORTNUM(176) DLLEXPORT VOID XBOXAPI MmLockUnlockPhysicalPage
(
	ULONG_PTR PhysicalAddress,
	BOOLEAN UnlockPage
);

EXPORTNUM(177) DLLEXPORT PVOID XBOXAPI MmMapIoSpace
(
	ULONG_PTR PhysicalAddress,
	SIZE_T NumberOfBytes,
	ULONG Protect
);

EXPORTNUM(178) DLLEXPORT VOID XBOXAPI MmPersistContiguousMemory
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes,
	BOOLEAN Persist
);

EXPORTNUM(179) DLLEXPORT ULONG XBOXAPI MmQueryAddressProtect
(
	PVOID VirtualAddress
);

EXPORTNUM(180) DLLEXPORT SIZE_T XBOXAPI MmQueryAllocationSize
(
	PVOID BaseAddress
);

EXPORTNUM(181) DLLEXPORT NTSTATUS XBOXAPI MmQueryStatistics
(
	PMM_STATISTICS MemoryStatistics
);

EXPORTNUM(182) DLLEXPORT VOID XBOXAPI MmSetAddressProtect
(
	PVOID BaseAddress,
	ULONG NumberOfBytes,
	ULONG NewProtect
);

EXPORTNUM(183) DLLEXPORT VOID XBOXAPI MmUnmapIoSpace
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes
);

EXPORTNUM(374) DLLEXPORT PVOID XBOXAPI MmDbgAllocateMemory
(
	SIZE_T NumberOfBytes,
	ULONG Protect
);

EXPORTNUM(375) DLLEXPORT ULONG XBOXAPI MmDbgFreeMemory
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes
);

EXPORTNUM(376) DLLEXPORT ULONG XBOXAPI MmDbgQueryAvailablePages();

EXPORTNUM(377) DLLEXPORT VOID XBOXAPI MmDbgReleaseAddress
(
	PVOID VirtualAddress,
	PULONG Opaque
);

EXPORTNUM(378) DLLEXPORT PVOID XBOXAPI MmDbgWriteCheck
(
	PVOID VirtualAddress,
	PULONG Opaque
);

#ifdef __cplusplus
}
#endif

inline ULONG MmSystemMaxMemory = XBOX_MEMORY_SIZE;

BOOLEAN MmInitSystem();
