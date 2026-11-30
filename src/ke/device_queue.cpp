/*
* SPDX-License-Identifier: GPL-2.0+
*
* Luca1991              Copyright (c) 2017
* PatrickvL              Copyright (c) 2026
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

#include "ke.hpp"
#include "..\kernel.hpp"


// Source: Cxbx-Reloaded
EXPORTNUM(106) VOID XBOXAPI KeInitializeDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue
)
{
	DeviceQueue->Type = DeviceQueueObject;
	DeviceQueue->Size = sizeof(KDEVICE_QUEUE);
	DeviceQueue->Busy = FALSE;
	InitializeListHead(&DeviceQueue->DeviceListHead);
}

// The device queue is only touched at DISPATCH_LEVEL, which is enough to serialize the accesses on a single processor system

EXPORTNUM(114) BOOLEAN XBOXAPI KeInsertByKeyDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue,
	PKDEVICE_QUEUE_ENTRY DeviceQueueEntry,
	ULONG SortKey
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	DeviceQueueEntry->SortKey = SortKey;
	BOOLEAN Inserted;
	if (DeviceQueue->Busy == FALSE) {
		// The device is idle, so the caller can start the request immediately
		DeviceQueue->Busy = TRUE;
		Inserted = FALSE;
	}
	else {
		// Keep the queue sorted by ascending SortKey. Walk it from the tail, so that entries with the same key stay in FIFO order
		PLIST_ENTRY Entry = DeviceQueue->DeviceListHead.Blink;
		while (Entry != &DeviceQueue->DeviceListHead) {
			if (SortKey >= CONTAINING_RECORD(Entry, KDEVICE_QUEUE_ENTRY, DeviceListEntry)->SortKey) {
				break;
			}
			Entry = Entry->Blink;
		}
		InsertHeadList(Entry, &DeviceQueueEntry->DeviceListEntry); // inserts after Entry
		Inserted = TRUE;
	}
	DeviceQueueEntry->Inserted = Inserted;

	KfLowerIrql(OldIrql);

	return Inserted;
}

EXPORTNUM(115) BOOLEAN XBOXAPI KeInsertDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue,
	PKDEVICE_QUEUE_ENTRY DeviceQueueEntry
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	BOOLEAN Inserted;
	if (DeviceQueue->Busy == FALSE) {
		// The device is idle, so the caller can start the request immediately
		DeviceQueue->Busy = TRUE;
		Inserted = FALSE;
	}
	else {
		InsertTailList(&DeviceQueue->DeviceListHead, &DeviceQueueEntry->DeviceListEntry);
		Inserted = TRUE;
	}
	DeviceQueueEntry->Inserted = Inserted;

	KfLowerIrql(OldIrql);

	return Inserted;
}

EXPORTNUM(133) PKDEVICE_QUEUE_ENTRY XBOXAPI KeRemoveByKeyDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue,
	ULONG SortKey
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	PKDEVICE_QUEUE_ENTRY DeviceQueueEntry = nullptr;
	if (IsListEmpty(&DeviceQueue->DeviceListHead)) {
		DeviceQueue->Busy = FALSE;
	}
	else {
		// Return the first entry with a SortKey greater than or equal to the requested one, or else the head of the queue
		PLIST_ENTRY Entry = DeviceQueue->DeviceListHead.Flink;
		while (Entry != &DeviceQueue->DeviceListHead) {
			if (CONTAINING_RECORD(Entry, KDEVICE_QUEUE_ENTRY, DeviceListEntry)->SortKey >= SortKey) {
				break;
			}
			Entry = Entry->Flink;
		}
		if (Entry == &DeviceQueue->DeviceListHead) {
			Entry = DeviceQueue->DeviceListHead.Flink;
		}
		RemoveEntryList(Entry);
		DeviceQueueEntry = CONTAINING_RECORD(Entry, KDEVICE_QUEUE_ENTRY, DeviceListEntry);
		DeviceQueueEntry->Inserted = FALSE;
	}

	KfLowerIrql(OldIrql);

	return DeviceQueueEntry;
}

EXPORTNUM(134) PKDEVICE_QUEUE_ENTRY XBOXAPI KeRemoveDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	PKDEVICE_QUEUE_ENTRY DeviceQueueEntry = nullptr;
	if (IsListEmpty(&DeviceQueue->DeviceListHead)) {
		// No more requests, so the device becomes idle
		DeviceQueue->Busy = FALSE;
	}
	else {
		DeviceQueueEntry = CONTAINING_RECORD(RemoveHeadList(&DeviceQueue->DeviceListHead), KDEVICE_QUEUE_ENTRY, DeviceListEntry);
		DeviceQueueEntry->Inserted = FALSE;
	}

	KfLowerIrql(OldIrql);

	return DeviceQueueEntry;
}

EXPORTNUM(135) BOOLEAN XBOXAPI KeRemoveEntryDeviceQueue
(
	PKDEVICE_QUEUE DeviceQueue,
	PKDEVICE_QUEUE_ENTRY DeviceQueueEntry
)
{
	KIRQL OldIrql = KeRaiseIrqlToDpcLevel();

	BOOLEAN WasInserted = DeviceQueueEntry->Inserted;
	if (WasInserted) {
		DeviceQueueEntry->Inserted = FALSE;
		RemoveEntryList(&DeviceQueueEntry->DeviceListEntry);
	}

	KfLowerIrql(OldIrql);

	return WasInserted;
}
