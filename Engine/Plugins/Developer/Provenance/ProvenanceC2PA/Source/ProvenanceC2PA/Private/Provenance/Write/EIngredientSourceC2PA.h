// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "HAL/Platform.h"

namespace UE::ProvenanceC2PA
{
/**
 * Where the content of an ingredient a caller named comes from, which is what decides how it reaches the builder.
 *
 * Not a distinction the manifest carries. Both kinds produce the same ingredient assertion and are named by an action
 * the same way; they differ only in what has to be handed to the library to record one. @see FPendingIngredientC2PA
 */
enum class EIngredientSourceC2PA : uint8
{
	/**
	 * Another Unreal asset, as the working store captured from it.
	 *
	 * Held in memory, and describes a version of that asset that a signature has already fixed - which is why capturing
	 * one is refused while anything about it is unsigned.
	 */
	CapturedAsset,

	/**
	 * A file, whatever provenance it does or does not carry.
	 *
	 * The bytes themselves are the ingredient rather than a reference to a version of something, so nothing has to be
	 * captured or signed first. Read when the action is recorded and not before.
	 */
	ContentFile,

	Count
};
}

#endif // WITH_C2PA
