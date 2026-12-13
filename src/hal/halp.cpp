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
#include "eeprom.hpp"
#include <assert.h>
#include <string.h>


// Set when an SCI interrupt is triggered while another SMBUS transaction is in progress
static BOOLEAN HalpSciInterruptPending = FALSE;

using SMBUS_HANDLER_ROUTINE = VOID(*)();
static SMBUS_HANDLER_ROUTINE HalpSmbusHandlerRoutine = nullptr;

VOID HalpInitPIC()
{
	outb(PIC_MASTER_CMD, ICW1_ICW4_NEEDED | ICW1_CASCADE | ICW1_INTERVAL8 | ICW1_EDGE | ICW1_INIT);
	outb(PIC_SLAVE_CMD, ICW1_ICW4_NEEDED | ICW1_CASCADE | ICW1_INTERVAL8 | ICW1_EDGE | ICW1_INIT);
	outb(PIC_MASTER_DATA, PIC_MASTER_VECTOR_BASE);
	outb(PIC_SLAVE_DATA, PIC_SLAVE_VECTOR_BASE);
	outb(PIC_MASTER_DATA, 4);
	outb(PIC_SLAVE_DATA, 2);
	outb(PIC_MASTER_DATA, ICW4_8086 | ICW4_NORNAL_EOI | ICW4_NON_BUFFERED | ICW4_NOT_FULLY_NESTED);
	outb(PIC_SLAVE_DATA, ICW4_8086 | ICW4_NORNAL_EOI | ICW4_NON_BUFFERED | ICW4_NOT_FULLY_NESTED);
	// Mask all interrupts in the IMR (except for IRQ2 on the master)
	outb(PIC_MASTER_DATA, 0xFB);
	outb(PIC_SLAVE_DATA, 0xFF);
}

VOID HalpInitPIT()
{
	outb(PIT_PORT_CMD, PIT_COUNT_BINARY | PIT_COUNT_MODE | PIT_COUNT_16BIT | PIT_COUNT_CHAN0);
	outb(PIT_CHANNEL0_DATA, (BYTE)PIT_COUNTER_1MS);
	outb(PIT_CHANNEL0_DATA, (BYTE)(PIT_COUNTER_1MS >> 8));
}

VOID HalpInitACPI()
{
	// NOTE: we don't enable the ACPI timer carry overflow interrupt for the PM timer as we instead use the custom I/O ports
	// at KE_ACPI_TIME_LOW/_HIGH to read the timer from host

	// Enable interrupt rerouting from SMI to SCI
	outw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_PM1_CONTROL, inw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_PM1_CONTROL) | SCI_ENABLE);

	// Enable external SMI sources to ACPI (allows to receive SMC interrupts through it)
	outw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_GPE0_ENABLE, inw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_GPE0_ENABLE) | GPE0_EXTSMI_ENABLE);

	// Enable SMI interrupts globally
	outw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_GLOBAL_SMI_CONTROL, inw(LPCBRIDGE_IO_REGISTER_BASE + ACPI_GLOBAL_SMI_CONTROL) | GPE0_SMI_ENABLE);
}

BOOLEAN HalpInitSMCstate()
{
	// Ready to receive interrupts from the SMC
	if (!NT_SUCCESS(HalWriteSMBusValue(SMC_WRITE_ADDR, SMC_COMMAND_INTERRUPT_ENABLE, FALSE, 1))) {
		return FALSE;
	}

	// Read EEPROM
	for (unsigned i = 0; i < 8; ++i) {
		if (!NT_SUCCESS(HalpReadSMBusBlock(EEPROM_READ_ADDR, 32 * i, 32, (PBYTE)&CachedEeprom + i * 32))) {
			return FALSE;
		}
	}

	// Decrypt the encrypted portion of the EEPROM and initialize HDD key and game region variables
	if (ExpDecryptEeprom(false) == false) { // TODO: make configurable
		return FALSE;
	}

	// Set video mode
	ULONG BootVideoMode;
	if (NT_SUCCESS(HalReadSMBusValue(SMC_READ_ADDR, SMC_COMMAND_VIDEO_MODE, FALSE, &BootVideoMode))) {
		HalBootSMCVideoMode = BootVideoMode;
	}

	// Set tray state
	ULONG Dummy;
	if (!NT_SUCCESS(HalReadSMCTrayState(&Dummy, nullptr))) {
		return FALSE;
	}

	return TRUE;
}

static BOOL HalpIsCmosUpdatingTime()
{
	outb(CMOS_PORT_CMD, 0x0A);
	return inb(CMOS_PORT_DATA) & 0x80;
}

static BYTE HalpBinaryToCmos(USHORT Value, BYTE RegisterB)
{
	return (RegisterB & 0x04) ? (BYTE)Value : (BYTE)(((Value / 10) << 4) | (Value % 10)); // binary -> bcd
}

static VOID HalpWriteCmosAsPattern(BYTE NumberOfBytes, BYTE RegisterOffset)
{
	BYTE Pattern = 0x55;
	for (BYTE i = 0; i < NumberOfBytes; ++i) {
		BYTE RegisterIdx = RegisterOffset + i;
		HalpWriteCmosRegister(CMOS_PORT_EXT_CMD, RegisterIdx, Pattern);
		Pattern = ~Pattern; // alternates between 0x55 and 0xAA
	}
}

static BOOLEAN HalpReadCmosAsPattern(BYTE NumberOfBytes, BYTE RegisterOffset)
{
	BYTE Pattern = 0xAA;
	for (BYTE i = 0; i < NumberOfBytes; ++i) {
		BYTE RegisterIdx = RegisterOffset + i;
		BYTE Value = HalpReadCmosRegister(CMOS_PORT_EXT_CMD, RegisterIdx);
		Pattern = ~Pattern; // alternates between 0xAA and 0x55
		if (Pattern != Value) {
			return FALSE;
		}
	}

	return TRUE;
}

BYTE HalpReadCmosRegister(BYTE RegisterCmd, BYTE RegisterIdx)
{
	outb(RegisterCmd, RegisterIdx);
	return inb(CMOS_PORT_DATA);
}

VOID HalpWriteCmosRegister(BYTE RegisterCmd, BYTE RegisterIdx, BYTE Data)
{
	outb(RegisterCmd, RegisterIdx);
	outb(CMOS_PORT_DATA, Data);
}

VOID HalpReadCmosTime(PTIME_FIELDS TimeFields)
{
	while (HalpIsCmosUpdatingTime()) {}

	TimeFields->Millisecond = 0;
	TimeFields->Second = HalpReadCmosRegister(CMOS_PORT_CMD, 0x00);
	TimeFields->Minute = HalpReadCmosRegister(CMOS_PORT_CMD, 0x02);
	TimeFields->Hour = HalpReadCmosRegister(CMOS_PORT_CMD, 0x04);
	TimeFields->Day = HalpReadCmosRegister(CMOS_PORT_CMD, 0x07);
	TimeFields->Month = HalpReadCmosRegister(CMOS_PORT_CMD, 0x08);
	TimeFields->Year = HalpReadCmosRegister(CMOS_PORT_CMD, 0x09);
	BYTE Century = HalpReadCmosRegister(CMOS_PORT_CMD, 0x7F);
	USHORT LastSecond, LastMinute, LastHour, LastDay, LastMonth, LastYear, LastCentury;

	do {
		LastSecond = TimeFields->Second;
		LastMinute = TimeFields->Minute;
		LastHour = TimeFields->Hour;
		LastDay = TimeFields->Day;
		LastMonth = TimeFields->Month;
		LastYear = TimeFields->Year;
		LastCentury = Century;

		while (HalpIsCmosUpdatingTime()) {}

		TimeFields->Second = HalpReadCmosRegister(CMOS_PORT_CMD, 0x00);
		TimeFields->Minute = HalpReadCmosRegister(CMOS_PORT_CMD, 0x02);
		TimeFields->Hour = HalpReadCmosRegister(CMOS_PORT_CMD, 0x04);
		TimeFields->Day = HalpReadCmosRegister(CMOS_PORT_CMD, 0x07);
		TimeFields->Month = HalpReadCmosRegister(CMOS_PORT_CMD, 0x08);
		TimeFields->Year = HalpReadCmosRegister(CMOS_PORT_CMD, 0x09);
		Century = HalpReadCmosRegister(CMOS_PORT_CMD, 0x7F);

	} while ((LastSecond != TimeFields->Second) || (LastMinute != TimeFields->Minute) || (LastHour != TimeFields->Hour) ||
		(LastDay != TimeFields->Day) || (LastMonth != TimeFields->Month) || (LastYear != TimeFields->Year) || (LastCentury != Century));

	BYTE RegisterB = HalpReadCmosRegister(CMOS_PORT_CMD, 0x0B);

	if (!(RegisterB & 0x04)) { // bcd -> binary
		TimeFields->Second = (TimeFields->Second & 0x0F) + ((TimeFields->Second / 16) * 10);
		TimeFields->Minute = (TimeFields->Minute & 0x0F) + ((TimeFields->Minute / 16) * 10);
		TimeFields->Hour = ((TimeFields->Hour & 0x0F) + (((TimeFields->Hour & 0x70) / 16) * 10)) | (TimeFields->Hour & 0x80);
		TimeFields->Day = (TimeFields->Day & 0x0F) + ((TimeFields->Day / 16) * 10);
		TimeFields->Month = (TimeFields->Month & 0x0F) + ((TimeFields->Month / 16) * 10);
		TimeFields->Year = (TimeFields->Year & 0x0F) + ((TimeFields->Year / 16) * 10);
		Century = (Century & 0x0F) + ((Century / 16) * 10);
	}

	if (!(RegisterB & 0x02) && (TimeFields->Hour & 0x80)) { // 12 -> 24 hour format
		TimeFields->Hour = ((TimeFields->Hour & 0x7F) + 12) % 24;
	}

	// Calculate the full 4-digit year
	TimeFields->Year += (Century * 100);
}

VOID HalpWriteCmosTime(PTIME_FIELDS TimeFields)
{
	BYTE RegisterB = HalpReadCmosRegister(CMOS_PORT_CMD, 0x0B);

	BYTE Hour;
	if (RegisterB & 0x02) {
		Hour = HalpBinaryToCmos(TimeFields->Hour, RegisterB);
	}
	else { // 24 -> 12 hour format, with bit 7 set for pm
		USHORT Hour12 = TimeFields->Hour % 12;
		Hour = HalpBinaryToCmos(Hour12 ? Hour12 : 12, RegisterB) | ((TimeFields->Hour >= 12) ? 0x80 : 0);
	}

	// Set the SET bit of register B to stop the clock from updating while we change it
	// NOTE: write the century before the year because the value of the year depends on the value of the century
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x0B, RegisterB | 0x80);
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x00, HalpBinaryToCmos(TimeFields->Second, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x02, HalpBinaryToCmos(TimeFields->Minute, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x04, Hour);
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x06, HalpBinaryToCmos(TimeFields->Weekday + 1, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x07, HalpBinaryToCmos(TimeFields->Day, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x08, HalpBinaryToCmos(TimeFields->Month, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x7F, HalpBinaryToCmos(TimeFields->Year / 100, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x09, HalpBinaryToCmos(TimeFields->Year % 100, RegisterB));
	HalpWriteCmosRegister(CMOS_PORT_CMD, 0x0B, RegisterB & ~0x80);
}

VOID HalpSetCmosAsValid()
{
	HalpWriteCmosAsPattern(0x60, 0x10);
	HalpWriteCmosAsPattern(0x80, 0x80);
}

BOOLEAN HalpIsCmosValid()
{
	if (HalpReadCmosAsPattern(0x60, 0x10) == FALSE) {
		return FALSE;
	}

	return HalpReadCmosAsPattern(0x80, 0x80);
}

VOID HalpShutdownSystem()
{
	outl(KE_ABORT, 0);

	while (true) {
		// clang-format on
		__asm {
			cli
			hlt
		}
		// clang-format on
	}
}

static VOID HalpServiceNextSMBusInterruptReason(BYTE InterruptReason)
{
	if (InterruptReason & SMC_INTERRUPT_REASON_TRAY_EJECT) {
		++HalpTrayStateChangeCount;
		HalpTrayState = SMC_TRAY_STATE_UNLOADING;

		// TODO: this should reboot if we are not running the dashboard
	}

	if (InterruptReason & SMC_INTERRUPT_REASON_TRAY_OPENED) {
		++HalpTrayStateChangeCount;
		HalpTrayState = MAXULONG;

		// TODO: this should reboot if we are not running the dashboard
	}

	if (InterruptReason & SMC_INTERRUPT_REASON_TRAY_CLOSED) {
		++HalpTrayStateChangeCount;
		HalpTrayState = SMC_TRAY_STATE_CLOSED;
	}

	if (InterruptReason & SMC_INTERRUPT_REASON_TRAY_DETECTED) {
		++HalpTrayStateChangeCount;
		HalpTrayState = MAXULONG;
	}
}

static VOID HalpReadSciInterruptReasonCompletion()
{
	if (NT_SUCCESS(HalpSmbusCycleInfo.Status)) {
		HalpServiceNextSMBusInterruptReason(inb(SMBUS_DATA));
	}

	KeSetEvent(&HalpSmbusCycleInfo.EventLock, 0, FALSE);
}

static VOID HalpReadSciInterruptReason()
{
	NT_ASSERT(KeGetCurrentIrql() == DISPATCH_LEVEL);
	HalpSmbusHandlerRoutine = HalpReadSciInterruptReasonCompletion;
	HalpExecuteReadSmbusCycle(SMC_READ_ADDR, SMC_COMMAND_INTERRUPT_REASON, FALSE);
}

VOID HalpServiceNextSMBusInterrupt()
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();
	if (HalpSciInterruptPending) {
		HalpSciInterruptPending = FALSE;
		HalpReadSciInterruptReason();
	}

	KfLowerIrql(OldIrql);
	KeSetEvent(&HalpSmbusCycleInfo.EventLock, 0, FALSE);
}

VOID HalpExecuteReadSmbusCycle(UCHAR SlaveAddress, UCHAR CommandCode, BOOLEAN ReadWordValue)
{
	outb(SMBUS_ADDRESS, SlaveAddress | HA_RC);
	outb(SMBUS_COMMAND, CommandCode);
	if (ReadWordValue) {
		outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_WORD);
	}
	else {
		outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_BYTE);
	}
}

VOID HalpExecuteWriteSmbusCycle(UCHAR SlaveAddress, UCHAR CommandCode, BOOLEAN WriteWordValue, ULONG DataValue)
{
	outb(SMBUS_ADDRESS, SlaveAddress & ~HA_RC);
	outb(SMBUS_COMMAND, CommandCode);
	if (WriteWordValue) {
		outb(SMBUS_DATA, DataValue);
		outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_WORD);
	}
	else {
		outw(SMBUS_DATA, DataValue);
		outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_BYTE);
	}
}

VOID HalpExecuteBlockReadSmbusCycle(UCHAR SlaveAddress, UCHAR CommandCode)
{
	outb(SMBUS_ADDRESS, SlaveAddress | HA_RC);
	outb(SMBUS_COMMAND, CommandCode);
	outb(SMBUS_DATA, HalpSmbusCycleInfo.BlockAmount);
	outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_BLOCK);
}

VOID HalpExecuteBlockWriteSmbusCycle(UCHAR SlaveAddress, UCHAR CommandCode, PBYTE Data)
{
	outb(SMBUS_ADDRESS, SlaveAddress & ~HA_RC);
	outb(SMBUS_COMMAND, CommandCode);
	outb(SMBUS_DATA, HalpSmbusCycleInfo.BlockAmount);
	for (unsigned i = 0; i < HalpSmbusCycleInfo.BlockAmount; ++i) {
		outb(SMBUS_FIFO, Data[i]);
	}
	outb(SMBUS_CONTROL, GE_HOST_STC | GE_HCYC_EN | GE_RW_BLOCK);
}

VOID XBOXAPI HalpSmbusDpcRoutine(PKDPC Dpc, PVOID DeferredContext, PVOID SystemArgument1, PVOID SystemArgument2)
{
	// NOTE: the smbus implementation in nxbx only sets GS_PRERR_STS or GS_HCYC_STS

	ULONG SmbusStatus = (ULONG)SystemArgument1;
	if (SmbusStatus & GS_PRERR_STS) {
		HalpSmbusCycleInfo.Status = STATUS_IO_DEVICE_ERROR;
		memset(HalpSmbusCycleInfo.Data, 0, 32);
	}
	else {
		HalpSmbusCycleInfo.Status = STATUS_SUCCESS;
	}

	if (HalpSmbusHandlerRoutine) {
		HalpSmbusHandlerRoutine();
		HalpSmbusHandlerRoutine = nullptr;
		return;
	}
	else if (NT_SUCCESS(HalpSmbusCycleInfo.Status) && (HalpSmbusCycleInfo.IsWrite == FALSE)) {
		if (HalpSmbusCycleInfo.BlockAmount) {
			for (unsigned i = 0; i < HalpSmbusCycleInfo.BlockAmount; ++i) {
				HalpSmbusCycleInfo.Data[i] = inb(SMBUS_FIFO);
			}
		}
		else {
			PULONG Buffer = (PULONG)HalpSmbusCycleInfo.Data;
			*Buffer = inw(SMBUS_DATA);
		}
	}

	KeSetEvent(&HalpSmbusCycleInfo.EventComplete, 0, FALSE);
}

NTSTATUS HalpReadSMBusBlock(UCHAR SlaveAddress, UCHAR CommandCode, UCHAR ReadAmount, BYTE *Buffer)
{
	if ((ReadAmount == 0) || (ReadAmount > 32)) {
		return STATUS_IO_DEVICE_ERROR;
	}

	KeEnterCriticalRegion(); // prevent suspending this thread while we hold the smbus lock below
	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventLock, Executive, KernelMode, FALSE, nullptr); // prevent concurrent smbus cycles

	HalpSmbusCycleInfo.IsWrite = FALSE;
	HalpSmbusCycleInfo.BlockAmount = ReadAmount;
	HalpExecuteBlockReadSmbusCycle(SlaveAddress, CommandCode);

	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventComplete, Executive, KernelMode, FALSE, nullptr); // wait until the cycle is completed by the dpc

	NTSTATUS Status = HalpSmbusCycleInfo.Status;
	for (unsigned i = 0; i < HalpSmbusCycleInfo.BlockAmount; ++i) {
		Buffer[i] = HalpSmbusCycleInfo.Data[i];
	}

	HalpServiceNextSMBusInterrupt();
	KeLeaveCriticalRegion();

	return Status;
}

NTSTATUS HalpWriteSMBusBlock(UCHAR SlaveAddress, UCHAR CommandCode, UCHAR WriteAmount, BYTE *Buffer)
{
	if ((WriteAmount == 0) || (WriteAmount > 32)) {
		return STATUS_IO_DEVICE_ERROR;
	}

	KeEnterCriticalRegion(); // prevent suspending this thread while we hold the smbus lock below
	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventLock, Executive, KernelMode, FALSE, nullptr); // prevent concurrent smbus cycles

	HalpSmbusCycleInfo.IsWrite = TRUE;
	HalpSmbusCycleInfo.BlockAmount = WriteAmount;
	HalpExecuteBlockWriteSmbusCycle(SlaveAddress, CommandCode, Buffer);

	KeWaitForSingleObject(&HalpSmbusCycleInfo.EventComplete, Executive, KernelMode, FALSE, nullptr); // wait until the cycle is completed by the dpc

	NTSTATUS Status = HalpSmbusCycleInfo.Status;

	HalpServiceNextSMBusInterrupt();
	KeLeaveCriticalRegion();

	return Status;
}

VOID XBOXAPI HalpSciDpcRoutine(PKDPC Dpc, PVOID DeferredContext, PVOID SystemArgument1, PVOID SystemArgument2)
{
	// Defer the processing if another SMBUS cycle is in progress
	if (!HalpSmbusCycleInfo.EventLock.Header.SignalState) {
		HalpSciInterruptPending = TRUE;
		return;
	}

	HalpSmbusCycleInfo.EventLock.Header.SignalState = 0;
	HalpReadSciInterruptReason();
}
