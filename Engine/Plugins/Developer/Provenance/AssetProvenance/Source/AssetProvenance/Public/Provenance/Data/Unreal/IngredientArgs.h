// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/Map.h"
#include "Containers/UnrealString.h"
#include "Provenance/Data/Unreal/UnrealIngredientData.h"
#include "StructUtils/InstancedStruct.h"
#include "Templates/UnrealTemplate.h"

namespace UE::AssetProvenance
{
/** An ingredient to record, and its sensitive custom data. Write side only. */
struct FIngredientArgs
{
	/** The ingredient as recorded; sensitivity aside, the same as passing it directly. */
	FUnrealIngredientData Data;

	/**
	 * Custom data to store in a backend at signing, keyed like Data.CustomData. A key in both is refused with InvalidCustomData.
	 * The project settings and the analyzer may make entries of Data.CustomData sensitive too.
	 */
	TMap<FString, FInstancedStruct> SensitiveCustomData;

	/** Implicit, so callers can pass an FUnrealIngredientData where FIngredientArgs is expected. */
	FIngredientArgs(FUnrealIngredientData InData, TMap<FString, FInstancedStruct> InSensitiveCustomData = {})
		: Data(MoveTemp(InData))
		, SensitiveCustomData(MoveTemp(InSensitiveCustomData))
	{}
};
}
