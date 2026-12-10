// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "CoreTypes.h"
#include "Containers/StringFwd.h"

namespace UE::String
{

/** 
 * Convert an array of hex digits into an array of bytes.
 *
 * @param Hex Array of hex digits to convert.
 * @param OutBytes [out] Array of at least (Hex.Len()+1)/2 output bytes.
 *
 * @return Number of bytes written to the output.
 */
CORE_API int32 HexToBytes(FWideStringView Hex, uint8* OutBytes);
CORE_API int32 HexToBytes(FUtf8StringView Hex, uint8* OutBytes);

} // UE::String
