/*
* SPDX-License-Identifier: GPL-2.0+
*
* ergo720                Copyright (c) 2022
* PatrickvL              Copyright (c) 2017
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

#include "ex.hpp"

struct EepromInfo {
	XC_VALUE_INDEX Index;
	INT ValueOffset;
	INT ValueType;
	INT ValueLength;
};


const EepromInfo *ExpFindEepromInfo(XC_VALUE_INDEX Index);
VOID ExpGenEepromSectionChecksums(XBOX_EEPROM *Eeprom);
BOOL ExpVerifyEepromIntegrity(XC_VALUE_INDEX Index);
BOOL ExpDecryptEeprom(BOOL ErrorIsFatal);
