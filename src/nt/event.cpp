/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2026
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
#include "ex.hpp"


EXPORTNUM(189) NTSTATUS XBOXAPI NtCreateEvent
(
	PHANDLE EventHandle,
	POBJECT_ATTRIBUTES ObjectAttributes,
	EVENT_TYPE EventType,
	BOOLEAN InitialState
)
{
	if ((EventType != NotificationEvent) && (EventType != SynchronizationEvent)) {
		return STATUS_INVALID_PARAMETER;
	}

	PVOID Event;
	if (NTSTATUS Status = ObCreateObject(&ExEventObjectType, ObjectAttributes, sizeof(KEVENT), &Event); !NT_SUCCESS(Status)) {
		return Status;
	}

	KeInitializeEvent((PKEVENT)Event, EventType, InitialState);

	return ObInsertObject(Event, ObjectAttributes, 0, EventHandle);
}

EXPORTNUM(225) NTSTATUS XBOXAPI NtSetEvent
(
	HANDLE EventHandle,
	PLONG PreviousState
)
{
	PVOID Event;
	NTSTATUS Status = ObReferenceObjectByHandle(EventHandle, &ExEventObjectType, &Event);
	if (!NT_SUCCESS(Status)) {
		return Status;
	}

	LONG State = KeSetEvent((PKEVENT)Event, PRIORITY_BOOST_EVENT, FALSE);
	ObfDereferenceObject(Event);
	if (PreviousState) {
		*PreviousState = State;
	}

	return Status;
}
