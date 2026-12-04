/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2023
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

#include "nt.hpp"
#include "..\ntstatus.hpp"
#include "mi.hpp"
#include "vad_tree.hpp"
#include <assert.h>


static ULONG MapMemoryBlock(ULONG Size, ULONG HighestAddress)
{
	VAD_NODE *Node = MiLastFree;
	VAD_NODE *EndNode = GetNextVAD(GetVADNode(HighestAddress));

	while (Node != EndNode) {
		if (Node->m_Vad.m_Type != Free) { // already reserved
			Node = GetNextVAD(Node);
			continue;
		}

		ULONG Addr = Node->m_Start;
		if (!CHECK_ALIGNMENT(Addr, X64K)) {
			// Addr is not aligned with the xbox granularity, jump to the next granularity boundary
			Addr = ROUND_UP(Addr, X64K);
		}

		// Make sure that the end address of this allocation won't exceed HighestAddress
		ULONG VadEnd = Node->m_Start + Node->m_Vad.m_Size;
		if (VadEnd > (HighestAddress + 1)) {
			VadEnd = HighestAddress + 1;
		}

		if ((Addr + Size - 1) < VadEnd) {
			return Addr;
		}

		Node = GetNextVAD(Node);
	}

	// If we are here, it means we reached the end of the user region. In desperation, we also try to map it from
	// MiLastFree and going backwards, since there could be holes created by deallocation operations...

	VAD_NODE *BeginNode = MiFirstVad;
	if (MiLastFree == BeginNode) {
		return 0;
	}

	Node = GetPrevVAD(MiLastFree);
	while (true) {
		if (Node->m_Vad.m_Type == Free) {
			ULONG Addr = Node->m_Start;
			if (!CHECK_ALIGNMENT(Addr, X64K)) {
				// Addr is not aligned with the xbox granularity, jump to the next granularity boundary
				Addr = ROUND_UP(Addr, X64K);
			}

			ULONG VadEnd = Node->m_Start + Node->m_Vad.m_Size;
			if ((Addr + Size - 1) < VadEnd) {
				return Addr;
			}
		}

		if (Node == BeginNode) {
			break;
		}

		Node = GetPrevVAD(Node);
	}

	return 0;
}

EXPORTNUM(184) NTSTATUS XBOXAPI NtAllocateVirtualMemory
(
	PVOID *BaseAddress,
	ULONG ZeroBits,
	PULONG AllocationSize,
	DWORD AllocationType,
	DWORD Protect
)
{
	ULONG CapturedBase = *(ULONG *)BaseAddress;
	ULONG CapturedSize = *AllocationSize;

	// Invalid base address
	if (CapturedBase > HIGHEST_VAD_ADDRESS) {
		return STATUS_INVALID_PARAMETER;
	}

	// Invalid region size
	if (((HIGHEST_VAD_ADDRESS + 1) - CapturedBase) < CapturedSize) {
		return STATUS_INVALID_PARAMETER;
	}

	// Size cannot be zero
	if (CapturedSize == 0) {
		return STATUS_INVALID_PARAMETER;
	}

	// Limit number of zero bits upto 21
	if (ZeroBits > MAXIMUM_ZERO_BITS) {
		return STATUS_INVALID_PARAMETER;
	}

	// Check for unknown MEM flags
	if (AllocationType & ~(MEM_COMMIT | MEM_RESERVE | MEM_TOP_DOWN | MEM_RESET | MEM_NOZERO)) {
		return STATUS_INVALID_PARAMETER;
	}

	// No other flags allowed in combination with MEM_RESET
	if ((AllocationType & MEM_RESET) && (AllocationType != MEM_RESET)) {
		return STATUS_INVALID_PARAMETER;
	}

	// At least MEM_RESET, MEM_COMMIT or MEM_RESERVE must be set
	if ((AllocationType & (MEM_COMMIT | MEM_RESERVE | MEM_RESET)) == 0) {
		return STATUS_INVALID_PARAMETER;
	}

	MMPTE TempPte;
	if (!MiConvertPageToPtePermissions(Protect, &TempPte)) {
		return STATUS_INVALID_PAGE_PROTECTION;
	}

	VadLock();

	BOOLEAN DestructVadOnFailure = FALSE;
	ULONG AlignedCapturedBase, AlignedCapturedSize;
	if (AllocationType & MEM_RESERVE || CapturedBase == 0) {
		if (CapturedBase == 0) {
			// We are free to decide where to put this block

			ULONG MaxAllowedAddress;
			AlignedCapturedSize = ROUND_UP_4K(CapturedSize);
			if (ZeroBits) {
				MaxAllowedAddress = MAX_VIRTUAL_ADDRESS >> ZeroBits;
				if (MaxAllowedAddress > HIGHEST_USER_ADDRESS) {
					VadUnlock();
					return STATUS_INVALID_PARAMETER;
				}
			}
			else {
				MaxAllowedAddress = HIGHEST_USER_ADDRESS;
			}

			if (AllocationType & MEM_TOP_DOWN) {
				MiLastFree = GetVADNode(MaxAllowedAddress);
			}

			AlignedCapturedBase = MapMemoryBlock(AlignedCapturedSize, MaxAllowedAddress);
			if (!AlignedCapturedBase) {
				VadUnlock();
				return STATUS_NO_MEMORY;
			}
		}
		else {
			BOOLEAN Overflow;
			AlignedCapturedBase = ROUND_DOWN(CapturedBase, X64K);
			AlignedCapturedSize = ROUND_UP_4K(CapturedSize);
			VAD_NODE *Node = CheckConflictingVAD(AlignedCapturedBase, AlignedCapturedSize, &Overflow);

			if (Node != nullptr || Overflow) {
				// Reserved VAD or we are overflowing a free VAD, report an error
				VadUnlock();
				return STATUS_CONFLICTING_ADDRESSES;
			}
		}

		if (ConstructVAD(AlignedCapturedBase, AlignedCapturedSize, Protect) == FALSE) {
			VadUnlock();
			return STATUS_NO_MEMORY;
		}

		MiVirtualMemoryBytesReserved += AlignedCapturedSize;

		if ((AllocationType & MEM_COMMIT) == 0) {
			// MEM_COMMIT was not specified, so we are done with the allocation

			*BaseAddress = (PULONG)AlignedCapturedBase;
			*AllocationSize = AlignedCapturedSize;

			VadUnlock();
			return STATUS_SUCCESS;
		}
		
		DestructVadOnFailure = TRUE;
		CapturedBase = AlignedCapturedBase;
		CapturedSize = AlignedCapturedSize;
	}

	// If we reach here then MEM_COMMIT was specified, so we will also have to allocate physical memory for the allocation and
	// write the PTEs/PFNs

	AlignedCapturedBase = ROUND_DOWN_4K(CapturedBase);
	AlignedCapturedSize = (PAGES_SPANNED(CapturedBase, CapturedSize)) << PAGE_SHIFT;

	BOOLEAN Overflow;
	VAD_NODE *Node = CheckConflictingVAD(AlignedCapturedBase, AlignedCapturedSize, &Overflow);
	if ((Node == nullptr) || Overflow) {
		// The specified region is not completely inside a reserved VAD or it's free

		if (DestructVadOnFailure) {
			MiVirtualMemoryBytesReserved -= AlignedCapturedSize;
			DestructVAD(AlignedCapturedBase, AlignedCapturedSize);
		}

		VadUnlock();
		return STATUS_CONFLICTING_ADDRESSES;
	}

	if (AllocationType == MEM_RESET) {
		// MEM_RESET is a no-operation since it implies having page file support, which the Xbox doesn't have

		*BaseAddress = (PULONG)AlignedCapturedBase;
		*AllocationSize = AlignedCapturedSize;

		VadUnlock();
		return STATUS_SUCCESS;
	}

	KIRQL OldIrql = MiLock();

	// Figure out the number of physical pages we need to allocate. Note that NtAllocateVirtualMemory can do overlapped allocations so we
	// cannot just page-shift the size to know this number, since a part of those pages could already be allocated
	PMMPTE PointerPte = GetPteAddress(AlignedCapturedBase);
	PMMPTE EndingPte = GetPteAddress(AlignedCapturedBase + AlignedCapturedSize - 1);
	PMMPTE StartingPte = PointerPte;
	BOOLEAN UpdatePteProtections = FALSE;
	PFN_COUNT PteNumber = 0;

	while (PointerPte <= EndingPte) {
		if ((PointerPte == StartingPte) || IsPteOnPdeBoundary(PointerPte)) {
			PMMPTE PointerPde = GetPteAddress(PointerPte);
			if ((PointerPde->Hw & PTE_VALID_MASK) == 0) {
				// PDE is invalid, so we need to commit an extra page for the page table
				++PteNumber;
				// Also count the pages to commit for the PDE
				PMMPTE NextPointerPte = (PMMPTE)GetVAddrMappedByPte(PointerPde + 1);
				if (NextPointerPte > EndingPte) {
					PteNumber += (EndingPte - PointerPte + 1);
				}
				else {
					PteNumber += (NextPointerPte - PointerPte);
				}

				PointerPte = NextPointerPte;
				continue;
			}
		}

		if (PointerPte->Hw == 0) {
			++PteNumber;
		}
		else if ((PointerPte->Hw & PTE_VALID_PROTECTION_MASK) != TempPte.Hw) {
			UpdatePteProtections = TRUE;
		}

		++PointerPte;
	}

	if (PteNumber > MiRetailRegion.PagesAvailable) {
		if (MiAllowNonDebuggerOnTop64MiB) {
			if (PteNumber <= MiDevkitRegion.PagesAvailable) {
				goto EnoughPages;
			}
		}

		MiUnlock(OldIrql);

		if (DestructVadOnFailure) {
			MiVirtualMemoryBytesReserved -= AlignedCapturedSize;
			DestructVAD(AlignedCapturedBase, AlignedCapturedSize);
		}

		VadUnlock();
		return STATUS_NO_MEMORY;
	}
	EnoughPages:

	PFN_COUNT(*PfnAllocationRoutine)() = MiAllowNonDebuggerOnTop64MiB ? MiRemoveAnyPageFromFreeList : MiRemoveRetailPageFromFreeList;
	VOID(*PageAllocationRoutine)(PFN_NUMBER, PageType, PMMPTE) = AllocationType & MEM_NOZERO ?
		(VOID(*)(PFN_NUMBER, PageType, PMMPTE))MiRemovePageFromFreeList : MiRemoveAndZeroPageFromFreeList;
	PageType BusyType = (Protect & (PAGE_EXECUTE | PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE
		| PAGE_EXECUTE_WRITECOPY)) ? Image : VirtualMemory;
	PointerPte = StartingPte;

	while (PointerPte <= EndingPte) {
		if ((PointerPte == StartingPte) || IsPteOnPdeBoundary(PointerPte)) {
			PMMPTE PointerPde = GetPteAddress(PointerPte);
			if ((PointerPde->Hw & PTE_VALID_MASK) == 0) {
				PFN_NUMBER PageTablePfn = PfnAllocationRoutine();
				WritePte(PointerPde, ValidKernelPdeBits | SetPfn(ConvertPfnToContiguous(PageTablePfn)));
				MiRemoveAndZeroPageTableFromFreeList(PageTablePfn, VirtualPageTable, PointerPde);
			}
		}

		if (PointerPte->Hw == 0) {
			PFN_NUMBER PagePfn = PfnAllocationRoutine();
			WritePte(PointerPte, TempPte.Hw | SetPfn(ConvertPfnToContiguous(PagePfn)));
			PageAllocationRoutine(PagePfn, BusyType, PointerPte);
		}

		++PointerPte;
	}

	*BaseAddress = (PULONG)AlignedCapturedBase;
	*AllocationSize = AlignedCapturedSize;

	MiUnlock(OldIrql);
	VadUnlock();

	// If some PTEs were detected to have different permissions in the above check, we need to update them as well
	if (UpdatePteProtections) {
		ULONG TempProtect;
		NTSTATUS Status = NtProtectVirtualMemory((PVOID *)&AlignedCapturedBase, &AlignedCapturedSize, Protect, &TempProtect); // can't fail
		NT_ASSERT(NT_SUCCESS(Status));
	}

	return STATUS_SUCCESS;
}

EXPORTNUM(199) NTSTATUS XBOXAPI NtFreeVirtualMemory
(
	PVOID *BaseAddress,
	PULONG FreeSize,
	ULONG FreeType
)
{
	// Difference from Windows (confirmed by testing on the console)
	// MEM_RELEASE with nonzero size is accepted
	// MEM_RELEASE of non-base address is accepted

	ULONG CapturedBase = *(ULONG *)BaseAddress;
	ULONG CapturedSize = *FreeSize;

	// Only MEM_DECOMMIT and MEM_RELEASE are valid
	if (FreeType & ~(MEM_DECOMMIT | MEM_RELEASE)) {
		return STATUS_INVALID_PARAMETER;
	}

	// MEM_DECOMMIT and MEM_RELEASE must not be specified together
	if (((FreeType & (MEM_DECOMMIT | MEM_RELEASE)) == 0) ||
		((FreeType & (MEM_DECOMMIT | MEM_RELEASE)) == (MEM_DECOMMIT | MEM_RELEASE))) {
		return STATUS_INVALID_PARAMETER;
	}

	// Invalid base address
	if (CapturedBase > HIGHEST_USER_ADDRESS) {
		return STATUS_INVALID_PARAMETER;
	}

	// Invalid region size
	if ((HIGHEST_USER_ADDRESS - CapturedBase) < CapturedSize) {
		return STATUS_INVALID_PARAMETER;
	}

	ULONG AlignedCapturedBase = ROUND_DOWN_4K(CapturedBase);
	SIZE_T AlignedCapturedSize = (PAGES_SPANNED(CapturedBase, CapturedSize)) << PAGE_SHIFT;

	VadLock();

	BOOLEAN Overflow;
	VAD_NODE *Node = CheckConflictingVAD(AlignedCapturedBase, AlignedCapturedSize, &Overflow);

	if (Node == nullptr) {
		// Free VAD, report an error
		VadUnlock();
		return STATUS_MEMORY_NOT_ALLOCATED;
	}

	if (Overflow) {
		// The provided ending address is beyond the end of the VAD, report an error
		VadUnlock();
		return STATUS_UNABLE_TO_FREE_VM;
	}

	if (FreeType & MEM_RELEASE) {
		if (AlignedCapturedSize == 0) {
			// Size is 0, so just delete the entire VAD

			if (Node->m_Start != AlignedCapturedBase) {
				// The provided base address is not the starting address of the VAD, report an error
				VadUnlock();
				return STATUS_FREE_VM_NOT_AT_BASE;
			}

			AlignedCapturedSize = Node->m_Vad.m_Size;
			DestructVAD(Node->m_Start, Node->m_Vad.m_Size);
		}
		else {
			if (AlignedCapturedBase == Node->m_Start) {
				if ((AlignedCapturedBase + AlignedCapturedSize) == (Node->m_Start + Node->m_Vad.m_Size)) {
					// The range specified covers the entire VAD, just delete it
					DestructVAD(Node->m_Start, Node->m_Vad.m_Size);
				}
				else {
					// Split the VAD at the edge specified and keep the remaining memory up until the end of the VAD in the reserved state
					DestructVAD(Node->m_Start, AlignedCapturedSize);
				}
			}
			else {
				DestructVAD(AlignedCapturedBase, AlignedCapturedSize);
			}
		}
		MiVirtualMemoryBytesReserved -= AlignedCapturedSize;
	}


	// The decommit path will always be executed, even if only MEM_RELEASE was specified, because releasing the memory implies
	// deallocating all the physical pages currently committed in the VAD

	if ((AlignedCapturedSize == 0) && (AlignedCapturedBase == Node->m_Start)) {
		// This can only happen if MEM_RELEASE was not specified, since that path would set AlignedCapturedSize to the size of the VAD
		// if 0. This means we have to decommit all the physical pages allocated in the VAD but still keep the memory reserved
		AlignedCapturedSize = Node->m_Vad.m_Size;
	}

	KIRQL OldIrql = MiLock();

	PMMPTE Pte = GetPteAddress(AlignedCapturedBase);
	PMMPTE PteEnd = GetPteAddress(AlignedCapturedBase + AlignedCapturedSize - 1);
	PMMPTE StartPte = Pte;

	while (Pte <= PteEnd) {
		if (Pte->Hw) { // could be a guard page so don't check only the PTE_VALID_MASK bit
			if ((Pte == StartPte) || IsPteOnPdeBoundary(Pte)) {
				PMMPTE Pde = GetPteAddress(Pte);
				if ((Pde->Hw & PTE_VALID_MASK) == 0) {
					// The page table is already deallocated so there's nothing to free here
					Pte = (PMMPTE)GetVAddrMappedByPte(Pde + 1);
					continue;
				}
			}

			PFN_NUMBER Pfn = Pte->Hw >> PAGE_SHIFT;
			WriteZeroPte(Pte);
			MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
			MiInsertPageInFreeList(Pfn);
			PXBOX_PFN Pf = GetPfnOfPt(Pte);
			--Pf->PtPageFrame.PtesUsed;
			if (Pf->PtPageFrame.PtesUsed == 0) {
				// If PtesUsed drops to zero, we can also free the page table and zero out the PDE for it
				PMMPTE Pde = GetPteAddress(Pte);
				PFN_NUMBER PtPfn = Pde->Hw >> PAGE_SHIFT;
				WriteZeroPte(Pde);
				MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pde));
				MiInsertPageInFreeList(PtPfn);
				Pte = (PMMPTE)GetVAddrMappedByPte(Pde + 1);
				continue;
			}
		}
		++Pte;
	}

	MiUnlock(OldIrql);
	VadUnlock();

	*BaseAddress = (PVOID)AlignedCapturedBase;
	*FreeSize = AlignedCapturedSize;

	return STATUS_SUCCESS;
}

EXPORTNUM(204) NTSTATUS XBOXAPI NtProtectVirtualMemory
(
	PVOID *BaseAddress,
	PSIZE_T RegionSize,
	ULONG NewProtect,
	PULONG OldProtect
)
{
	ULONG CapturedBase = *(ULONG *)BaseAddress;
	ULONG CapturedSize = *RegionSize;

	// Invalid base address
	if (CapturedBase > HIGHEST_USER_ADDRESS) {
		return STATUS_INVALID_PARAMETER;
	}

	// Invalid region size
	if ((HIGHEST_USER_ADDRESS - CapturedBase) < CapturedSize) {
		return STATUS_INVALID_PARAMETER;
	}

	// Size cannot be zero
	if (CapturedSize == 0) {
		return STATUS_INVALID_PARAMETER;
	}

	MMPTE NewPermsPte;
	if (!MiConvertPageToPtePermissions(NewProtect, &NewPermsPte)) {
		return STATUS_INVALID_PAGE_PROTECTION;
	}

	ULONG AlignedCapturedBase = ROUND_DOWN_4K(CapturedBase);
	ULONG AlignedCapturedSize = (PAGES_SPANNED(CapturedBase, CapturedSize)) << PAGE_SHIFT;

	VadLock();

	BOOLEAN Overflow;
	VAD_NODE *Node = CheckConflictingVAD(AlignedCapturedBase, AlignedCapturedSize, &Overflow);

	if ((Node == nullptr) || Overflow) {
		// Free VAD or the requested ending address is beyond the VAD, report an error
		VadUnlock();
		return STATUS_CONFLICTING_ADDRESSES;
	}

	PMMPTE Pte = GetPteAddress(AlignedCapturedBase);
	PMMPTE PteEnd = GetPteAddress(AlignedCapturedBase + AlignedCapturedSize - 1);
	PMMPTE StartPte = Pte;

	// Ensure that we are not trying to change the permissions of non-committed pages
	while (Pte <= PteEnd) {
		if ((Pte == StartPte) || (IsPteOnPdeBoundary(Pte))) {
			PMMPTE Pde = GetPteAddress(Pte);

			if ((Pde->Hw & PTE_VALID_MASK) == 0) {
				// Pde is not committed, report an error
				VadUnlock();
				return STATUS_NOT_COMMITTED;
			}
		}

		if (Pte->Hw == 0) { // might be a guard page so check the whole PTE
			// Pte is not committed, report an error
			VadUnlock();
			return STATUS_NOT_COMMITTED;
		}
		++Pte;
	}

	Pte = StartPte;
	MMPTE OldPermsPte = NewPermsPte;

	KIRQL OldIrql = MiLock();

	while (Pte <= PteEnd) {
		if ((Pte->Hw & PTE_VALID_PROTECTION_MASK) != NewPermsPte.Hw) {
			// The following trick ensures we save only the first page with non-matching pte permissions we encounter
			if (OldPermsPte.Hw == NewPermsPte.Hw) {
				OldPermsPte.Hw = (Pte->Hw & PTE_VALID_PROTECTION_MASK);
			}

			Pte->Hw = ((Pte->Hw & ~PTE_VALID_PROTECTION_MASK) | NewPermsPte.Hw);
			MiFlushTlbForPage((PVOID)GetVAddrMappedByPte(Pte));
		}
		++Pte;
	}

	MiUnlock(OldIrql);
	VadUnlock();

	*BaseAddress = (PVOID)AlignedCapturedBase;
	*RegionSize = AlignedCapturedSize;
	*OldProtect = MiConvertPteToPagePermissions(OldPermsPte.Hw);

	return STATUS_SUCCESS;
}

EXPORTNUM(217) NTSTATUS XBOXAPI NtQueryVirtualMemory
(
	PVOID BaseAddress,
	PMEMORY_BASIC_INFORMATION MemoryInformation
)
{
	NT_ASSERT(MemoryInformation);

	ULONG_PTR Address = (ULONG_PTR)BaseAddress;

	if (Address > HIGHEST_VAD_ADDRESS) {
		// The memory in the user region is allocated in multiples of 64K, so this means that the last possible VAD cannot start beyond HIGHEST_VAD_ADDRESS
		return STATUS_INVALID_PARAMETER;
	}

	if (Address < LOWEST_USER_ADDRESS) {
		// The first 64 KiB is always free
		MemoryInformation->AllocationBase = NULL;
		MemoryInformation->AllocationProtect = 0;
		MemoryInformation->BaseAddress = (PVOID)ROUND_DOWN_4K(Address);
		MemoryInformation->RegionSize = LOWEST_USER_ADDRESS - ROUND_DOWN_4K(Address);
		MemoryInformation->State = MEM_FREE;
		MemoryInformation->Protect = PAGE_NOACCESS;
		MemoryInformation->Type = 0;

		return STATUS_SUCCESS;
	}

	VadLock();

	// Locate the VAD containing the supplied address
	VAD_NODE *Node = GetVADNode(Address);
	// The VAD node created by MmInitSystem covers the entire user region up to HIGHEST_VAD_ADDRESS, so GetVADNode will always succeed
	NT_ASSERT(Node);

	if (Node->m_Vad.m_Type == Free) {
		MemoryInformation->AllocationBase = NULL;
		MemoryInformation->AllocationProtect = 0;
		MemoryInformation->BaseAddress = (PVOID)ROUND_DOWN_4K(Address);
		MemoryInformation->RegionSize = Node->m_Start + Node->m_Vad.m_Size - ROUND_DOWN_4K(Address);
		MemoryInformation->State = MEM_FREE;
		MemoryInformation->Protect = PAGE_NOACCESS;
		MemoryInformation->Type = 0;

		VadUnlock();
		return STATUS_SUCCESS;
	}

	PMMPTE Pte = GetPteAddress(Address);
	PMMPTE PteEnd = GetPteAddress(Node->m_Start + Node->m_Vad.m_Size - 1);
	PMMPTE Pde = GetPteAddress(Pte);
	PMMPTE StartPte = Pte;
	DWORD CurrentState = MEM_RESERVE, PermissionsOfFirstPte = 0, CurrentProtect = 0;

	if ((Pde->Hw & PTE_VALID_MASK) && Pte->Hw) { // might be a guard page so check the whole PTE
		CurrentState = MEM_COMMIT;
		PermissionsOfFirstPte = Pte->Hw & PTE_VALID_PROTECTION_MASK;
		CurrentProtect = MiConvertPteToPagePermissions(PermissionsOfFirstPte);
	}

	while (Pte <= PteEnd) {
		if ((Pte == StartPte) || IsPteOnPdeBoundary(Pte)) {
			Pde = GetPteAddress(Pte);

			if ((Pde->Hw & PTE_VALID_MASK) == 0) {
				// Pde is invalid but we are looking for committed memory, so stop now
				if (CurrentState == MEM_COMMIT) {
					break;
				}

				// Pde is invalid and we are looking for reserved memory, so skip this pde and keep searching if we are not at PteEnd yet
				Pte = (PMMPTE)GetVAddrMappedByPte(Pde + 1);
				continue;
			}
		}

		if (Pte->Hw) { // might be a guard page so check the whole PTE
			// Pte is valid but we are looking for reserved memory, so stop now
			if (CurrentState == MEM_RESERVE) {
				break;
			}

			// Pte is valid but its permissions are different, so stop now
			if ((Pte->Hw & PTE_VALID_PROTECTION_MASK) != PermissionsOfFirstPte) {
				break;
			}
		}
		else {
			// Pte is invalid but we are looking for committed memory, so stop now
			if (CurrentState == MEM_COMMIT) {
				break;
			}
		}
		++Pte;
	}

	// This can happen if we reach PteEnd in the loop above (and Pte will be PteEnd + 1) or if we are looking for reserved memory and
	// Pte/PteEnd are inside a single page: in this case, GetVAddrMappedByPte(Pde + 1) will make Pte much larger than PteEnd, hence this check
	if (Pte > PteEnd) {
		Pte = PteEnd + 1;
	}

	MemoryInformation->AllocationBase = (PVOID)Node->m_Start;
	MemoryInformation->AllocationProtect = Node->m_Vad.m_Protect;
	MemoryInformation->BaseAddress = (PVOID)ROUND_DOWN_4K(Address);
	MemoryInformation->RegionSize = GetVAddrMappedByPte(Pte) - ROUND_DOWN_4K(Address);
	MemoryInformation->State = CurrentState;
	MemoryInformation->Protect = CurrentProtect;
	MemoryInformation->Type = MEM_PRIVATE;

	VadUnlock();

	return STATUS_SUCCESS;
}
