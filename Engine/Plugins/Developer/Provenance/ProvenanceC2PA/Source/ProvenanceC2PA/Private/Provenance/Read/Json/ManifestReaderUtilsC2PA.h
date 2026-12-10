// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#if WITH_C2PA

#include "Containers/Array.h"
#include "Templates/Function.h"
#include "Templates/SharedPointer.h"

class FJsonObject;

/**
 * Navigating a manifest read back as JSON, for the two readers that answer about one.
 *
 * Shared rather than duplicated because the two differ in what they report, not in how they find it: an Unreal manifest
 * and one from anywhere else are the same shape of JSON, and both readers walk it the same way.
 */
namespace UE::ProvenanceC2PA::ManifestReaderUtils
{
/**
 * @return The ingredients the action names and InKeep accepts, in the order the action names them.
 *
 * Returned as the JSON they were found as, so that each reader can read them into the shape it reports. An ingredient
 * the action names that the manifest does not hold is reported and skipped: nothing validates a reference on the
 * actions we extend the field to, so a wrong one shows up here or nowhere.
 */
TArray<TSharedPtr<FJsonObject>> FindNamedIngredients(
	const TSharedPtr<FJsonObject>& InManifest,
	const TSharedPtr<FJsonObject>& InAction,
	TFunctionRef<bool(const FJsonObject&)> InKeep);
}

#endif // WITH_C2PA
