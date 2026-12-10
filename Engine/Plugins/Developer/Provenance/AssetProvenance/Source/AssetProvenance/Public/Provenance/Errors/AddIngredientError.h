// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "HAL/Platform.h"

namespace UE::AssetProvenance
{
enum class EAddIngredientErrorCode : uint8
{
	/** The ingredient was given no identifier, so nothing could name it afterwards. */
	InvalidId,

	/** The manifest already holds an ingredient under that identifier. Two sharing one merge into one, so this is refused. */
	DuplicateId,

	/** No ingredient of the manifest carries that identifier, so there is nothing for the action to name. */
	UnknownId,

	/**
	 * The ingredient holds changes that no signature covers yet, so there is no fixed version of it to reference.
	 * Signing it is what clears this. @see ECaptureAsIngredientFlags::SignUnsignedChanges
	 */
	NeedsManifest,

	/** There is no work-in-progress manifest to record the ingredient into, or none this standard can read. */
	NoManifest,

	/** The ingredient's provenance data comes from a different standard, which cannot make sense of this one's. */
	WrongStandard,

	/**
	 * The file named as an ingredient cannot be recorded as one, nothing having said what format its content is in.
	 * @see FIngredientFile::Format
	 */
	InvalidContent,

	/**
	 * The provenance data captured from the other asset does not read back as a manifest store, so there is nothing to
	 * record from it. @see IDataProvenance::CaptureAsIngredient, which is what should have produced it.
	 */
	InvalidCapturedData,

	/**
	 * Data the caller attached to the ingredient is keyed by something that cannot identify it in a manifest, or one key
	 * names both public and sensitive data.
	 */
	InvalidCustomData,

	/** Some otherwise unspecified error happened while recording. Says nothing about whether the ingredient was recordable. */
	GenericError,

	Count
};

/** Explains why an ingredient could not be recorded. */
struct FAddIngredientError
{
	EAddIngredientErrorCode ErrorCode;

	FAddIngredientError(EAddIngredientErrorCode InErrorCode)
		: ErrorCode(InErrorCode)
	{}
};
}
