// Copyright Epic Games, Inc. All Rights Reserved.
// Use of this file is governed by the Unreal Engine End User License Agreement in LICENSE.txt (https://www.unrealengine.com/eula), unless a custom license from Epic governs your use.

#pragma once

#include "Containers/UnrealString.h"
#include "Misc/CoreMiscDefines.h"
#include "Provenance/Data/History/IngredientIndexC2PA.h"
#include "Provenance/Data/Sensitive/SensitiveDataHandle.h"

namespace UE::ProvenanceC2PA
{
/** One entry of an ingredient's custom data in a working History, which may be sensitive. @see SensitiveItemUtils::Walk */
struct FSensitiveItem_IngredientCustomDataC2PA
{
	FIngredientIndexC2PA IngredientIndex;

	/** The identifier the custom data was recorded under. */
	FString CustomDataId;

	/** The custom data's recorded text. @see ActionCustomData::ToPayloadText */
	FString Text;

	/** Marked sensitive when recording, or its struct is one the project settings make sensitive. */
	bool bIsSensitive = false;

	/** Names the value from collecting until signing. */
	AssetProvenance::FSensitiveDataHandle Handle;
};
}
