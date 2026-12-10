// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class ECaptureAsIngredientErrorCode : uint8
{
	/** A new manifest must be generated first. For example, the working manifest has actions added to it that need to be reflected. */
	NeedsManifest,

	/** Some otherwise unspecified error happened while capturing. Says nothing about whether the data was capturable. */
	GenericError,

	Count
};

/** Explains provenance data cannot be used an ingredient. */
struct FCaptureAsIngredientError
{
	ECaptureAsIngredientErrorCode ErrorCode;

	FCaptureAsIngredientError(ECaptureAsIngredientErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
