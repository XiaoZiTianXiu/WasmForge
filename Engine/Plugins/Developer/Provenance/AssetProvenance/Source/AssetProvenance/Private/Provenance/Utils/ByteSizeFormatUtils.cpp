// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#include "Provenance/Utils/ByteSizeFormatUtils.h"

#include "Math/UnitConversion.h"

namespace UE::AssetProvenance::ByteSizeFormatUtils
{
FString FormatByteSize(int64 InByteCount)
{
	// Quantized as a double rather than as the count's own type, because the conversion divides: an integral type would
	// truncate 31104 bytes to a flat 30 KiB and lose exactly the part that distinguishes one link's cost from the next.
	const FNumericUnit<double> Quantized = FUnitConversion::QuantizeUnitsToBestFit(static_cast<double>(InByteCount), EUnit::Bytes);
	return FString::Printf(TEXT("%.2f %s"), Quantized.Value, FUnitConversion::GetUnitDisplayString(Quantized.Units));
}

FString FormatByteSizeDelta(int64 InByteCount)
{
	// Zero reads as neutral rather than growth, and a negative quantity already carries its own sign - only the
	// growing case needs one added.
	const TCHAR* const LeadingSign = InByteCount > 0 ? TEXT("+") : TEXT("");
	return FString::Printf(TEXT("%s%s"), LeadingSign, *FormatByteSize(InByteCount));
}
}
