// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Math/NumericLimits.h"
#include "Math/UnrealMathUtility.h"
#include "UObject/ObjectMacros.h"

#include "ProvenanceThumbnailSettings.generated.h"

/**
 * Whether a manifest may say what the asset looks like.
 *
 * Separate from the settings object that holds it so that code writing a manifest can be handed the values alone,
 * without reaching for the settings object and picking up whatever else lands there later.
 */
USTRUCT()
struct FProvenanceThumbnailSettings
{
	GENERATED_BODY()

	/**
	 * Whether a thumbnail may reach a manifest at all.
	 *
	 * Off means no route in: recording one is refused, and anything recorded before this was turned off is left out of
	 * the manifest rather than signed into it. A viewer then shows a blank tile for every version of the asset.
	 *
	 * On by default, because a manifest nobody can recognise at a glance is worth less. Worth turning off where the size
	 * matters more: every signed version carries its own copy of the image, so a long chain stores the same picture over
	 * and over.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Thumbnails")
	bool bAllowThumbnails = true;

	/**
	 * The largest encoded thumbnail a manifest may carry, in kilobytes. A larger one is refused rather than trimmed.
	 *
	 * 4 MB by default, which clears the worst case a 1024x1024 cached thumbnail encodes to with room to spare, so this
	 * only bites an image that had no business being recorded. Worth lowering where a long chain of signed versions
	 * matters, since each one stores its own copy.
	 */
	UPROPERTY(EditAnywhere, config, Category = "Thumbnails", meta = (ClampMin = "1", ClampMax = "2097151", ForceUnits = "Kilobytes"))
	int32 MaxSizeInKilobytes = 4096;

	/** MaxSizeInKilobytes as bytes, never more than a TArray<uint8> can index however the config was written. */
	uint64 GetMaxSizeInBytes() const
	{
		const uint64 SizeInBytes = static_cast<uint64>(FMath::Max(MaxSizeInKilobytes, 1)) * 1024;
		return FMath::Min<uint64>(SizeInBytes, TNumericLimits<int32>::Max());
	}
};
