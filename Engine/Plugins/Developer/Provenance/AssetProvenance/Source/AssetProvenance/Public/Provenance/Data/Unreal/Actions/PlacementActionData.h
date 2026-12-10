// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Array.h"
#include "Provenance/Data/Generic/SourceTypes/EPlacedSourceType.h"
#include "Provenance/Data/Unreal/UnrealActionData.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"

namespace UE::AssetProvenance
{
/** Everything an Unreal manifest records about ingredients being placed into the asset's content. */
struct FPlacementActionData : FUnrealActionData
{
	/**
	 * Who or what did the placing.
	 *
	 * Describes the placement rather than the thing placed. A manifest stating nothing about it reads as Human, which
	 * is the inverse of how one is recorded: the field says a model was involved, so its absence says one was not.
	 */
	EPlacedSourceType SourceType = EPlacedSourceType::Human;

	/** What was placed. Never empty - an action saying something was placed has to say what. */
	TArray<FUnrealIngredientData> Placed;
};
}
