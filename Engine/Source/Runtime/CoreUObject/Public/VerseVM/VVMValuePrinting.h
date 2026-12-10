// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/StringFwd.h"
#include "VerseVM/VVMValue.h"

class FUtf8String;

namespace Verse
{
struct FAllocationContext;
struct VCell;
struct VValue;

enum class EValueStringFormat
{
	VerseSyntax,        // Verse syntax
	Diagnostic,         // For Verse's ToDiagnostic function
	Cells,              // Low-level VM cell information
	CellsWithAddresses, // Low-level VM cell information with addresses (non-deterministic).
};

constexpr bool IsCellFormat(EValueStringFormat Format)
{
	return Format == EValueStringFormat::Cells || Format == EValueStringFormat::CellsWithAddresses;
}

COREUOBJECT_API FUtf8String ToString(VCell* Cell, FAllocationContext Context, EValueStringFormat Format, uint32 RecursionDepth = 0);
COREUOBJECT_API FUtf8String ToString(VValue Value, FAllocationContext Context, EValueStringFormat Format, uint32 RecursionDepth = 0);

} // namespace Verse
