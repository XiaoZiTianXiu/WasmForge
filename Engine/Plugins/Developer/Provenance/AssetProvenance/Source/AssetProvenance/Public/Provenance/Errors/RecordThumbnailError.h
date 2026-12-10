// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ERecordThumbnailErrorCode : uint8
{
	/** The asset has no cached thumbnail to record. Nothing is rendered to make one, so this is an ordinary outcome. */
	NoThumbnail,

	/**
	 * Thumbnails are turned off for the project, so nothing was recorded and the asset was never asked for one.
	 *
	 * Distinct from NoThumbnail, which says the asset has none to give. Here it may well have one and the setting is
	 * what refused it, so telling a user to go and generate one would not help.
	 */
	Disabled,

	/**
	 * The thumbnail is larger than FProvenanceThumbnailSettings::MaxSizeInKilobytes allows, so it was not recorded.
	 *
	 * Refused rather than trimmed: every signed version carries its own copy of the image, so what the setting bounds is
	 * how large an asset's provenance may grow, and a quietly shrunk image would say the asset looks like something it
	 * does not.
	 */
	TooLarge,

	/** The thumbnail was found but could not be encoded or recorded. */
	GenericError,

	Count
};

struct FRecordThumbnailError
{
	ERecordThumbnailErrorCode ErrorCode;

	FRecordThumbnailError(ERecordThumbnailErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
