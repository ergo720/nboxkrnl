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

#include "..\kernel.hpp"
#include "ke.hpp"
#include "rtl.hpp"
#include "fsc.hpp"
#include "mm.hpp"
#include "mi.hpp"
#include "hal.hpp"
#include "vad_tree.hpp"
#include <assert.h>


EXPORTNUM(102) MMGLOBALDATA MmGlobalData = {
	&MiRetailRegion,
	&MiSystemPteRegion,
	&MiTotalPagesAvailable,
	MiPagesByUsage,
	&MiVadLock,
	(PVOID *)&MiVadRoot,
	(PVOID *)&MiVadHint,
	(PVOID *)&MiLastFree
};

BOOLEAN MmInitSystem()
{
	XboxType = static_cast<ConsoleType>(inl(KE_SYSTEM_TYPE));
	MiLayoutRetail = (XboxType == CONSOLE_XBOX);
	MiLayoutChihiro = (XboxType == CONSOLE_CHIHIRO);
	MiLayoutDevkit = (XboxType == CONSOLE_DEVKIT);

	ULONG SysMaxMem;
	HalReadWritePCISpace(0, 0, CPU_MAX_MEM, &SysMaxMem, sizeof(SysMaxMem), FALSE);
	MiHighestPage = (((SysMaxMem >> 24) + 1) << PAGE_SHIFT) - 1;
	NT_ASSERT((MiHighestPage == XBOX_HIGHEST_PHYSICAL_PAGE) ||
		(MiHighestPage == CHIHIRO_HIGHEST_PHYSICAL_PAGE) ||
		(MiHighestPage == MB256_HIGHEST_PHYSICAL_PAGE));

	// Set up general memory variables according to the xbe type and the amount of memory we have
	if (MiHighestPage == MB256_HIGHEST_PHYSICAL_PAGE) {
		MmSystemMaxMemory = MB256_MEMORY_SIZE;
		MiMaxContiguousPfn = MB256_CONTIGUOUS_MEMORY_LIMIT;
		MiNV2AInstancePage = MB256_INSTANCE_PHYSICAL_PAGE;
		MiPfnAddress = MB256_PFN_ADDRESS;
		if (MiLayoutDevkit) {
			// devkit with 256 MB
			MiDevkitUpperHalfShift = 1;
		}
	}
	else {
		if (MiLayoutChihiro) {
			// chihiro with 128 MB
			MiMaxContiguousPfn = CHIHIRO_CONTIGUOUS_MEMORY_LIMIT;
			MmSystemMaxMemory = CHIHIRO_MEMORY_SIZE;
			MiNV2AInstancePage = CHIHIRO_INSTANCE_PHYSICAL_PAGE;
			MiPfnAddress = CHIHIRO_PFN_ADDRESS;
		}
		else if (MiLayoutDevkit) {
			// If the devkit has only 64 MiB of ram, put all of its pages in the retail region
			if (MiHighestPage < X64M_PHYSICAL_PAGE) {
				MiDevkitPteRegion.PagesAvailable = &MiRetailRegion.PagesAvailable;
				MiDevkitPteRegion.AllocationRoutine = MiFindRetailPageFromFreeList;
			}
			else {
				MmSystemMaxMemory = CHIHIRO_MEMORY_SIZE;
			}
		}
	}

	// Calculate how large is the kernel image, so that we can keep its allocation and unmap all the other large pages we were booted with
	PIMAGE_DOS_HEADER dosHeader = reinterpret_cast<PIMAGE_DOS_HEADER>(KERNEL_BASE);
	PIMAGE_NT_HEADERS32 pNtHeader = reinterpret_cast<PIMAGE_NT_HEADERS32>(KERNEL_BASE + dosHeader->e_lfanew);
	DWORD KernelSize = ROUND_UP_4K(pNtHeader->OptionalHeader.SizeOfImage);

	// Sanity check: make sure our kernel size is below 4 MiB. A real uncompressed kernel is approximately 1.2 MiB large
	if ((KERNEL_BASE + KernelSize) > 0x80400000) {
		return FALSE;
	}

	MiInitPFN(BYTES_TO_PAGES(KernelSize));

	{
		// Write the PDEs of the WC (tiled) memory - no page tables
		ULONG TempPte = ValidKernelPteBits | PTE_PAGE_LARGE_MASK | SetPfn(WRITE_COMBINED_BASE);
		TempPte |= SetWriteCombine(TempPte);
		ULONG PdeNumber = PAGES_SPANNED_LARGE(WRITE_COMBINED_BASE, WRITE_COMBINED_SIZE);
		ULONG i = 0;
		for (PMMPTE Pte = GetPdeAddress(WRITE_COMBINED_BASE); i < PdeNumber; ++i) {
			WritePte(Pte, TempPte);
			TempPte += PAGE_LARGE_SIZE;
			++Pte;
		}

		// Write the PDEs of the UC memory region - no page tables
		TempPte = ValidKernelPteBits | PTE_PAGE_LARGE_MASK | DisableCachingBits | SetPfn(UNCACHED_BASE);
		PdeNumber = PAGES_SPANNED_LARGE(UNCACHED_BASE, UNCACHED_SIZE);
		i = 0;
		for (PMMPTE Pte = GetPdeAddress(UNCACHED_BASE); i < PdeNumber; ++i) {
			WritePte(Pte, TempPte);
			TempPte += PAGE_LARGE_SIZE;
			++Pte;
		}
	}

	{
		// Unmap the ram window starting at address zero
		for (PMMPTE Pte = GetPdeAddress(0), PteEnd = GetPdeAddress(MmSystemMaxMemory - 1); Pte <= PteEnd; ++Pte) {
			WriteZeroPte(Pte);
		}
	}

	// We have changed the memory mappings so flush the tlb now
	MiFlushEntireTlb();

	KiPcr.PrcbData.DpcStack = MmCreateKernelStack(KERNEL_STACK_SIZE, FALSE);
	if (KiPcr.PrcbData.DpcStack == nullptr) {
		return FALSE;
	}

	if (!ExInitializePool()){
		return FALSE;
	}

	if (!NT_SUCCESS(FscSetCacheSize(16))) {
		return FALSE;
	}

	// Tested on hw: the VADs track the user region up to HIGHEST_VAD_ADDRESS and not up to HIGHEST_USER_ADDRESS like it might seem
	if (InsertVADNode(LOWEST_USER_ADDRESS, HIGHEST_VAD_ADDRESS + 1 - LOWEST_USER_ADDRESS, Free, PAGE_NOACCESS) == FALSE) {
		return FALSE;
	}

	MiLastFree = MiVadHint = MiFirstVad;

	return TRUE;
}

EXPORTNUM(165) PVOID XBOXAPI MmAllocateContiguousMemory
(
	ULONG NumberOfBytes
)
{
	return MmAllocateContiguousMemoryEx(NumberOfBytes, 0, MAXULONG_PTR, 0, PAGE_READWRITE);
}

EXPORTNUM(166) PVOID XBOXAPI MmAllocateContiguousMemoryEx
(
	ULONG NumberOfBytes,
	PHYSICAL_ADDRESS LowestAcceptableAddress,
	PHYSICAL_ADDRESS HighestAcceptableAddress,
	ULONG Alignment,
	ULONG ProtectionType
)
{
	MMPTE TempPte;
	if (!NumberOfBytes || (MiConvertPageToSystemPtePermissions(ProtectionType, &TempPte) == FALSE)) {
		return nullptr;
	}

	ULONG NumberOfPages = BYTES_TO_PAGES(NumberOfBytes);
	ULONG LowestPfn = LowestAcceptableAddress >> PAGE_SHIFT;
	ULONG HighestPfn = HighestAcceptableAddress >> PAGE_SHIFT;
	ULONG PfnAlignment = Alignment >> PAGE_SHIFT;

	if (HighestPfn > MiMaxContiguousPfn) { HighestPfn = MiMaxContiguousPfn; }
	if (LowestPfn > HighestPfn) { LowestPfn = HighestPfn; }
	if (!PfnAlignment) { PfnAlignment = 1; }

	KIRQL OldIrql = MiLock();

	if (NumberOfPages > MiRetailRegion.PagesAvailable) {
		MiUnlock(OldIrql);
		return nullptr;
	}

	// Aligned size to subtract from next aligned PFN to reach previous aligned PFN
	ULONG AlignedSizeToSubtract = ROUND_UP(NumberOfPages, PfnAlignment) - NumberOfPages + 1;
	ULONG CurrentPfn = HighestPfn + 1, FoundPages = 0;
	CurrentPfn = ROUND_DOWN(CurrentPfn, PfnAlignment) - AlignedSizeToSubtract;

	while ((LONG)CurrentPfn >= (LONG)LowestPfn) {
		PXBOX_PFN Pf = GetPfnElement(CurrentPfn);

		// Exclude any page used for contiguous allocations and those that are locked
		if ((Pf->Pte.Hw & PTE_VALID_MASK) || (Pf->Busy.Busy && Pf->Busy.LockCount)) {
			FoundPages = 0;
			CurrentPfn = ROUND_DOWN(CurrentPfn, PfnAlignment) - AlignedSizeToSubtract;
			continue;
		}

		// This page is either free or a non-contiguous allocation that is not locked. Basically, any allocation
		// done by NtAllocateVirtualMemory, ExAllocatePoolWithTag, MmAllocateSystemMemory, MmCreateKernelStack
		// and MmDbgAllocateMemory are usable here
		++FoundPages;
		if (FoundPages == NumberOfPages) {
			break;
		}

		--CurrentPfn;
	}

	if (FoundPages != NumberOfPages) {
		MiUnlock(OldIrql);
		return nullptr;
	}

	// Allocate any free pages we found in the range to avoid relocating them later
	ULONG StartPfn = CurrentPfn;
	XBOX_PFN TempPfn;
	FoundPages = 0;
	for (ULONG i = 0; i < NumberOfPages; ++i) {
		PXBOX_PFN Pf = GetPfnElement(CurrentPfn);

		if (Pf->Busy.Busy == 0) {
			ULONG TempAddr = CONTIGUOUS_MEMORY_BASE + (CurrentPfn << PAGE_SHIFT);
			NT_ASSERT((GetPdeAddress(TempAddr)->Hw & PTE_VALID_MASK) == 1);
			TempPfn.Pte.Hw = TempPte.Hw | SetPfn(TempAddr) |
				(i == (NumberOfPages - 1) ? PTE_GUARD_END_MASK : 0);
			MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
			*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
			++MiPagesByUsage[Contiguous];
			++FoundPages;
		}
		++CurrentPfn;
	}

	// If we haven't allocated all requested pages, relocate the remaining busy pages in the range
	if (FoundPages != NumberOfPages) {
		CurrentPfn = StartPfn;

		for (ULONG i = 0; i < NumberOfPages; ++i) {
			PXBOX_PFN Pf = GetPfnElement(CurrentPfn);

			if ((Pf->Pte.Hw & PTE_VALID_MASK) == 0) {
				ULONG TempAddr = CONTIGUOUS_MEMORY_BASE + (CurrentPfn << PAGE_SHIFT);
				TempPfn.Pte.Hw = TempPte.Hw | SetPfn(TempAddr) |
					(i == (NumberOfPages - 1) ? PTE_GUARD_END_MASK : 0);
				MiRelocateBusyPage(CurrentPfn);
				*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
				++MiPagesByUsage[Contiguous];
				++FoundPages;
			}
			++CurrentPfn;
		}
		NT_ASSERT(FoundPages == NumberOfPages);
	}

	MiUnlock(OldIrql);

	return ConvertPfnToContiguous(StartPfn);
}

EXPORTNUM(167) PVOID XBOXAPI MmAllocateSystemMemory
(
	ULONG NumberOfBytes,
	ULONG Protect
)
{
	return MiAllocateSystemMemory(NumberOfBytes, Protect, SystemMemory, FALSE);
}

// Source: Cxbx-Reloaded
EXPORTNUM(168) PVOID XBOXAPI MmClaimGpuInstanceMemory
(
	SIZE_T NumberOfBytes,
	SIZE_T *NumberOfPaddingBytes
)
{
	// Note that, even though devkits have 128 MiB, there's no need to have a different case for those, since the instance
	// memory is still located 0x10000 bytes from the top of memory just like retail consoles
	// NOTE: we are lying here for 256 MiB systems, as NumberOfPaddingBytes is supposed to be the number of bytes to skip to reach
	// the instance memory from the memory top, which would be 0x90000000. However, placing the instance memory above 128 MiB seems
	// to break accessing it, so we will calculate the value from 0x88000000 instead

	if (MiLayoutChihiro) {
		*NumberOfPaddingBytes = 0;
	}
	else {
		*NumberOfPaddingBytes = 0x10000;
	}

	if (NumberOfBytes != MAXULONG_PTR) {
		KIRQL OldIrql = MiLock();

		NumberOfBytes = ROUND_UP_4K(NumberOfBytes);

		// This check is necessary because some games (e.g. Halo) call this twice but they provide the same size, meaning that we don't need
		// to change anything
		if (NumberOfBytes != MiNV2AInstanceMemoryBytes) {
			PFN Pfn = MiNV2AInstancePage + NV2A_INSTANCE_PAGE_COUNT - (ROUND_UP_4K(MiNV2AInstanceMemoryBytes) >> PAGE_SHIFT);
			PFN PfnEnd = MiNV2AInstancePage + NV2A_INSTANCE_PAGE_COUNT - (NumberOfBytes >> PAGE_SHIFT) - 1;

			while (Pfn <= PfnEnd) {
				MiInsertPageInFreeList(Pfn);
				MiFlushTlbForPage(ConvertPfnToContiguous(Pfn));
				++Pfn;
			}

			if (MiLayoutDevkit && (MmSystemMaxMemory == CHIHIRO_MEMORY_SIZE)) {
				// Devkits have also another nv2a instance memory at the top of memory, so free also that
				// 3fe0: nv2a; 3ff0: pfn; 4000 + 3fe0: nv2a; 4000 + 3fe0 + 10: free

				Pfn += (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift);
				PfnEnd += (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift);

				while (Pfn <= PfnEnd) {
					MiInsertPageInFreeList(Pfn);
					MiFlushTlbForPage(ConvertPfnToContiguous(Pfn));
					++Pfn;
				}
			}
			MiNV2AInstanceMemoryBytes = NumberOfBytes;
		}

		MiUnlock(OldIrql);
	}

	if (MmSystemMaxMemory == MB256_MEMORY_SIZE) {
		return ConvertPfnToContiguous(MB256_PFN_DATABASE_PHYSICAL_PAGE);
	}
	else {
		return ConvertPfnToContiguous(MiHighestPage + 1) - *NumberOfPaddingBytes;
	}
}

EXPORTNUM(169) PVOID XBOXAPI MmCreateKernelStack
(
	ULONG NumberOfBytes,
	BOOLEAN DebuggerThread
)
{
	return MiAllocateSystemMemory(NumberOfBytes, PAGE_READWRITE, DebuggerThread ? Debugger : Stack, TRUE);
}

EXPORTNUM(170) VOID XBOXAPI MmDeleteKernelStack
(
	PVOID StackBase,
	PVOID StackLimit
)
{
	ULONG StackSize = (ULONG_PTR)StackBase - (ULONG_PTR)StackLimit + PAGE_SIZE;
	PVOID StackBottom = (PVOID)((ULONG_PTR)StackBase - StackSize);
	MiFreeSystemMemory(StackBottom, StackSize);
}

EXPORTNUM(171) VOID XBOXAPI MmFreeContiguousMemory
(
	PVOID BaseAddress
)
{
	NT_ASSERT(IS_PHYSICAL_ADDRESS(BaseAddress));

	KIRQL OldIrql = MiLock();

	ULONG Stop = FALSE;
	PFN_NUMBER Pfn = GetPfnFromContiguous(BaseAddress);

	while (!Stop) {
		PXBOX_PFN Pf = GetPfnElement(Pfn);
		NT_ASSERT((Pf->Pte.Hw & PTE_VALID_MASK) == 1);
		Stop = Pf->Pte.Hw & PTE_GUARD_END_MASK;
		MiInsertPageInFreeList(Pfn);
		MiFlushTlbForPage(ConvertPfnToContiguous(Pfn));
		++Pfn;
	}

	MiUnlock(OldIrql);
}

EXPORTNUM(172) ULONG XBOXAPI MmFreeSystemMemory
(
	PVOID BaseAddress,
	ULONG NumberOfBytes
)
{
	return MiFreeSystemMemory(BaseAddress, NumberOfBytes);
}

EXPORTNUM(173) PHYSICAL_ADDRESS XBOXAPI MmGetPhysicalAddress
(
	PVOID BaseAddress
)
{
	// NOTE: this function can be called at any IRQL, so we don't lock Mm here

	PMMPTE Pde = GetPdeAddress(BaseAddress);
	if (Pde->Hw & PTE_VALID_MASK) {
		if (Pde->Hw & PTE_PAGE_LARGE_MASK) {
			return (Pde->Hw & ~PAGE_LARGE_MASK) | BYTE_LARGE_OFFSET(BaseAddress);
		}
		Pde = GetPteAddress(BaseAddress);
		if (Pde->Hw & PTE_VALID_MASK) {
			return (Pde->Hw & ~PAGE_MASK) | BYTE_OFFSET(BaseAddress);
		}
	}

	return NULL;
}

EXPORTNUM(174) BOOLEAN XBOXAPI MmIsAddressValid
(
	PVOID   VirtualAddress
)
{
	// NOTTE: the xbox kernel does not raise the IRQL in this function, so we don't lock Mm here

	PMMPTE Pte = GetPdeAddress(VirtualAddress);
	if ((Pte->Hw & PTE_VALID_MASK) == 0) { // invalid pde -> addr is invalid
		return FALSE;
	}

	if (Pte->Hw & PTE_PAGE_LARGE_MASK) { // addr is backed by a large page
		return TRUE;
	}

	Pte = GetPteAddress(VirtualAddress);
	if ((Pte->Hw & PTE_VALID_MASK) == 0) { // invalid pte -> addr is invalid
		return FALSE;
	}

	return TRUE;
}

EXPORTNUM(175) VOID XBOXAPI MmLockUnlockBufferPages
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes,
	BOOLEAN UnlockPages
)
{
	KIRQL OldIrql = MiLock();

	if (!IS_PHYSICAL_ADDRESS(BaseAddress) && // always excluded by MmAllocateContiguousMemoryEx
		((GetPdeAddress(BaseAddress)->Hw & PTE_PAGE_LARGE_MASK) == 0)) { // WC or UC memory

		PMMPTE Pte = GetPteAddress(BaseAddress);
		PMMPTE PteEnd = GetPteAddress((PCHAR)BaseAddress + NumberOfBytes - 1);

		while (Pte <= PteEnd) {
			PFN_NUMBER Pfn = GetPfnFromContiguous(Pte->Hw);

			if (Pfn <= MiHighestPage) {
				PXBOX_PFN Pf = GetPfnElement(Pfn);
				if (UnlockPages) {
					NT_ASSERT(Pf->Busy.LockCount != 0);
					Pf->Busy.LockCount -= LOCK_COUNT_UNIT;
				}
				else {
					NT_ASSERT(Pf->Busy.LockCount != LOCK_COUNT_MAX);
					Pf->Busy.LockCount += LOCK_COUNT_UNIT;
				}
			}
			++Pte;
		}
	}

	MiUnlock(OldIrql);
}

EXPORTNUM(176) VOID XBOXAPI MmLockUnlockPhysicalPage
(
	ULONG_PTR PhysicalAddress,
	BOOLEAN UnlockPage
)
{
	KIRQL OldIrql = MiLock();

	PFN_NUMBER Pfn = PhysicalAddress >> PAGE_SHIFT;

	if (((GetPfnElement(Pfn)->Pte.Hw & PTE_VALID_MASK) == 0) && // always excluded by MmAllocateContiguousMemoryEx
		(Pfn <= MiHighestPage)) { // mapped by MmMapIoSpace

		PXBOX_PFN Pf = GetPfnElement(Pfn);
		if (UnlockPage) {
			NT_ASSERT(Pf->Busy.LockCount != 0);
			Pf->Busy.LockCount -= LOCK_COUNT_UNIT;
		}
		else {
			NT_ASSERT(Pf->Busy.LockCount != LOCK_COUNT_MAX);
			Pf->Busy.LockCount += LOCK_COUNT_UNIT;
		}
	}

	MiUnlock(OldIrql);
}

EXPORTNUM(177) PVOID XBOXAPI MmMapIoSpace
(
	ULONG_PTR PhysicalAddress,
	SIZE_T NumberOfBytes,
	ULONG Protect
)
{
	MMPTE TempPte;
	if (!NumberOfBytes || !MiConvertPageToSystemPtePermissions(Protect, &TempPte)) {
		return nullptr;
	}

	// If the physical address is for the NV2A tiled memory or for the device MMIO regions, then these addresses are already
	// identity-mapped by MmInitSystem at boot, and the virtual address is the physical address itself
	if ((Protect == (PAGE_READWRITE | PAGE_WRITECOMBINE)) &&
		((PhysicalAddress >= WRITE_COMBINED_BASE) && ((PhysicalAddress + (NumberOfBytes - 1)) <= WRITE_COMBINED_END))) {
		return (PVOID)PhysicalAddress;
	}

	if ((Protect == (PAGE_READWRITE | PAGE_NOCACHE)) &&
		((PhysicalAddress >= UNCACHED_BASE) && ((PhysicalAddress + (NumberOfBytes - 1)) <= UNCACHED_END))) {
		return (PVOID)PhysicalAddress;
	}

	ULONG NumberOfPages = PAGES_SPANNED(PhysicalAddress, NumberOfBytes);

	KIRQL OldIrql = MiLock();

	PMMPTE Pte = MiReservePtes(&MiSystemPteRegion, NumberOfPages);
	if (Pte == nullptr) {
		MiUnlock(OldIrql);
		return nullptr;
	}

	PMMPTE PteEnd = Pte + NumberOfPages - 1, StartPte = Pte;
	ULONG_PTR BaseAddress = ROUND_DOWN_4K(PhysicalAddress);

	while (Pte <= PteEnd) {
		Pte->Hw = BaseAddress | TempPte.Hw; // identity maps all physical pages
		BaseAddress += PAGE_SIZE;
		++Pte;
	}

	MiUnlock(OldIrql);

	return (PVOID)(GetVAddrMappedByPte(StartPte) + BYTE_OFFSET(PhysicalAddress));
}

EXPORTNUM(178) VOID XBOXAPI MmPersistContiguousMemory
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes,
	BOOLEAN Persist
)
{
	NT_ASSERT(IS_PHYSICAL_ADDRESS(BaseAddress));

	KIRQL OldIrql = MiLock();

	PMMPTE Pte = GetPteAddress(BaseAddress);
	PMMPTE PteEnd = GetPteAddress((PBYTE)BaseAddress + NumberOfBytes - 1);

	while (Pte <= PteEnd) {
		NT_ASSERT(Pte->Hw & PTE_VALID_MASK);
		Pte->Hw = (Pte->Hw & ~PTE_PERSIST_MASK) | ((ULONG)!!Persist << 10);
		++Pte;
	}

	MiUnlock(OldIrql);
}

EXPORTNUM(179) ULONG XBOXAPI MmQueryAddressProtect
(
	PVOID VirtualAddress
)
{
	KIRQL OldIrql = MiLock();

	ULONG Protect = 0;
	PMMPTE Pte = GetPdeAddress(VirtualAddress);

	if (Pte->Hw & PTE_VALID_MASK) {
		if (!(Pte->Hw & PTE_PAGE_LARGE_MASK)) {
			Pte = GetPteAddress(VirtualAddress);

			if ((Pte->Hw & PTE_VALID_MASK) || // valid page
				(Pte->Hw && ((ULONG_PTR)VirtualAddress <= HIGHEST_USER_ADDRESS))) { // guard page
				Protect = MiConvertPteToPagePermissions(Pte->Hw);
			}
		}
		else {
			Protect = MiConvertPteToPagePermissions(Pte->Hw); // large page
		}
	}

	MiUnlock(OldIrql);

	return Protect;
}

EXPORTNUM(180) SIZE_T XBOXAPI MmQueryAllocationSize
(
	PVOID BaseAddress
)
{
	NT_ASSERT(IS_PHYSICAL_ADDRESS(BaseAddress) || IS_SYSTEM_ADDRESS(BaseAddress) || IS_DEVKIT_ADDRESS(BaseAddress));

	KIRQL OldIrql = MiLock();

	ULONG Stop = FALSE, NumberOfPages = 0;
	PMMPTE Pte = GetPteAddress(BaseAddress);

	while (!Stop) {
		Stop = Pte->Hw & PTE_GUARD_END_MASK;
		++Pte;
		++NumberOfPages;
	}

	MiUnlock(OldIrql);

	return NumberOfPages << PAGE_SHIFT;
}

EXPORTNUM(181) NTSTATUS XBOXAPI MmQueryStatistics
(
	PMM_STATISTICS MemoryStatistics
)
{
	if (!MemoryStatistics || (MemoryStatistics->Length != sizeof(MM_STATISTICS))) {
		return STATUS_INVALID_PARAMETER;
	}

	KIRQL OldIrql = MiLock();

	MemoryStatistics->TotalPhysicalPages = MmSystemMaxMemory >> PAGE_SHIFT;
	MemoryStatistics->AvailablePages = MiRetailRegion.PagesAvailable + ((MiLayoutDevkit && MiAllowNonDebuggerOnTop64MiB) ? MiDevkitRegion.PagesAvailable : 0);
	MemoryStatistics->VirtualMemoryBytesCommitted = (MiPagesByUsage[VirtualMemory] + MiPagesByUsage[Image]) << PAGE_SHIFT;
	MemoryStatistics->VirtualMemoryBytesReserved = MiVirtualMemoryBytesReserved;
	MemoryStatistics->CachePagesCommitted = MiPagesByUsage[Cache];
	MemoryStatistics->PoolPagesCommitted = MiPagesByUsage[Pool];
	MemoryStatistics->StackPagesCommitted = MiPagesByUsage[Stack];
	MemoryStatistics->ImagePagesCommitted = MiPagesByUsage[Image];

	MiUnlock(OldIrql);

	return STATUS_SUCCESS;
}

EXPORTNUM(182) VOID XBOXAPI MmSetAddressProtect
(
	PVOID BaseAddress,
	ULONG NumberOfBytes,
	ULONG NewProtect
)
{
	NT_ASSERT(IS_PHYSICAL_ADDRESS(BaseAddress) || IS_SYSTEM_ADDRESS(BaseAddress));

	MMPTE TempPte;
	if (!NumberOfBytes || !MiConvertPageToSystemPtePermissions(NewProtect, &TempPte)) {
		return;
	}

	KIRQL OldIrql = MiLock();

	PMMPTE Pte = GetPteAddress(BaseAddress);
	PMMPTE PteEnd = GetPteAddress((PBYTE)BaseAddress + NumberOfBytes - 1);

	while (Pte <= PteEnd) {
		if ((Pte->Hw & PTE_SYSTEM_PROTECTION_MASK) != TempPte.Hw) {
			Pte->Hw = ((Pte->Hw & ~PTE_SYSTEM_PROTECTION_MASK) | TempPte.Hw);
			MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
		}
		++Pte;
	}

	MiUnlock(OldIrql);
}

EXPORTNUM(183) VOID XBOXAPI MmUnmapIoSpace
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes
)
{
	if (IS_SYSTEM_ADDRESS(BaseAddress)) { // only unmap allocations made by MmMapIoSpace
		KIRQL OldIrql = MiLock();

		ULONG NumberOfPages = PAGES_SPANNED(BaseAddress, NumberOfBytes);
		PMMPTE Pte = GetPteAddress(BaseAddress), PteEnd = Pte + NumberOfPages - 1, StartPte = Pte;

		while (Pte <= PteEnd) {
			WriteZeroPte(Pte);
			MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
			++Pte;
		}

		MiReleasePtes(&MiSystemPteRegion, StartPte, NumberOfPages);

		MiUnlock(OldIrql);
	}
}

EXPORTNUM(374) PVOID XBOXAPI MmDbgAllocateMemory
(
	SIZE_T NumberOfBytes,
	ULONG Protect
)
{
	return MiAllocateSystemMemory(NumberOfBytes, Protect, Debugger, FALSE);
}

EXPORTNUM(375) ULONG XBOXAPI MmDbgFreeMemory
(
	PVOID BaseAddress,
	SIZE_T NumberOfBytes
)
{
	return MiFreeSystemMemory(BaseAddress, NumberOfBytes);
}

EXPORTNUM(376) ULONG XBOXAPI MmDbgQueryAvailablePages()
{
	return *MiDevkitPteRegion.PagesAvailable;
}

EXPORTNUM(377) VOID XBOXAPI MmDbgReleaseAddress
(
	PVOID VirtualAddress,
	PULONG Opaque
)
{
	NT_ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

	PMMPTE InputPte = (PMMPTE)Opaque;
	if (InputPte->Hw) {
		PMMPTE Pte = GetPdeAddress(VirtualAddress);
		if ((Pte->Hw & PTE_PAGE_LARGE_MASK) == 0) {
			Pte = GetPteAddress(VirtualAddress);
		}
		WritePte(Pte, InputPte->Hw);
		MiFlushTlbForPage(VirtualAddress);
	}
}

EXPORTNUM(378) PVOID XBOXAPI MmDbgWriteCheck
(
	PVOID VirtualAddress,
	PULONG Opaque
)
{
	NT_ASSERT(KeGetCurrentIrql() >= DISPATCH_LEVEL);

	PMMPTE InputPte = (PMMPTE)Opaque;
	if (!MmIsAddressValid(VirtualAddress)) {
		InputPte->Hw = 0;
		return nullptr;
	}

	PMMPTE Pte = GetPdeAddress(VirtualAddress);
	if ((Pte->Hw & PTE_PAGE_LARGE_MASK) == 0) {
		Pte = GetPteAddress(VirtualAddress);
	}

	if ((Pte->Hw & PTE_WRITE_MASK) == 0) {
		InputPte->Hw = Pte->Hw;
		Pte->Hw |= PTE_WRITE_MASK;
		MiFlushTlbForPage(VirtualAddress);
	}

	return VirtualAddress;
}
