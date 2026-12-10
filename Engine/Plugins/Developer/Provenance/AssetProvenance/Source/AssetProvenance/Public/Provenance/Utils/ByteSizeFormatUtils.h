// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "HAL/Platform.h"

/**
 * How a provenance size is written where a person will read it.
 *
 * Shared rather than left to each caller because a size is only useful next to another one, and two callers picking
 * their own units would leave a reader converting between them to compare. @see FSignAndEmbedReport, which is what most
 * of these numbers come from.
 */
namespace UE::AssetProvenance::ByteSizeFormatUtils
{
/** @return InByteCount in whichever data size unit suits its magnitude, so that a size is read rather than counted in digits. */
ASSETPROVENANCE_API FString FormatByteSize(int64 InByteCount);

/** @return InByteCount as a change rather than a quantity, stating the sign either way so growth and shrinkage read apart. */
ASSETPROVENANCE_API FString FormatByteSizeDelta(int64 InByteCount);
}
