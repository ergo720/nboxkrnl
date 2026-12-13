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

#pragma once

#include "..\types.hpp"

#define XBOX_KEY_LENGTH 16
#define ALTERNATE_SIGNATURE_COUNT 16

using XBOX_KEY_DATA = uint8_t[XBOX_KEY_LENGTH];


#ifdef __cplusplus
extern "C" {
#endif

EXPORTNUM(321) DLLEXPORT extern XBOX_KEY_DATA XboxEEPROMKey;

EXPORTNUM(323) DLLEXPORT extern XBOX_KEY_DATA XboxHDKey;

EXPORTNUM(325) DLLEXPORT extern XBOX_KEY_DATA XboxSignatureKey;

EXPORTNUM(353) DLLEXPORT extern XBOX_KEY_DATA XboxLANKey;

EXPORTNUM(354) DLLEXPORT extern XBOX_KEY_DATA XboxAlternateSignatureKeys[ALTERNATE_SIGNATURE_COUNT];

#ifdef __cplusplus
}
#endif

extern XBOX_KEY_DATA XboxCERTKey;
