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

#include "mi.hpp"
#include "rtl.hpp"
#include "fsc.hpp"
#include <string.h>
#include <assert.h>


 // clang-format off
VOID MiFlushEntireTlb()
{
	__asm {
		mov eax, cr3
		mov cr3, eax
	}
}

VOID MiFlushTlbForPage(PVOID Addr)
{
	__asm {
		mov ecx, Addr
		invlpg [ecx]
	}
}
// clang-format on

VOID MiInitPFN(ULONG PagesNeededForKernel)
{
	ULONG TempPte;
	XBOX_PFN TempPfn;
	ULONG TempAddr;

	// Mark all the entries in the PFN database as free
	PFN DatabasePfn, DatabasePfnEnd, DatabasePfnSize;
	{
		if (MiHighestPage == MB256_HIGHEST_PHYSICAL_PAGE) {
			DatabasePfn = ((ULONG_PTR)MiPfnAddress - PHYSICAL_MAP_BASE) >> PAGE_SHIFT;
			DatabasePfnEnd = (((ULONG_PTR)MiPfnAddress - PHYSICAL_MAP_BASE) >> PAGE_SHIFT) + 64 - 1;
		}
		else if (MiLayoutRetail) {
			DatabasePfn = XBOX_PFN_DATABASE_PHYSICAL_PAGE;
			DatabasePfnEnd = XBOX_PFN_DATABASE_PHYSICAL_PAGE + 16 - 1;
		}
		else if (MiLayoutDevkit) {
			DatabasePfn = XBOX_PFN_DATABASE_PHYSICAL_PAGE;
			DatabasePfnEnd = XBOX_PFN_DATABASE_PHYSICAL_PAGE + (MiHighestPage > X64M_PHYSICAL_PAGE ? 32 : 16) - 1;
		}
		else {
			DatabasePfn = CHIHIRO_PFN_DATABASE_PHYSICAL_PAGE;
			DatabasePfnEnd = CHIHIRO_PFN_DATABASE_PHYSICAL_PAGE + 32 - 1;
		}
		DatabasePfnSize = DatabasePfnEnd + 1 - DatabasePfn;

		// Clear all entries of the PFN to set all page tables in the contiguous region as empty
		RtlFillMemoryUlong(
			(PVOID)(CONTIGUOUS_MEMORY_BASE + (DatabasePfn << PAGE_SHIFT)),
			DatabasePfnSize << PAGE_SHIFT,
			0);

		MiInsertPageRangeInFreeListNoBusy(0, MiHighestPage);
	}

	{
		// Convert the very first PFN used for D3D to a PTE
		TempAddr = CONTIGUOUS_MEMORY_BASE;
		TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | PTE_GUARD_END_MASK | SetPfn(TempAddr);
		MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
		*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
		++MiPagesByUsage[Contiguous];
	}

	{
		// Convert the PFN used for the page directory to a PTE
		TempAddr = CONTIGUOUS_MEMORY_BASE + PAGE_DIRECTORY_PHYSICAL_ADDRESS;
		TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | PTE_GUARD_END_MASK | SetPfn(TempAddr);
		MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
		*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
		++MiPagesByUsage[Contiguous];
	}

	{
		// Convert the PFNs used for the kernel to PTEs
		for (ULONG i = 0; i < PagesNeededForKernel; ++i) {
			TempAddr = KERNEL_BASE + (i << PAGE_SHIFT);
			TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | SetPfn(TempAddr) |
				(i == (PagesNeededForKernel - 1) ? PTE_GUARD_END_MASK : 0);
			MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
			*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
			++MiPagesByUsage[Contiguous];
		}
	}

	{
		// Convert the PFNs used for the PFN database to PTEs
		for (ULONG i = 0; i < DatabasePfnSize; ++i) {
			TempAddr = (ULONG)ConvertPfnToContiguous(DatabasePfn) + (i << PAGE_SHIFT);
			TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | SetPfn(TempAddr) |
				(i == (DatabasePfnSize - 1) ? PTE_GUARD_END_MASK : 0);
			MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
			*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
			++MiPagesByUsage[Unknown];
		}
	}

	{
		// Convert the PFNs used for the NV2A instance memory to PTEs
		PFN Nv2aPfn, Nv2aPfnEnd, Nv2aPfnSize;
		if (MiHighestPage == MB256_HIGHEST_PHYSICAL_PAGE) {
			Nv2aPfn = MiNV2AInstancePage;
			Nv2aPfnEnd = MiNV2AInstancePage + NV2A_INSTANCE_PAGE_COUNT - 1;
		}
		else if (MiLayoutRetail || MiLayoutDevkit) {
			Nv2aPfn = XBOX_INSTANCE_PHYSICAL_PAGE;
			Nv2aPfnEnd = XBOX_INSTANCE_PHYSICAL_PAGE + NV2A_INSTANCE_PAGE_COUNT - 1;
		}
		else {
			Nv2aPfn = CHIHIRO_INSTANCE_PHYSICAL_PAGE;
			Nv2aPfnEnd = CHIHIRO_INSTANCE_PHYSICAL_PAGE + NV2A_INSTANCE_PAGE_COUNT - 1;
		}
		Nv2aPfnSize = Nv2aPfnEnd + 1 - Nv2aPfn;

		for (ULONG i = 0; i < Nv2aPfnSize; ++i) {
			TempAddr = (ULONG)ConvertPfnToContiguous(Nv2aPfn) + (i << PAGE_SHIFT);
			TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | SetPfn(TempAddr) |
				(i == (Nv2aPfnSize - 1) ? PTE_GUARD_END_MASK : 0);
			MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
			*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
			++MiPagesByUsage[Contiguous];
		}

		if (MiLayoutDevkit && (MmSystemMaxMemory == CHIHIRO_MEMORY_SIZE)) {
			// Devkits have two nv2a instance memory, another one at the top of the second 64 MiB block

			Nv2aPfn += (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift);
			Nv2aPfnEnd += (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift);
			Nv2aPfnSize = Nv2aPfnEnd + 1 - Nv2aPfn;

			for (ULONG i = 0; i < Nv2aPfnSize; ++i) {
				TempAddr = (ULONG)ConvertPfnToContiguous(Nv2aPfn) + (i << PAGE_SHIFT);
				TempPfn.Pte.Hw = ValidKernelPteBits | PTE_PERSIST_MASK | SetPfn(TempAddr) |
					(i == (Nv2aPfnSize - 1) ? PTE_GUARD_END_MASK : 0);
				MiRemovePageFromFreeList(GetPfnFromContiguous(TempAddr));
				*GetPfnElement(GetPfnFromContiguous(TempAddr)) = TempPfn;
				++MiPagesByUsage[Contiguous];
			}
		}
	}

	{
		// Map all PDEs of the contiguous region to point to the PFN database. This way, the PFN database itself will act
		// as the page tables mapping all contiguous allocations
		// NOTE: this must happen after the PTEs of the pt have been written, because writing the new PDE invalidates the
		// large page the kernel is currently using. Otherwise, if some kernel code resides on a 4K page that was
		// not yet cached in the TLB, it will cause a page fault
		MMPTE TempPde = { .Hw = ValidKernelPdeBits | SetPfn(DatabasePfn << PAGE_SHIFT)};
		for (ULONG i = 0; i < DatabasePfnSize; ++i) {
			PMMPTE Pde = GetPdeAddress(CONTIGUOUS_MEMORY_BASE) + i * 4;
			WritePte(Pde, TempPde.Hw + (i << PAGE_SHIFT));
		}
	}
}

VOID MiRelocateBusyPage(PFN_NUMBER Pfn)
{
	PXBOX_PFN OldPf = GetPfnElement(Pfn);

	NT_ASSERT(OldPf->Busy.Busy == 1);
	NT_ASSERT(OldPf->Busy.LockCount == 0);

	PMMPTE PteToRelocate = nullptr;
	if ((OldPf->Busy.BusyType == VirtualPageTable) || (OldPf->Busy.BusyType == SystemPageTable)) {
		// Scan the page directory until we find the PDE that maps the page table to relocate
		PMMPTE Pde = GetPdeAddress((OldPf->Busy.BusyType == VirtualPageTable) ? LOWEST_USER_ADDRESS : SYSTEM_MEMORY_BASE);
		while (true) {
			if ((Pde->Hw & PTE_VALID_MASK) && ((Pde->Hw >> PAGE_SHIFT) == Pfn)) {
				PteToRelocate = Pde;
				break;
			}
			++Pde;
			NT_ASSERT(Pde <= GetPdeAddress((OldPf->Busy.BusyType == VirtualPageTable) ? HIGHEST_USER_ADDRESS : SYSTEM_MEMORY_END));
		}
	}
	else if (OldPf->Busy.BusyType == Cache) {
		// FscCache.Index is the index of the cache page in the global FscCacheElementArray
		ULONG_PTR Addr = ROUND_DOWN_4K(FscCacheElementArray[OldPf->FscCache.Index].CacheBuffer);
		PteToRelocate = GetPteAddress(Addr);
	}
	else {
		// The general idea here is to scan the page directory for the PDEs that map valid page tables in
		// the memory region, then find the offset of the PTE in the page table and check if it matches
		// the PFN we are looking for

		ULONG RegionStart, RegionEnd;
		bool CanHaveGuardPage = false;
		if ((OldPf->Busy.BusyType == Image) || (OldPf->Busy.BusyType == VirtualMemory)) {
			RegionStart = LOWEST_USER_ADDRESS;
			RegionEnd = HIGHEST_USER_ADDRESS;
			CanHaveGuardPage = true;
		}
		else if (OldPf->Busy.BusyType == Debugger) {
			RegionStart = DEVKIT_MEMORY_BASE;
			RegionEnd = DEVKIT_MEMORY_END;
		}
		else {
			NT_ASSERT((OldPf->Busy.BusyType != Unknown) && (OldPf->Busy.BusyType != Contiguous) && (OldPf->Busy.BusyType != Max));
			NT_ASSERT((OldPf->Busy.BusyType == Pool) || (OldPf->Busy.BusyType == Stack) || (OldPf->Busy.BusyType == SystemMemory));
			RegionStart = SYSTEM_MEMORY_BASE;
			RegionEnd = SYSTEM_MEMORY_END;
		}

		PMMPTE Pde = GetPdeAddress(RegionStart);
		while (true) {

			if (Pde->Hw & PTE_VALID_MASK) {
				PMMPTE TempPte = (PMMPTE)GetVAddrMappedByPte(Pde) + OldPf->Busy.PteIndex;

				NT_ASSERT(((TempPte->Hw >> PAGE_SHIFT) & ~0xFFFF) == 0); // not a contiguous PFN
				if ((CanHaveGuardPage ? TempPte->Hw : (TempPte->Hw & PTE_VALID_MASK)) &&
					((TempPte->Hw >> PAGE_SHIFT) == Pfn)) {
					PteToRelocate = TempPte;
					break;
				}
			}
			++Pde;
			NT_ASSERT(Pde <= GetPdeAddress(RegionEnd));
		}
	}

	if (!PteToRelocate) {
		KeBugCheckEx(PAGE_NOT_FOUND, Pfn, OldPf->Pte.Hw, 0, 0);
	}

	// Find a new page to copy the old page to
	PFN_NUMBER NewPfn = MiAllowNonDebuggerOnTop64MiB ? MiFindAnyPageFromFreeList() : MiFindRetailPageFromFreeList();
	PXBOX_PFN NewPf = MiRemovePageFromFreeList(NewPfn);

	// Temporarily map the new page in the contiguous region so that we can copy to it the old page
	*(volatile ULONG *)(&NewPf->Pte.Hw) = ValidKernelPteBits | SetPfn(ConvertPfnToContiguous(NewPfn));

	PCHAR OldAddr = (PCHAR)GetVAddrMappedByPte(PteToRelocate);
	PCHAR NewAddr = ConvertPfnToContiguous(NewPfn);

	disable();
	memcpy(NewAddr, OldAddr, PAGE_SIZE);
	// Update the PTE of the old page to point to the new PFN we have allocated
	PteToRelocate->Hw = (PteToRelocate->Hw & PAGE_MASK) | (NewPfn << PAGE_SHIFT);
	if ((OldPf->Busy.BusyType == VirtualPageTable) || (OldPf->Busy.BusyType == SystemPageTable)) {
		MiFlushEntireTlb();
	}
	else {
		MiFlushTlbForPage(OldAddr);
	}
	enable();

	// Update the old PFN with the new PFN
	NewPf->Busy = OldPf->Busy;

	// Flush the temporary TLB mapping created above
	MiFlushTlbForPage(ConvertPfnToContiguous(NewPfn));
}

PageType MiInsertPageInFreeListNoBusy(PFN_NUMBER Pfn)
{
	/*
	* Example of adding and removing PFN 0 and 4 to list 0
	* head f=end,b=end                            empty
	* head f=0,b=0 -> 0 f=end,b=end               add PFN 0
	* head f=0,b=4 -> 0 f=4,b=end -> 4 f=end,b=0  add PFN 4
	* head f=0,b=0 -> 0 f=end,b=end               remove PFN 4
	* head f=end,b=end                            remove PFN 0
	*/

	NT_ASSERT(Pfn <= MiHighestPage);

	PFN_COUNT ListIdx = GetPfnListIdx(Pfn);
	USHORT EncodedPfn = EncodeFreePfn(Pfn);
	PXBOX_PFN Pf = GetPfnElement(Pfn);
	PageType BusyType = (PageType)Pf->Busy.BusyType;
	PPFNREGION Region;
	if (MiLayoutDevkit && (Pfn >= (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift))) {
		Region = &MiDevkitRegion;
	}
	else {
		Region = &MiRetailRegion;
	}

	if (Region->FreeListHead[ListIdx].Flink != PFN_LIST_END) {
		Pf->Free.Flink = PFN_LIST_END;
		Pf->Free.Blink = Region->FreeListHead[ListIdx].Blink;
		USHORT PrevPfnIdx = DecodeFreePfn(Region->FreeListHead[ListIdx].Blink, ListIdx);
		PXBOX_PFN PrevPf = GetPfnElement(PrevPfnIdx);
		PrevPf->Free.Flink = EncodedPfn;
		Region->FreeListHead[ListIdx].Blink = EncodedPfn;

		NT_ASSERT(GetPfnListIdx(PrevPfnIdx) == ListIdx);
	}
	else {
		Region->FreeListHead[ListIdx].Flink = EncodedPfn;
		Region->FreeListHead[ListIdx].Blink = EncodedPfn;
		Pf->Free.Flink = PFN_LIST_END;
		Pf->Free.Blink = PFN_LIST_END;
	}

	++Region->PagesAvailable;
	++MiTotalPagesAvailable;

	return BusyType;
}

VOID MiInsertPageInFreeList(PFN_NUMBER Pfn)
{
	--MiPagesByUsage[MiInsertPageInFreeListNoBusy(Pfn)];
}

VOID MiInsertPageRangeInFreeListNoBusy(PFN_NUMBER Pfn, PFN_NUMBER PfnEnd)
{
	NT_ASSERT(Pfn <= PfnEnd);

	for (PFN_NUMBER Pfn1 = Pfn; Pfn1 <= PfnEnd; ++Pfn1) {
		MiInsertPageInFreeListNoBusy(Pfn1);
	}
}

PXBOX_PFN MiRemovePageFromFreeList(PFN_NUMBER Pfn)
{
	/*
	* Example of adding and removing PFN 0 and 4 to list 0
	* head f=end,b=end                            empty
	* head f=0,b=0 -> 0 f=end,b=end               add PFN 0
	* head f=0,b=4 -> 0 f=4,b=end -> 4 f=end,b=0  add PFN 4
	* head f=0,b=0 -> 0 f=end,b=end               remove PFN 4
	* head f=end,b=end                            remove PFN 0
	*/

	NT_ASSERT(Pfn <= MiHighestPage);

	PFN_COUNT ListIdx = GetPfnListIdx(Pfn);
	PXBOX_PFN Pf = GetPfnElement(Pfn);
	PPFNREGION Region;
	if (MiLayoutDevkit && (Pfn >= (DEBUGKIT_FIRST_UPPER_HALF_PAGE << MiDevkitUpperHalfShift))) {
		Region = &MiDevkitRegion;
	}
	else {
		Region = &MiRetailRegion;
	}

	NT_ASSERT(Pf->Busy.Busy == 0);

	if ((Pf->Free.Flink == PFN_LIST_END) && (Pf->Free.Blink == PFN_LIST_END)) {
		// This is the only element remaining in the list

		Region->FreeListHead[ListIdx].Flink = PFN_LIST_END;
		Region->FreeListHead[ListIdx].Blink = PFN_LIST_END;
	}
	else if (Pf->Free.Flink == PFN_LIST_END) {
		// This is the last element, so update Blink of head

		Region->FreeListHead[ListIdx].Blink = Pf->Free.Blink;
		USHORT Blink = Pf->Free.Blink;
		USHORT PrevPfnIdx = DecodeFreePfn(Blink, ListIdx);
		PXBOX_PFN PrevPf = GetPfnElement(PrevPfnIdx);
		PrevPf->Free.Flink = PFN_LIST_END;

		NT_ASSERT(GetPfnListIdx(PrevPfnIdx) == ListIdx);
	}
	else if (Pf->Free.Blink == PFN_LIST_END) {
		// This is the first element, so update Flink of head

		Region->FreeListHead[ListIdx].Flink = Pf->Free.Flink;
		USHORT Flink = Pf->Free.Flink;
		USHORT NextPfnIdx = DecodeFreePfn(Flink, ListIdx);
		PXBOX_PFN NextPf = GetPfnElement(NextPfnIdx);
		NextPf->Free.Blink = PFN_LIST_END;

		NT_ASSERT(GetPfnListIdx(NextPfnIdx) == ListIdx);
	}
	else {
		// The element is in the middle of the list

		USHORT Blink = Pf->Free.Blink;
		USHORT Flink = Pf->Free.Flink;
		USHORT PrevPfnIdx = DecodeFreePfn(Blink, ListIdx);
		PXBOX_PFN PrevPf = GetPfnElement(PrevPfnIdx);
		USHORT NextPfnIdx = DecodeFreePfn(Flink, ListIdx);
		PXBOX_PFN NextPf = GetPfnElement(NextPfnIdx);
		PrevPf->Free.Flink = Pf->Free.Flink;
		NextPf->Free.Blink = Pf->Free.Blink;

		NT_ASSERT(GetPfnListIdx(PrevPfnIdx) == ListIdx);
		NT_ASSERT(GetPfnListIdx(NextPfnIdx) == ListIdx);
	}

	--Region->PagesAvailable;
	--MiTotalPagesAvailable;

	return Pf;
}

VOID MiRemovePageFromFreeList(PFN_NUMBER Pfn, PageType BusyType, PMMPTE Pte)
{
	NT_ASSERT((BusyType != SystemPageTable) && (BusyType != VirtualPageTable));

	PXBOX_PFN Pf = MiRemovePageFromFreeList(Pfn);
	Pf->Busy.Busy = 1;
	Pf->Busy.BusyType = BusyType;
	Pf->Busy.LockCount = 0;
	Pf->Busy.PteIndex = GetPteOffset(GetVAddrMappedByPte(Pte));

	// Also update PtesUsed of the pfn that maps the pt that holds the pte
	Pf = GetPfnOfPt(Pte);
	++Pf->PtPageFrame.PtesUsed;

	++MiPagesByUsage[BusyType];
}

VOID MiRemoveAndZeroPageFromFreeList(PFN_NUMBER Pfn, PageType BusyType, PMMPTE Pte)
{
	// NOTE: "Pte" is the PTE that maps the page with a physical address mapped by "Pfn"

	NT_ASSERT((BusyType != SystemPageTable) && (BusyType != VirtualPageTable));

	PXBOX_PFN Pf = MiRemovePageFromFreeList(Pfn);
	Pf->Busy.Busy = 1;
	Pf->Busy.BusyType = BusyType;
	Pf->Busy.LockCount = 0;
	Pf->Busy.PteIndex = GetPteOffset(GetVAddrMappedByPte(Pte));

	// Also update PtesUsed of the pfn that maps the pt that holds the pte
	Pf = GetPfnOfPt(Pte);
	++Pf->PtPageFrame.PtesUsed;

	// Zero out the page
	RtlFillMemoryUlong((PCHAR)GetVAddrMappedByPte(Pte), PAGE_SIZE, 0);

	++MiPagesByUsage[BusyType];
}

VOID MiRemoveAndZeroPageTableFromFreeList(PFN_NUMBER Pfn, PageType BusyType, PMMPTE Pde)
{
	// NOTE: "Pde" is the PDE that maps the page table with a physical address mapped by "Pfn"

	NT_ASSERT((BusyType == SystemPageTable) || (BusyType == VirtualPageTable));

	PXBOX_PFN Pf = MiRemovePageFromFreeList(Pfn);
	Pf->PtPageFrame.Busy = 1;
	Pf->PtPageFrame.BusyType = BusyType;
	Pf->PtPageFrame.LockCount = 0;
	Pf->PtPageFrame.PtesUsed = 0;

	// Zero out the page table
	PCHAR PageTableAddr = (PCHAR)(PAGE_TABLES_BASE + ((((ULONG)Pde & PAGE_MASK) >> 2) << PAGE_SHIFT));
	RtlFillMemoryUlong(PageTableAddr, PAGE_SIZE, 0);

	++MiPagesByUsage[BusyType];
}

PFN_NUMBER MiRemovePageFromFreeList(PageType BusyType, PMMPTE Pte, PFN_COUNT(*AllocationRoutine)())
{
	PFN_NUMBER Pfn = AllocationRoutine();
	MiRemovePageFromFreeList(Pfn, BusyType, Pte);
	return Pfn;
}

PFN_NUMBER MiFindRetailPageFromFreeList()
{
	for (PFN_COUNT ListIdx = 0; ListIdx < PFN_NUM_LISTS; ++ListIdx) {
		if (MiRetailRegion.FreeListHead[ListIdx].Blink != PFN_LIST_END) {
			return DecodeFreePfn(MiRetailRegion.FreeListHead[ListIdx].Blink, ListIdx);
		}
	}

	RIP_API_MSG("should always find a free page.");
}

PFN_NUMBER MiFindDevkitPageFromFreeList()
{
	for (PFN_COUNT ListIdx = 0; ListIdx < PFN_NUM_LISTS; ++ListIdx) {
		if (MiDevkitRegion.FreeListHead[ListIdx].Blink != PFN_LIST_END) {
			return DecodeFreePfn(MiDevkitRegion.FreeListHead[ListIdx].Blink, ListIdx);
		}
	}

	RIP_API_MSG("should always find a free page.");
}

PFN_NUMBER MiFindAnyPageFromFreeList()
{
	// The caller should have already checked that we have enough free pages available
	NT_ASSERT(MiTotalPagesAvailable);

	for (PFN_COUNT ListIdx = 0; ListIdx < PFN_NUM_LISTS; ++ListIdx) {
		if (MiRetailRegion.FreeListHead[ListIdx].Blink != PFN_LIST_END) {
			return DecodeFreePfn(MiRetailRegion.FreeListHead[ListIdx].Blink, ListIdx);
		}
	}

	for (PFN_COUNT ListIdx = 0; ListIdx < PFN_NUM_LISTS; ++ListIdx) {
		if (MiDevkitRegion.FreeListHead[ListIdx].Blink != PFN_LIST_END) {
			return DecodeFreePfn(MiDevkitRegion.FreeListHead[ListIdx].Blink, ListIdx);
		}
	}

	RIP_API_MSG("should always find a free page.");
}

BOOLEAN MiConvertPageToPtePermissions(ULONG Protect, PMMPTE Pte)
{
	if (Protect & ~(PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE | 0xFF)) {
		return FALSE; // unknown or not allowed flag specified
	}

	if (Protect & PAGE_NOACCESS) {
		if (Protect & (PAGE_GUARD | PAGE_NOCACHE | PAGE_WRITECOMBINE)) {
			return FALSE; // PAGE_NOACCESS cannot be specified together with the other access modifiers
		}
	}

	if ((Protect & PAGE_NOCACHE) && (Protect & PAGE_WRITECOMBINE)) {
		return FALSE; // PAGE_NOCACHE and PAGE_WRITECOMBINE cannot be specified together
	}

	ULONG Mask = 0;
	ULONG LowNibble = Protect & 0xF;
	ULONG HighNibble = (Protect >> 4) & 0xF;

	if ((LowNibble == 0 && HighNibble == 0) || (LowNibble != 0 && HighNibble != 0)) {
		return FALSE; // high and low permission flags cannot be mixed together
	}

	if ((LowNibble | HighNibble) == 1 || (LowNibble | HighNibble) == 2) {
		Mask = PTE_READONLY;
	}
	else if ((LowNibble | HighNibble) == 4) {
		Mask = PTE_READWRITE;
	}
	else {
		return FALSE; // all the other combinations are invalid
	}

	// Apply the rest of the access modifiers to the pte mask
	if ((Protect & (PAGE_NOACCESS | PAGE_GUARD)) == 0) {
		Mask |= PTE_VALID_MASK;
	}
	else if (Protect & PAGE_GUARD) {
		Mask |= PTE_GUARD;
	}

	if (Protect & PAGE_NOCACHE) {
		Mask |= PTE_CACHE_DISABLE_MASK;
	}
	else if (Protect & PAGE_WRITECOMBINE) {
		Mask |= PTE_WRITE_THROUGH_MASK;
	}

	NT_ASSERT((Mask & ~(PTE_VALID_PROTECTION_MASK)) == 0); // ensure that we've created a valid permission mask

	Pte->Hw = Mask;

	return TRUE;
}

BOOLEAN MiConvertPageToSystemPtePermissions(ULONG Protect, PMMPTE Pte)
{
	ULONG Mask = 0;

	if (Protect & ~(PAGE_NOCACHE | PAGE_WRITECOMBINE | PAGE_READWRITE | PAGE_READONLY)) {
		return FALSE; // unknown or not allowed flag specified
	}

	switch (Protect & (PAGE_READONLY | PAGE_READWRITE))
	{
	case PAGE_READONLY:
		Mask = (PTE_VALID_MASK | PTE_DIRTY_MASK | PTE_ACCESS_MASK);
		break;

	case PAGE_READWRITE:
		Mask = ValidKernelPteBits;
		break;

	default:
		return FALSE; // both are specified, wrong
	}

	switch (Protect & (PAGE_NOCACHE | PAGE_WRITECOMBINE))
	{
	case 0:
		break; // none is specified, ok

	case PAGE_NOCACHE:
		Mask |= PTE_CACHE_DISABLE_MASK;
		break;

	case PAGE_WRITECOMBINE:
		Mask |= PTE_WRITE_THROUGH_MASK;
		break;

	default:
		return FALSE; // both are specified, wrong
	}

	Pte->Hw = Mask;

	return TRUE;
}

DWORD MiConvertPteToPagePermissions(ULONG PteMask)
{
	// This routine assumes that the pte has valid protection bits. If it doesn't, it can produce invalid
	// access permissions

	ULONG Protect;

	if (PteMask & PTE_READWRITE) {
		Protect = PAGE_READWRITE;
	}
	else {
		Protect = PAGE_READONLY;
	}

	if ((PteMask & PTE_VALID_MASK) == 0) {
		if (PteMask & PTE_GUARD) {
			Protect |= PAGE_GUARD;
		}
		else {
			Protect = PAGE_NOACCESS;
		}
	}

	if (PteMask & PTE_CACHE_DISABLE_MASK) {
		Protect |= PAGE_NOCACHE;
	}
	else if (PteMask & PTE_WRITE_THROUGH_MASK) {
		Protect |= PAGE_WRITECOMBINE;
	}

	return Protect;
}

VOID MiReleasePtes(PPTEREGION PteRegion, PMMPTE StartPte, ULONG NumberOfPtes)
{
	RtlFillMemoryUlong(StartPte, NumberOfPtes * sizeof(MMPTE), 0); // caller should flush the TLB if necessary

	PMMPTE Pte = nullptr, LastPte = &PteRegion->Head;
	while (LastPte->Free.Flink != PTE_LIST_END) {
		Pte = PMMPTE(LastPte->Free.Flink << 2);
		if (Pte > StartPte) {
			break;
		}

		LastPte = Pte;
	}

	// Update Flink and size of StartPte assuming no merging with adjacent blocks
	if (NumberOfPtes == 1) {
		StartPte->Free.OnePte = 1;
	}
	else {
		StartPte->Free.OnePte = 0;
		StartPte[1].Free.Flink = NumberOfPtes;
	}

	StartPte->Free.Flink = LastPte->Free.Flink;
	LastPte->Free.Flink = (ULONG)StartPte >> 2;

	if ((StartPte + NumberOfPtes) == Pte) {
		// Following block is contiguous with the one we are freeing, merge the two
		// NOTE: StartPte[1] must be updated after StartPte. Otherwise, if NumberOfPtes=1, then StartPte[1] == Pte and writing to StartPte[1] first will corrupt Pte!
		StartPte->Free.OnePte = 0;
		StartPte->Free.Flink = Pte->Free.Flink;
		StartPte[1].Free.Flink = (Pte->Free.OnePte ? 1 : Pte[1].Free.Flink) + NumberOfPtes;
		NumberOfPtes = StartPte[1].Free.Flink;
	}

	if (LastPte != &PteRegion->Head) {
		ULONG NumberOfPtesInBlock = LastPte->Free.OnePte ? 1 : LastPte[1].Free.Flink;

		if (LastPte + NumberOfPtesInBlock == StartPte) {
			// Previous block is contiguous with the one we are freeing, merge the two
			LastPte->Free.OnePte = 0;
			LastPte->Free.Flink = StartPte->Free.Flink;
			LastPte[1].Free.Flink = NumberOfPtes + NumberOfPtesInBlock;
		}
	}
}

PMMPTE MiReservePtes(PPTEREGION PteRegion, ULONG NumberOfPtes)
{
	PMMPTE Pte = nullptr, LastPte = &PteRegion->Head;
	while (LastPte->Free.Flink != PTE_LIST_END) {
		Pte = PMMPTE(LastPte->Free.Flink << 2);
		ULONG NumberOfPtesInBlock = Pte->Free.OnePte ? 1 : Pte[1].Free.Flink;
		if (NumberOfPtesInBlock >= NumberOfPtes) {
			// This block has enough ptes to satisfy the request
			NumberOfPtesInBlock -= NumberOfPtes;
			if (NumberOfPtesInBlock == 0) {
				LastPte->Free.Flink = Pte->Free.Flink;
			}
			else if (NumberOfPtesInBlock == 1) {
				Pte[NumberOfPtes].Free.OnePte = 1;
				Pte[NumberOfPtes].Free.Flink = Pte->Free.Flink;
				LastPte->Free.Flink = ULONG(Pte + NumberOfPtes) >> 2;
			}
			else {
				Pte[NumberOfPtes].Free.OnePte = 0;
				Pte[NumberOfPtes].Free.Flink = Pte->Free.Flink;
				Pte[NumberOfPtes + 1].Free.Flink = NumberOfPtesInBlock;
				LastPte->Free.Flink = ULONG(Pte + NumberOfPtes) >> 2;
			}

			return Pte;
		}

		LastPte = Pte;
	}

	// If we reach here, it means that no pte block is large enough to satisfy the request, so we need to allocate new pts
	ULONG NumberOfPts = (ROUND_UP(NumberOfPtes, PTE_PER_PAGE)) / PTE_PER_PAGE;
	if (NumberOfPts > *PteRegion->PagesAvailable) {
		return nullptr;
	}

	// If we don't have enough virtual memory, then fail the request
	if ((PteRegion->Next4MiBlock + MiB(4) * NumberOfPts - 1) > PteRegion->EndAddr) {
		return nullptr;
	}

	ULONG Start4MiBlock = PteRegion->Next4MiBlock;
	for (ULONG PtsCommitted = 0; PtsCommitted < NumberOfPts; ++PtsCommitted) {
		PFN_NUMBER PtPfn = PteRegion->AllocationRoutine();
		ULONG PtAddr = PtPfn << PAGE_SHIFT;
		PMMPTE PtPde = GetPdeAddress(PteRegion->Next4MiBlock);

		NT_ASSERT(PtPde->Hw == 0);

		WritePte(PtPde, ValidKernelPdeBits | PtAddr); // write pde for the new pt
		MiRemoveAndZeroPageTableFromFreeList(PtPfn, SystemPageTable, PtPde);
		PteRegion->Next4MiBlock += MiB(4);
	}

	// Update the pte list to include the new free blocks created above
	MiReleasePtes(PteRegion, GetPteAddress(Start4MiBlock), ROUND_UP(NumberOfPtes, PTE_PER_PAGE));
	// It can't fail now
	return MiReservePtes(PteRegion, NumberOfPtes);
}

PVOID MiAllocateSystemMemory(ULONG NumberOfBytes, ULONG Protect, PageType BusyType, BOOLEAN AddGuardPage)
{
	if (NumberOfBytes == 0) {
		return nullptr;
	}

	MMPTE TempPte;
	if (MiConvertPageToSystemPtePermissions(Protect, &TempPte) == FALSE) {
		return nullptr;
	}

	KIRQL OldIrql = MiLock();

	ULONG NumberOfPages = BYTES_TO_PAGES(NumberOfBytes);
	PPTEREGION PteRegion;
	if (BusyType != Debugger) {
		PteRegion = &MiSystemPteRegion;
	}
	else {
		PteRegion = &MiDevkitPteRegion;
	}

	if (NumberOfPages > *PteRegion->PagesAvailable) {
		MiUnlock(OldIrql);
		return nullptr;
	}

	ULONG NumberOfVirtualPages = AddGuardPage ? NumberOfPages + 1 : NumberOfPages;
	PMMPTE Pte = MiReservePtes(PteRegion, NumberOfVirtualPages);
	if (Pte == nullptr) {
		MiUnlock(OldIrql);
		return nullptr;
	}

	// We have to check again because MiReservePtes might have consumed some pages to commit the pts
	if (NumberOfPages > *PteRegion->PagesAvailable) {
		MiReleasePtes(PteRegion, Pte, NumberOfVirtualPages);
		MiUnlock(OldIrql);
		return nullptr;
	}

	PMMPTE StartPte = Pte, PteEnd = Pte + NumberOfVirtualPages - 1;
	if (AddGuardPage) {
		WriteZeroPte(Pte); // the guard page of the stack is not backed by a physical page
		StartPte = PteEnd + 1; // returns the top of the allocation
		++Pte;
	}

	while (Pte <= PteEnd) {
		WritePte(Pte, TempPte.Hw | (MiRemovePageFromFreeList(BusyType, Pte, PteRegion->AllocationRoutine) << PAGE_SHIFT));
		++Pte;
	}
	PteEnd->Hw |= PTE_GUARD_END_MASK;

	MiUnlock(OldIrql);

	PVOID Addr = (PVOID)GetVAddrMappedByPte(StartPte);
	if (BusyType == Debugger) {
		PBYTE StartAddr = (PBYTE)Addr;
		if (AddGuardPage) {
			StartAddr -= (NumberOfPages << PAGE_SHIFT);
		}
		RtlFillMemoryUlong(StartAddr, NumberOfPages << PAGE_SHIFT, 0);
	}

	return Addr;
}

ULONG MiFreeSystemMemory(PVOID BaseAddress, ULONG NumberOfBytes)
{
	if (BaseAddress == nullptr) {
		// This happens in ObInitSystem because RootTable is initially set to nullptr
		return 0;
	}

	NT_ASSERT(CHECK_ALIGNMENT((ULONG)BaseAddress, PAGE_SIZE)); // all starting addresses in the system region are page aligned
	NT_ASSERT(IS_SYSTEM_ADDRESS(BaseAddress) || IS_DEVKIT_ADDRESS(BaseAddress));

	KIRQL OldIrql = MiLock();

	ULONG NumberOfPages;
	PMMPTE Pte = GetPteAddress(BaseAddress), StartPte = Pte;
	if (NumberOfBytes) {
		PMMPTE PteEnd = GetPteAddress((ULONG)BaseAddress + NumberOfBytes - 1);
		NumberOfPages = PteEnd - Pte + 1;

		while (Pte <= PteEnd) {
			if (Pte->Hw & PTE_VALID_MASK) {
				PFN_NUMBER Pfn = Pte->Hw >> PAGE_SHIFT;
				WriteZeroPte(Pte);
				MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
				MiInsertPageInFreeList(Pfn);
				PXBOX_PFN Pf = GetPfnOfPt(Pte);
				--Pf->PtPageFrame.PtesUsed;
			}
			++Pte;
		}
	}
	else {
		ULONG Stop = FALSE;
		NumberOfPages = 0;

		while (!Stop) {
			Stop = Pte->Hw & PTE_GUARD_END_MASK;
			if (Pte->Hw & PTE_VALID_MASK) {
				PFN_NUMBER Pfn = Pte->Hw >> PAGE_SHIFT;
				WriteZeroPte(Pte);
				MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
				MiInsertPageInFreeList(Pfn);
				PXBOX_PFN Pf = GetPfnOfPt(Pte);
				--Pf->PtPageFrame.PtesUsed;
			}
			++Pte;
			++NumberOfPages;
		}
	}

	MiReleasePtes(IS_SYSTEM_ADDRESS(BaseAddress) ? &MiSystemPteRegion : &MiDevkitPteRegion, StartPte, NumberOfPages);

	MiUnlock(OldIrql);

	return NumberOfPages;
}

NTSTATUS XBOXAPI MiPageFaultHandler(ULONG Cr2, ULONG Eip)
{
	OutputToHost("Page fault at 0x%X while touching address 0x%X", Eip, Cr2);

	if (KeGetCurrentIrql() >= DISPATCH_LEVEL) {
		return STATUS_IN_PAGE_ERROR; // cannot handle page fault at or above DISPATCH_LEVEL
	}

	NTSTATUS Status = STATUS_ACCESS_VIOLATION;

	if (IS_USER_ADDRESS(Cr2)) {
		// If it is a guard page installed by NtAllocateVirtualMemory, we can handle the fault ourselves here

		VadLock();
		KIRQL OldIrql = MiLock();

		if (GetPdeAddress(Cr2)->Hw & PTE_VALID_MASK) {
			PMMPTE Pte = GetPteAddress(Cr2);

			if (Pte->Hw) {
				DWORD Protect = MiConvertPteToPagePermissions(Pte->Hw & PTE_VALID_PROTECTION_MASK);

				if (Protect & PAGE_GUARD) {
					MMPTE TempPte;
					MiConvertPageToPtePermissions(Protect & ~PAGE_GUARD, &TempPte);
					Pte->Hw = (Pte->Hw & ~PTE_VALID_PROTECTION_MASK) | TempPte.Hw;
					MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
					Status = STATUS_GUARD_PAGE_VIOLATION;
				}
			}
		}

		MiUnlock(OldIrql);
		VadUnlock();
	}

	return Status;
}
