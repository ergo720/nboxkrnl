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

#include "hal.hpp"
#include "halp.hpp"
#include "rtl.hpp"


 // Global list of routines executed during a reboot
static LIST_ENTRY ShutdownRoutineList = { &ShutdownRoutineList , &ShutdownRoutineList };

EXPORTNUM(40) ULONG HalDiskCachePartitionCount = 3;
EXPORTNUM(356) ULONG HalBootSMCVideoMode = SMC_VIDEO_MODE_NONE;

BOOLEAN HalInitSystem()
{
	HalpInitPIC();
	if (HalpCalibrateStallExecution() == FALSE) {
		return FALSE;
	}
	HalpInitPIT();

	TIME_FIELDS TimeFields;
	LARGE_INTEGER SystemTime, OldTime;
	HalpReadCmosTime(&TimeFields);
	if (!RtlTimeFieldsToTime(&TimeFields, &SystemTime)) {
		// If the conversion fails, just set some random date for the system time instead of failing the initialization
		SystemTime.HighPart = 0x80000000;
		SystemTime.LowPart = 0;
	}
	KeSetSystemTime(&SystemTime, &OldTime);

	// Connect the PIT (clock) interrupt (NOTE: this will also enable interrupts)
	KiIdt[IDT_INT_VECTOR_BASE + 0] = BUILD_IDT_ENTRY(HalpClockIsr);
	HalEnableSystemInterrupt(0, Edge);

	// Connect the SMBUS interrupt
	KeInitializeEvent(&HalpSmbusCycleInfo.EventLock, SynchronizationEvent, 1);
	KeInitializeEvent(&HalpSmbusCycleInfo.EventComplete, NotificationEvent, 0);
	KeInitializeDpc(&HalpSmbusDpcObject, HalpSmbusDpcRoutine, nullptr);
	KiIdt[IDT_INT_VECTOR_BASE + 11] = BUILD_IDT_ENTRY(HalpSmbusIsr);
	HalEnableSystemInterrupt(11, LevelSensitive);

	HalpInitSMCstate();

	// Connect the SCI interrupt
	KeInitializeDpc(&HalpSciDpcObject, HalpSciDpcRoutine, nullptr);
	KiIdt[IDT_INT_VECTOR_BASE + 12] = BUILD_IDT_ENTRY(HalpSciIsr);
	HalEnableSystemInterrupt(12, LevelSensitive);

	HalpInitACPI();

	ULONG Dummy;
	if (!NT_SUCCESS(HalReadSMCTrayState(&Dummy, nullptr))) {
		return FALSE;
	}

	// Ready to receive interrupts from the SMC
	if (!NT_SUCCESS(HalWriteSMBusValue(SMC_WRITE_ADDR, SMC_COMMAND_INTERRUPT_ENABLE, FALSE, 1))) {
		return FALSE;
	}

	if (XboxType == CONSOLE_DEVKIT) {
		XboxHardwareInfo.Flags |= 2;
	}
	else if (XboxType == CONSOLE_CHIHIRO) {
		XboxHardwareInfo.Flags |= 8;
	}

	return TRUE;
}

EXPORTNUM(9) NTSTATUS XBOXAPI HalReadSMCTrayState
(
	PULONG State,
	PULONG Count
)
{
	NTSTATUS Status = STATUS_SUCCESS;
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();
	ULONG LocalTrayState = HalpTrayState;
	ULONG LocalTrayStateChangeCount = HalpTrayStateChangeCount;
	KfLowerIrql(OldIrql);

	if (LocalTrayState == MAXULONG) { // MAXULONG -> tray state uninitialized or cleared by SCI interrupt caused by a tray state change
		Status = HalReadSMBusValue(SMC_READ_ADDR, SMC_COMMAND_TRAY_STATE, FALSE, &LocalTrayState);

		if (NT_SUCCESS(Status)) {
			LocalTrayState &= SMC_TRAY_STATE_STATE_MASK;
			if ((LocalTrayState != SMC_TRAY_STATE_NO_MEDIA) && (LocalTrayState != SMC_TRAY_STATE_MEDIA_DETECT)) {
				LocalTrayState = SMC_TRAY_STATE_OPEN;
			}

			OldIrql = KeRaiseIrqlToDpcLevel();
			if (LocalTrayStateChangeCount == HalpTrayStateChangeCount) {
				HalpTrayState = LocalTrayState;
			}
			KfLowerIrql(OldIrql);
		}
	}

	*State = LocalTrayState;
	if (Count) {
		*Count = LocalTrayStateChangeCount;
	}

	return Status;
}

EXPORTNUM(45) NTSTATUS XBOXAPI HalReadSMBusValue
(
	UCHAR SlaveAddress,
	UCHAR CommandCode,
	BOOLEAN ReadWordValue,
	ULONG *DataValue
)
{
	KeEnterCriticalRegion(); // prevent suspending this thread while we hold the smbus lock below
	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventLock, Executive, KernelMode, FALSE, nullptr); // prevent concurrent smbus cycles

	HalpSmbusCycleInfo.IsWrite = FALSE;
	HalpSmbusCycleInfo.BlockAmount = 0;
	HalpExecuteReadSmbusCycle(SlaveAddress, CommandCode, ReadWordValue);

	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventComplete, Executive, KernelMode, FALSE, nullptr); // wait until the cycle is completed by the dpc

	NTSTATUS Status = HalpSmbusCycleInfo.Status;
	*DataValue = ReadWordValue ? *PUSHORT(HalpSmbusCycleInfo.Data) : *PBYTE(HalpSmbusCycleInfo.Data);

	HalpServiceNextSMBusInterrupt();
	KeLeaveCriticalRegion();

	return Status;
}

EXPORTNUM(46) VOID XBOXAPI HalReadWritePCISpace
(
	ULONG BusNumber,
	ULONG SlotNumber,
	ULONG RegisterNumber,
	PVOID Buffer,
	ULONG Length,
	BOOLEAN WritePCISpace
)
{
	disable();

	ULONG BufferOffset = 0;
	PBYTE Buffer1 = (PBYTE)Buffer;
	ULONG SizeLeft = Length;
	ULONG CfgAddr = 0x80000000 | ((BusNumber & 0xFF) << 16) | ((SlotNumber & 0x1F) << 11) | ((SlotNumber & 0xE0) << 3) | (RegisterNumber & 0xFC);

	while (SizeLeft > 0) {
		ULONG BytesToAccess = (SizeLeft > 4) ? 4 : (SizeLeft == 3) ? 2 : SizeLeft;
		ULONG RegisterOffset = RegisterNumber % 4;
		outl(PCI_CONFIG_ADDRESS, CfgAddr);

		switch (BytesToAccess)
		{
		case 1:
			if (WritePCISpace) {
				outb(PCI_CONFIG_DATA + RegisterOffset, *(Buffer1 + BufferOffset));
			}
			else {
				*(Buffer1 + BufferOffset) = inb(PCI_CONFIG_DATA + RegisterOffset);
			}
			break;

		case 2:
			if (WritePCISpace) {
				outw(PCI_CONFIG_DATA + RegisterOffset, *PUSHORT(Buffer1 + BufferOffset));
			}
			else {
				*PUSHORT(Buffer1 + BufferOffset) = inw(PCI_CONFIG_DATA + RegisterOffset);
			}
			break;

		default:
			if (WritePCISpace) {
				outl(PCI_CONFIG_DATA + RegisterOffset, *PULONG(Buffer1 + BufferOffset));
			}
			else {
				*PULONG(Buffer1 + BufferOffset) = inl(PCI_CONFIG_DATA + RegisterOffset);
			}
		}

		RegisterNumber += BytesToAccess;
		CfgAddr = (CfgAddr & ~0xFF) | (RegisterNumber >> 2);
		BufferOffset += BytesToAccess;
		SizeLeft -= BytesToAccess;
	}

	enable();
}

// Source: Cxbx-Reloaded
EXPORTNUM(47) VOID XBOXAPI HalRegisterShutdownNotification
(
	PHAL_SHUTDOWN_REGISTRATION ShutdownRegistration,
	BOOLEAN Register
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	if (Register) {
		PLIST_ENTRY ListEntry = ShutdownRoutineList.Flink;
		while (ListEntry != &ShutdownRoutineList) {
			if (ShutdownRegistration->Priority > CONTAINING_RECORD(ListEntry, HAL_SHUTDOWN_REGISTRATION, ListEntry)->Priority) {
				InsertTailList(ListEntry, &ShutdownRegistration->ListEntry);
				break;
			}
			ListEntry = ListEntry->Flink;
		}

		if (ListEntry == &ShutdownRoutineList) {
			InsertTailList(ListEntry, &ShutdownRegistration->ListEntry);
		}
	}
	else {
		PLIST_ENTRY ListEntry = ShutdownRoutineList.Flink;
		while (ListEntry != &ShutdownRoutineList) {
			if (ShutdownRegistration == CONTAINING_RECORD(ListEntry, HAL_SHUTDOWN_REGISTRATION, ListEntry)) {
				RemoveEntryList(&ShutdownRegistration->ListEntry);
				break;
			}
			ListEntry = ListEntry->Flink;
		}
	}

	KfLowerIrql(OldIrql);
}

EXPORTNUM(50) NTSTATUS XBOXAPI HalWriteSMBusValue
(
	UCHAR SlaveAddress,
	UCHAR CommandCode,
	BOOLEAN WriteWordValue,
	ULONG DataValue
)
{
	KeEnterCriticalRegion(); // prevent suspending this thread while we hold the smbus lock below
	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventLock, Executive, KernelMode, FALSE, nullptr); // prevent concurrent smbus cycles

	HalpSmbusCycleInfo.IsWrite = TRUE;
	HalpSmbusCycleInfo.BlockAmount = 0;
	HalpExecuteWriteSmbusCycle(SlaveAddress, CommandCode, WriteWordValue, DataValue);

	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventComplete, Executive, KernelMode, FALSE, nullptr); // wait until the cycle is completed by the dpc

	NTSTATUS Status = HalpSmbusCycleInfo.Status;

	HalpServiceNextSMBusInterrupt();
	KeLeaveCriticalRegion();

	return Status;
}

EXPORTNUM(329) VOID XBOXAPI READ_PORT_BUFFER_UCHAR
(
	PUCHAR Port,
	PUCHAR Buffer,
	ULONG  Count
)
{
	while (Count-- > 0) {
		*Buffer++ = inb((USHORT)Port);
	}
}

EXPORTNUM(330) VOID XBOXAPI READ_PORT_BUFFER_USHORT
(
	PUSHORT Port,
	PUSHORT Buffer,
	ULONG  Count
)
{
	while (Count-- > 0) {
		*Buffer++ = inw((USHORT)Port);
	}
}

EXPORTNUM(331) VOID XBOXAPI READ_PORT_BUFFER_ULONG
(
	PULONG Port,
	PULONG Buffer,
	ULONG  Count
)
{
	while (Count-- > 0) {
		*Buffer++ = inl((USHORT)Port);
	}
}

EXPORTNUM(332) VOID XBOXAPI WRITE_PORT_BUFFER_UCHAR
(
	PUCHAR Port,
	PUCHAR Buffer,
	ULONG Count
)
{
	while (Count-- > 0) {
		outb((USHORT)Port, *Buffer++);
	}
}

EXPORTNUM(333) VOID XBOXAPI WRITE_PORT_BUFFER_USHORT
(
	PUSHORT Port,
	PUSHORT Buffer,
	ULONG Count
)
{
	while (Count-- > 0) {
		outw((USHORT)Port, *Buffer++);
	}
}

EXPORTNUM(334) VOID XBOXAPI WRITE_PORT_BUFFER_ULONG
(
	PULONG Port,
	PULONG Buffer,
	ULONG Count
)
{
	while (Count-- > 0) {
		outl((USHORT)Port, *Buffer++);
	}
}
